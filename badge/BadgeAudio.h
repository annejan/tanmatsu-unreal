#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>

class AudioSource;
class Package;
class UMusic;

// The badge's sound: an integer mixer of its own (Audio.cpp). The engine's mixer (Audio/AudioPlayer) works in float
// and double for each sample and keeps each sound resampled as float: on the P4 that is soft-float for each sample and
// 4 bytes of PSRAM a sample.
namespace BadgeAudio
{
	// The output rate. The port sets it before the engine starts.
	extern int Rate;

	// Mixes `frames` stereo frames. Called by the sound task (tpk_audio on the badge, the WAV writer on the PC).
	void Fill(int16_t* samples, int frames);

	// The song from its package file, from order `section` on; nullptr without libxmp, for a format it does not play,
	// or without room in memory
	std::unique_ptr<AudioSource> OpenSong(UMusic* song, int section);

	// The package is freed: forget the samples read from it.
	void ForgetPackage(Package* package);

	// Out of memory: drop the samples that no voice plays. Bytes given back.
	size_t Purge();

	// For the heartbeat: voices that play, KB of samples held, microseconds in the music player since the last call.
	void Stats(int& voices, int& kilobytes, uint32_t& musicUs);
}
