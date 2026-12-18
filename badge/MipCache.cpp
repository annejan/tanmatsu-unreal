#include "Precomp.h"
#include "MipCache.h"
#include "BadgeAudio.h"
#include "BadgeStats.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"
#include "Package/PackageManager.h"
#include "Package/PackageStream.h"
#include "Utils/File.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <new>
#include <vector>

size_t MipCache::Budget = 2560 * 1024;
size_t MipCache::Held = 0;
std::atomic<uint32_t> MipCache::Loads, MipCache::BytesRead, MipCache::LoadTime, MipCache::Purges;

static std::vector<UnrealMipmap*> Cached;
static std::atomic<uint32_t> Frame{ 1 };
static std::mutex Mutex; // Both cores ask for pixels
static thread_local bool Locked; // This thread holds Mutex: new can run out of memory in Pixels()

void MipCache::NextFrame() { Frame.fetch_add(1, std::memory_order_relaxed); }

// Files of its own: the engine reads from those of the package manager at the same time
struct OpenFile { Package* Pkg; std::unique_ptr<PackageStream> Stream; };
static std::vector<OpenFile> files; // The last one used is the last one here

void MipCache::CloseFiles()
{
	std::lock_guard<std::mutex> lock(Mutex);
	files.clear();
}

static PackageStream* Open(Package* package)
{
	for (size_t i = files.size(); i-- > 0;)
		if (files[i].Pkg == package)
		{
			if (i + 1 < files.size()) std::rotate(files.begin() + i, files.begin() + i + 1, files.end());
			return files.back().Stream.get();
		}
	if (files.size() == 6) files.erase(files.begin());
	files.push_back({ package, std::make_unique<PackageStream>(package, File::open_existing(package->GetPackageFilePath())) });
	return files.back().Stream.get();
}

static void Drop(size_t i)
{
	UnrealMipmap* m = Cached[i];
	MipCache::Held -= m->Data.size();
	m->Slot.Ready = nullptr;
	m->Data = {};
	m->Slot.Cached = false;
	Cached[i] = Cached.back();
	Cached.pop_back();
}

size_t MipCache::Purge()
{
	std::unique_lock<std::mutex> lock(Mutex, std::defer_lock);
	if (!Locked) lock.lock();
	size_t before = Held;
	for (size_t i = Cached.size(); i-- > 0;)
		if (Frame - Cached[i]->Slot.LastUsed >= 2) // Not in the pictures that are being drawn
			Drop(i);
	if (Held < before) Purges++;
	return before - Held;
}

// Out of memory: give back the pixels, then the sounds, then new tries again. Nothing more to give: bad_alloc.
static const bool HandlerSet = [] {
	std::set_new_handler([] { if (MipCache::Purge() == 0 && BadgeAudio::Purge() == 0) throw std::bad_alloc(); });
	return true;
}();

UnrealMipmap::~UnrealMipmap()
{
	if (!Slot.Cached) return;
	std::lock_guard<std::mutex> lock(Mutex);
	Drop(std::find(Cached.begin(), Cached.end(), this) - Cached.begin());
}

const uint8_t* UnrealMipmap::Pixels()
{
	Slot.LastUsed.store(Frame, std::memory_order_relaxed);
	if (FileSize == 0) return Data.data();
	if (const uint8_t* ready = Slot.Ready.load(std::memory_order_acquire)) return ready;

	std::lock_guard<std::mutex> lock(Mutex);
	struct Holding { Holding() { Locked = true; } ~Holding() { Locked = false; } } holding;
	if (!Data.empty())
	{
		Slot.Ready.store(Data.data(), std::memory_order_release);
		return Data.data();
	}
	long long start = BadgeInstructions();
	while (!Cached.empty() && MipCache::Held + FileSize > MipCache::Budget)
	{
		size_t oldest = 0;
		for (size_t i = 1; i < Cached.size(); i++)
			if (Cached[i]->Slot.LastUsed < Cached[oldest]->Slot.LastUsed) oldest = i;
		// In use: go over the budget. The engine is up to one picture ahead of the second core, which counts them.
		if (Frame - Cached[oldest]->Slot.LastUsed < 2) break;
		Drop(oldest);
	}

	PackageStream* stream = Open(Source);
	stream->Seek(FileOffset);
	Data.resize(FileSize);
	stream->ReadBytes(Data.data(), FileSize);
	Slot.Cached = true;
	Cached.push_back(this);
	MipCache::Held += FileSize;
	MipCache::Loads++;
	MipCache::BytesRead += FileSize;
	MipCache::LoadTime += (uint32_t)(BadgeInstructions() - start);
	Slot.Ready.store(Data.data(), std::memory_order_release);
	return Data.data();
}
