#include "Precomp.h"
#include "MipCache.h"
#include "BadgeStats.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"
#include "Package/PackageManager.h"
#include "Package/PackageStream.h"
#include <algorithm>
#include <vector>

size_t MipCache::Budget = 2560 * 1024;
size_t MipCache::Held = 0;
long MipCache::Loads = 0;
size_t MipCache::BytesRead = 0;
long long MipCache::LoadTime = 0;

static std::vector<UnrealMipmap*> Cached;
static uint32_t Frame = 1;

void MipCache::NextFrame() { Frame++; }

static void Drop(size_t i)
{
	UnrealMipmap* m = Cached[i];
	MipCache::Held -= m->Data.size();
	m->Data = {};
	m->Slot.Cached = false;
	Cached[i] = Cached.back();
	Cached.pop_back();
}

UnrealMipmap::~UnrealMipmap()
{
	if (Slot.Cached)
		Drop(std::find(Cached.begin(), Cached.end(), this) - Cached.begin());
}

const uint8_t* UnrealMipmap::Pixels()
{
	LastUsed = Frame;
	if (!Data.empty() || FileSize == 0)
		return Data.data();

	long long start = BadgeInstructions();
	while (!Cached.empty() && MipCache::Held + FileSize > MipCache::Budget)
	{
		size_t oldest = 0;
		for (size_t i = 1; i < Cached.size(); i++)
			if (Cached[i]->LastUsed < Cached[oldest]->LastUsed) oldest = i;
		Drop(oldest);
	}

	auto stream = Source->GetPackageManager()->GetStream(Source);
	stream->Seek(FileOffset);
	Data.resize(FileSize);
	stream->ReadBytes(Data.data(), FileSize);
	Slot.Cached = true;
	Cached.push_back(this);
	MipCache::Held += FileSize;
	MipCache::Loads++;
	MipCache::BytesRead += FileSize;
	MipCache::LoadTime += BadgeInstructions() - start;
	return Data.data();
}
