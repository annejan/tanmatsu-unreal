#include "Precomp.h"
#include "BadgeAudio.h"
#include "Audio/AudioDevice.h"
#include "Audio/AudioSource.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Resources/USound.h"
#include "Packages/Engine/Resources/UMusic.h"
#include "Package/PackageManager.h"
#include "Package/PackageStream.h"
#include "Math/coords.h"
#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#ifdef BADGE_XMP
#include <xmp.h>
#endif
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_attr.h"
// The mixer runs from internal RAM: from PSRAM or flash, core 1's drawing evicts it from the cache
#define AUDIO_HOT IRAM_ATTR
#else
#define AUDIO_HOT
#endif

int BadgeAudio::Rate = 44100;

// The samples of one sound, as the package holds them (8-bit unsigned or 16-bit signed), read when it first plays
struct SoundData
{
	USound* Sound = nullptr;
	Package* Source = nullptr;
	std::vector<uint8_t> Bytes;
	const uint8_t* Pcm = nullptr;
	uint32_t Frames = 0, Stride = 1, Rate = 22050;
	uint32_t LoopStart = 0, LoopEnd = 0;
	bool Sixteen = false, Looped = false;
	uint32_t LastUsed = 0;
};

struct Voice
{
	std::shared_ptr<SoundData> Data;
	uint64_t Pos = 0, Step = 0; // 32.32 frames
	int32_t Left = 0, Right = 0; // 0 to 256
	bool Active = false;
	// What the engine asked for: the volume and the pan follow the listener
	vec3 Location = vec3(0.0f);
	float Volume = 0.0f, Radius = 0.0f, Pitch = 1.0f;
};

// The music: libxmp on the badge (Music.cpp), nothing without it
class BadgeMusic : public AudioSource
{
public:
	virtual void Render(int16_t* stereo, int frames) = 0;
};

static std::mutex Mutex; // The engine (core 0) against the sound task (core 1)
static std::vector<Voice> Voices;
static std::recursive_mutex CacheMutex; // The engine reads sounds, any thread can purge (the new_handler)
static std::vector<std::shared_ptr<SoundData>> Cache; // The samples read, at most CacheBudget bytes
static size_t CacheBytes = 0;
static const size_t CacheBudget = 1024 * 1024;
static uint32_t Clock = 0;
static std::unique_ptr<BadgeMusic> Music;
static int32_t MusicVolume = 0; // 0 to 256
static std::atomic<uint32_t> MusicUs{ 0 }; // Time in libxmp, for the heartbeat

static int32_t Gain(float volume) { return (int32_t)std::lround(std::clamp(volume, 0.0f, 1.0f) * 256.0f); }

// Read the sound's WAV from its package: fmt, data and smpl (the loop)
static std::shared_ptr<SoundData> ReadSound(USound* sound)
{
	std::lock_guard<std::recursive_mutex> cacheLock(CacheMutex);
	for (auto& d : Cache)
		if (d->Sound == sound) { d->LastUsed = ++Clock; return d; }
	if (!sound->Source || sound->FileSize < 44 || sound->Format != NameString("wav")) return nullptr;

	auto d = std::make_shared<SoundData>();
	d->Sound = sound;
	d->Source = sound->Source;
	d->Bytes.resize(sound->FileSize);
	auto file = sound->Source->GetPackageManager()->GetStream(sound->Source);
	file->Seek(sound->FileOffset);
	file->ReadBytes(d->Bytes.data(), sound->FileSize);

	const uint8_t* b = d->Bytes.data();
	const size_t size = d->Bytes.size();
	auto u32 = [&](size_t p) { uint32_t v = 0; if (p + 4 <= size) memcpy(&v, b + p, 4); return v; };
	int channels = 1, bits = 8;
	size_t dataAt = 0, dataLen = 0;
	bool looped = false;
	uint32_t loopStart = 0, loopEnd = 0;
	for (size_t p = 12; p + 8 <= size;)
	{
		const uint32_t id = u32(p), len = u32(p + 4);
		if (id == 0x20746d66) { channels = u32(p + 8) >> 16; d->Rate = u32(p + 12); bits = u32(p + 20) >> 16; } // fmt
		else if (id == 0x61746164) { dataAt = p + 8; dataLen = std::min<size_t>(len, size - dataAt); } // data
		else if (id == 0x6c706d73 && u32(p + 36) >= 1) { looped = true; loopStart = u32(p + 52); loopEnd = u32(p + 56); } // smpl, the first loop
		p += 8 + (size_t)len + (len & 1);
	}
	if (!dataAt || (bits != 8 && bits != 16) || channels < 1 || d->Rate < 1000) return nullptr;
	d->Sixteen = bits == 16;
	d->Stride = (uint32_t)(channels * bits / 8);
	d->Pcm = b + dataAt;
	d->Frames = (uint32_t)(dataLen / d->Stride);
	if (d->Frames == 0) return nullptr;
	// smpl's end is the last frame of the loop
	loopEnd = std::min(loopEnd + 1, d->Frames);
	d->Looped = looped && loopStart < loopEnd;
	d->LoopStart = d->Looped ? loopStart : 0;
	d->LoopEnd = d->Looped ? loopEnd : d->Frames;
	d->LastUsed = ++Clock;

	// Room: drop the samples that played longest ago and that no voice holds
	CacheBytes += d->Bytes.size();
	while (CacheBytes > CacheBudget)
	{
		size_t oldest = Cache.size();
		for (size_t i = 0; i < Cache.size(); i++)
			if (Cache[i].use_count() == 1 && (oldest == Cache.size() || Cache[i]->LastUsed < Cache[oldest]->LastUsed)) oldest = i;
		if (oldest == Cache.size()) break;
		CacheBytes -= Cache[oldest]->Bytes.size();
		Cache.erase(Cache.begin() + oldest);
	}
	Cache.push_back(d);
	return d;
}

static inline __attribute__((always_inline)) int32_t Sample(const SoundData& d, uint32_t frame)
{
	const uint8_t* p = d.Pcm + frame * d.Stride;
	return d.Sixteen ? (int32_t)(int16_t)(p[0] | (p[1] << 8)) : ((int32_t)p[0] - 128) << 8;
}

// Adds the voice to out; false when the sound has ended
AUDIO_HOT static bool MixVoice(Voice& v, int32_t* out, int frames)
{
	const SoundData& d = *v.Data;
	uint64_t pos = v.Pos;
	const uint64_t step = v.Step;
	const uint64_t end = (uint64_t)d.LoopEnd << 32, loopLength = (uint64_t)(d.LoopEnd - d.LoopStart) << 32;
	const int32_t left = v.Left, right = v.Right;
	for (int i = 0; i < frames; i++)
	{
		if (pos >= end)
		{
			if (!d.Looped) { v.Pos = pos; return false; }
			do pos -= loopLength; while (pos >= end);
		}
		const uint32_t i0 = (uint32_t)(pos >> 32);
		uint32_t i1 = i0 + 1;
		if (i1 >= d.LoopEnd) i1 = d.Looped ? d.LoopStart : i0;
		const int32_t s0 = Sample(d, i0), s1 = Sample(d, i1);
		const int32_t s = s0 + (((s1 - s0) * (int32_t)((uint32_t)pos >> 17)) >> 15);
		out[2 * i] += s * left;
		out[2 * i + 1] += s * right;
		pos += step;
	}
	v.Pos = pos;
	return true;
}

AUDIO_HOT void BadgeAudio::Fill(int16_t* samples, int frames)
{
	int32_t mix[2 * 256];
	while (frames > 0)
	{
		const int n = std::min(frames, 256);
		memset(mix, 0, sizeof(int32_t) * 2 * n);
		{
			std::lock_guard<std::mutex> lock(Mutex);
			for (Voice& v : Voices)
				if (v.Active && !MixVoice(v, mix, n))
				{
					v.Active = false;
					v.Data.reset();
				}
			if (Music && MusicVolume > 0)
			{
				int16_t music[2 * 256];
#ifdef ESP_PLATFORM
				const int64_t start = esp_timer_get_time();
				Music->Render(music, n);
				MusicUs += (uint32_t)(esp_timer_get_time() - start);
#else
				Music->Render(music, n);
#endif
				for (int i = 0; i < 2 * n; i++) mix[i] += music[i] * MusicVolume;
			}
		}
		// A limiter: when sounds pile up past full scale, the gain drops at once and comes back in about half a second
		static int gain = 65536; // 16.16
		int peak = 0;
		for (int i = 0; i < 2 * n; i++) peak = std::max(peak, (int)std::abs(mix[i] >> 8));
		const int fits = peak > 32767 ? (int)((int64_t)32767 * 65536 / peak) : 65536;
		if (fits < gain) gain = fits;
		else gain = std::min(65536, gain + std::max(1, (65536 * n) / (BadgeAudio::Rate / 2)));
		for (int i = 0; i < 2 * n; i++)
			samples[i] = (int16_t)std::clamp((int)(((int64_t)(mix[i] >> 8) * gain) >> 16), -32768, 32767);
		samples += 2 * n;
		frames -= n;
	}
}

#ifdef BADGE_XMP
// A module (S3M, IT, XM, MOD) through libxmp, at the output rate, looping
class XmpMusic : public BadgeMusic
{
public:
	XmpMusic(xmp_context context) : Context(context) { }
	~XmpMusic() override
	{
		xmp_end_player(Context);
		xmp_release_module(Context);
		xmp_free_context(Context);
	}
	int GetFrequency() override { return BadgeAudio::Rate; }
	int GetChannels() override { return 2; }
	int GetSamples() override { return 0; }
	void SeekToSample(uint64_t) override { }
	size_t ReadSamples(float*, size_t) override { return 0; }
	void Render(int16_t* stereo, int frames) override
	{
		if (xmp_play_buffer(Context, stereo, frames * 4, 0) != 0)
			memset(stereo, 0, (size_t)frames * 4);
	}
	xmp_context Context;
};

std::unique_ptr<AudioSource> BadgeAudio::OpenSong(UMusic* song, int section)
{
	if (!song || !song->Source || song->FileSize == 0 || song->Format == NameString("mp3") || song->Format == NameString("mp2") || song->Format == NameString("ogg"))
		return nullptr;
#ifdef ESP_PLATFORM
	// The module, with room to spare for the level
	const size_t free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
	if (free < (size_t)song->FileSize + 2560 * 1024)
	{
		LogMessage("No music: " + song->Name.ToString() + " needs " + std::to_string(song->FileSize / 1024) + " KB, PSRAM has " + std::to_string(free / 1024) + " KB free");
		return nullptr;
	}
#endif
	// libxmp reads the song straight from the package file: no copy of it in memory
	struct Reader { std::shared_ptr<PackageStream> File; uint32_t Start, Size, Pos; };
	Reader reader = { song->Source->GetPackageManager()->GetStream(song->Source), song->FileOffset, song->FileSize, 0 };
	xmp_callbacks callbacks = {};
	callbacks.read_func = [](void* dest, unsigned long len, unsigned long count, void* priv) -> unsigned long
	{
		Reader& r = *(Reader*)priv;
		if (len == 0) return 0;
		const unsigned long items = std::min<unsigned long>(count, (r.Size - r.Pos) / len);
		if (items == 0) return 0;
		r.File->Seek(r.Start + r.Pos);
		r.File->ReadBytes(dest, (uint32_t)(items * len));
		r.Pos += (uint32_t)(items * len);
		return items;
	};
	callbacks.seek_func = [](void* priv, long offset, int whence) -> int
	{
		Reader& r = *(Reader*)priv;
		const long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long)r.Pos : (long)r.Size;
		if (base + offset < 0 || base + offset > (long)r.Size) return -1;
		r.Pos = (uint32_t)(base + offset);
		return 0;
	};
	callbacks.tell_func = [](void* priv) -> long { return (long)((Reader*)priv)->Pos; };
	callbacks.close_func = [](void*) -> int { return 0; };

	xmp_context context = xmp_create_context();
	if (!context) return nullptr;
	if (xmp_load_module_from_callbacks(context, &reader, callbacks) != 0)
	{
		LogMessage("No music: libxmp does not load " + song->Name.ToString() + " (" + song->Format.ToString() + ")");
		xmp_free_context(context);
		return nullptr;
	}
	if (xmp_start_player(context, BadgeAudio::Rate, 0) != 0)
	{
		xmp_release_module(context);
		xmp_free_context(context);
		return nullptr;
	}
	if (section > 0) xmp_set_position(context, section);
	LogMessage("Music: " + song->Name.ToString() + " (" + song->Format.ToString() + ", " + std::to_string(song->FileSize / 1024) + " KB) from order " + std::to_string(section));
	return std::make_unique<XmpMusic>(context);
}
#else
std::unique_ptr<AudioSource> BadgeAudio::OpenSong(UMusic*, int) { return nullptr; }
#endif

void BadgeAudio::ForgetPackage(Package* package)
{
	{
		std::lock_guard<std::mutex> lock(Mutex);
		for (Voice& v : Voices)
			if (v.Data && v.Data->Source == package) { v.Active = false; v.Data.reset(); }
	}
	std::lock_guard<std::recursive_mutex> cacheLock(CacheMutex);
	for (size_t i = Cache.size(); i-- > 0;)
		if (Cache[i]->Source == package)
		{
			CacheBytes -= Cache[i]->Bytes.size();
			Cache.erase(Cache.begin() + i);
		}
}

size_t BadgeAudio::Purge()
{
	std::unique_lock<std::recursive_mutex> cacheLock(CacheMutex, std::try_to_lock);
	if (!cacheLock.owns_lock()) return 0; // Another thread reads a sound
	const size_t before = CacheBytes;
	for (size_t i = Cache.size(); i-- > 0;)
		if (Cache[i].use_count() == 1) // No voice plays it
		{
			CacheBytes -= Cache[i]->Bytes.size();
			Cache.erase(Cache.begin() + i);
		}
	return before - CacheBytes;
}

void BadgeAudio::Stats(int& voices, int& kilobytes, uint32_t& busy)
{
	std::lock_guard<std::mutex> lock(Mutex);
	voices = 0;
	for (Voice& v : Voices) voices += v.Active;
	kilobytes = (int)(CacheBytes / 1024);
	busy = MusicUs.exchange(0);
}

// The engine's side: the volume, pan and pitch as the engine's own mixer (AudioPlayerDevice) works them out
class BadgeAudioDevice : public AudioDevice
{
public:
	BadgeAudioDevice(int voices) { std::lock_guard<std::mutex> lock(Mutex); Voices.assign(voices, Voice()); }
	~BadgeAudioDevice() override
	{
		std::lock_guard<std::mutex> lock(Mutex);
		std::lock_guard<std::recursive_mutex> cacheLock(CacheMutex);
		Voices.clear();
		Cache.clear();
		CacheBytes = 0;
		Music.reset();
	}

	void AddSound(USound*) override { }
	void RemoveSound(USound* sound) override
	{
		std::lock_guard<std::recursive_mutex> cacheLock(CacheMutex);
		for (size_t i = Cache.size(); i-- > 0;)
			if (Cache[i]->Sound == sound) { CacheBytes -= Cache[i]->Bytes.size(); Cache.erase(Cache.begin() + i); }
	}
	bool IsPlaying(int channel) override { std::lock_guard<std::mutex> lock(Mutex); return Voices[channel].Active; }
	int GetTotalChannels() override { return (int)Voices.size(); }

	void PlaySound(int channel, USound* sound, vec3& location, float volume, float radius, float pitch) override
	{
		std::shared_ptr<SoundData> data = ReadSound(sound); // Reads the file outside the lock
		std::lock_guard<std::mutex> lock(Mutex);
		Voice& v = Voices[channel];
		v.Data = data;
		v.Active = data != nullptr;
		v.Pos = 0;
		v.Location = location;
		v.Volume = volume;
		v.Radius = radius;
		v.Pitch = pitch;
		Place(v);
	}

	void UpdateSound(int channel, vec3& location, float volume, float radius, float pitch) override
	{
		std::lock_guard<std::mutex> lock(Mutex);
		Voice& v = Voices[channel];
		v.Location = location;
		v.Volume = volume;
		v.Radius = radius;
		v.Pitch = pitch;
		Place(v);
	}

	void StopSound(int channel) override
	{
		std::lock_guard<std::mutex> lock(Mutex);
		Voices[channel].Active = false;
		Voices[channel].Data.reset();
	}

	void PlayMusic(std::unique_ptr<AudioSource> source) override
	{
		std::unique_ptr<AudioSource> old;
		std::unique_ptr<BadgeMusic> music(dynamic_cast<BadgeMusic*>(source.get()));
		if (music) source.release();
		{
			std::lock_guard<std::mutex> lock(Mutex);
			old = std::move(Music); // Freed outside the lock
			Music = std::move(music);
		}
	}

	void SetMusicVolume(float volume) override { MusicVolume = Gain(volume); }

	void Update() override
	{
		if (UActor* listener = engine->CameraActor)
		{
			ListenerLocation = listener->Location();
			ListenerVelocity = listener->Velocity();
			vec3 at, up;
			Coords::Rotation(listener->Rotation()).GetAxes(at, ListenerLeft, up);
		}
		std::lock_guard<std::mutex> lock(Mutex);
		for (Voice& v : Voices)
			if (v.Active) Place(v);
	}

private:
	void Place(Voice& v)
	{
		if (!v.Data) return;
		float volume = v.Volume, pan = 0.0f, pitch = v.Pitch;
		if (v.Radius > 0.0f)
		{
			// Inverse distance, clamped
			const vec3 toSound = v.Location - ListenerLocation;
			const float distance = length(toSound);
			const float reference = 0.1f * v.Radius;
			const float d = std::min(std::max(distance, reference), v.Radius);
			volume *= reference / (reference + 1.1f * (d - reference));
			if (distance > 0.001f)
			{
				const vec3 direction = toSound / distance;
				pan = std::clamp(dot(direction, ListenerLeft), -1.0f, 1.0f);
				float speed = dot(direction, ListenerVelocity) * 0.00005f; // Doppler
				pitch *= speed >= 0.0f ? std::min(1.0f + speed, 2.0f) : 1.0f / std::min(1.0f - speed, 2.0f);
			}
		}
		v.Left = Gain(volume * std::min(1.0f - pan, 1.0f));
		v.Right = Gain(volume * std::min(1.0f + pan, 1.0f));
		const float step = v.Data->Rate * std::clamp(pitch, 0.1f, 4.0f) / (float)BadgeAudio::Rate;
		v.Step = (uint64_t)(step * 4294967296.0f);
	}

	vec3 ListenerLocation = vec3(0.0f), ListenerVelocity = vec3(0.0f), ListenerLeft = vec3(0.0f, 1.0f, 0.0f);
};

std::unique_ptr<AudioDevice> AudioDevice::Create(int, int voices, int, int) { return std::make_unique<BadgeAudioDevice>(voices); }
