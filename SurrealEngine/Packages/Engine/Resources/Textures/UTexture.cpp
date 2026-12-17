
#include "Precomp.h"
#include "UTexture.h"
#include <typeinfo>

#ifdef SURREAL_BADGE
static void ReadPixels(ObjectStream* stream, UnrealMipmap& mipmap, int bytes, bool lazy)
{
	if (lazy)
	{
		mipmap.Source = stream->GetPackage();
		mipmap.FileOffset = stream->Tell();
		mipmap.FileSize = bytes;
		stream->Skip(bytes);
		return;
	}
	mipmap.Data.resize(bytes);
	stream->ReadBytes(mipmap.Data.data(), bytes);
}
#else
static void ReadPixels(ObjectStream* stream, UnrealMipmap& mipmap, int bytes, bool lazy)
{
	mipmap.Data.resize(bytes);
	stream->ReadBytes(mipmap.Data.data(), bytes);
}
#endif

void UTexture::Load(ObjectStream* stream)
{
	UBitmap::Load(stream);

	// Fire, water and scripted textures write to their pixels
	bool lazy = typeid(*this) == typeid(UTexture);

	int mipsCount = stream->ReadUInt8();
	UncompressedMipmaps.resize(mipsCount);
	for (UnrealMipmap& mipmap : UncompressedMipmaps)
	{
		uint32_t widthoffset = 0;
		if (stream->GetVersion() >= 63)
			widthoffset = stream->ReadInt32();
		int bytes = stream->ReadIndex();
		ReadPixels(stream, mipmap, bytes, lazy);
		mipmap.Width = stream->ReadUInt32();
		mipmap.Height = stream->ReadUInt32();
		mipmap.UBits = stream->ReadUInt8();
		mipmap.VBits = stream->ReadUInt8();
	}

	if (HasProperty("bHasComp") && GetBool("bHasComp"))
	{
		mipsCount = stream->ReadUInt8();
		CompressedMipmaps.resize(mipsCount);
		for (UnrealMipmap& mipmap : CompressedMipmaps)
		{
			uint32_t widthoffset = 0;
			if (stream->GetVersion() >= 68)
				widthoffset = stream->ReadInt32();
			int bytes = stream->ReadIndex();
			ReadPixels(stream, mipmap, bytes, lazy);
			mipmap.Width = stream->ReadUInt32();
			mipmap.Height = stream->ReadUInt32();
			mipmap.UBits = stream->ReadUInt8();
			mipmap.VBits = stream->ReadUInt8();
		}

		UsedFormat = (TextureFormat)GetByte("CompFormat");
		UsedMipmaps = CompressedMipmaps;
#ifdef SURREAL_BADGE
		CompressedMipmaps.clear();
		UncompressedMipmaps.clear();
#endif
	}
	else
	{
		UsedFormat = (TextureFormat)GetByte("Format");
		#ifdef SURREAL_BADGE
		UsedMipmaps = std::move(UncompressedMipmaps);
#else
		UsedMipmaps = UncompressedMipmaps;
#endif
	}
}

void UTexture::Save(PackageStreamWriter* stream)
{
	UBitmap::Save(stream);

#ifdef SURREAL_BADGE
	// There is one copy, and its pixels can be in the package file
	if (HasProperty("bHasComp") && GetBool("bHasComp"))
		stream->WriteUInt8(0); // The compressed ones are in use
	stream->WriteUInt8((uint8_t)UsedMipmaps.size());
	for (UnrealMipmap& mipmap : UsedMipmaps)
	{
		if (stream->GetVersion() >= 63)
			stream->BeginSkipOffset();
		stream->WriteIndex(mipmap.FileSize ? (int)mipmap.FileSize : (int)mipmap.Data.size());
		if (mipmap.FileSize)
			stream->WriteFromPackage(mipmap.Source, mipmap.FileOffset, mipmap.FileSize);
		else
			stream->WriteBytes(mipmap.Data.data(), (int)mipmap.Data.size());
		if (stream->GetVersion() >= 63)
			stream->EndSkipOffset();
		stream->WriteUInt32(mipmap.Width);
		stream->WriteUInt32(mipmap.Height);
		stream->WriteUInt8(mipmap.UBits);
		stream->WriteUInt8(mipmap.VBits);
	}
#else
	stream->WriteUInt8((uint8_t)UncompressedMipmaps.size());
	for (const UnrealMipmap& mipmap : UncompressedMipmaps)
	{
		if (stream->GetVersion() >= 63)
			stream->BeginSkipOffset();
		stream->WriteIndex((int)mipmap.Data.size());
		stream->WriteBytes(mipmap.Data.data(), (int)mipmap.Data.size());
		if (stream->GetVersion() >= 63)
			stream->EndSkipOffset();
		stream->WriteUInt32(mipmap.Width);
		stream->WriteUInt32(mipmap.Height);
		stream->WriteUInt8(mipmap.UBits);
		stream->WriteUInt8(mipmap.VBits);
	}

	if (HasProperty("bHasComp") && GetBool("bHasComp"))
	{
		stream->WriteUInt8((uint8_t)CompressedMipmaps.size());
		for (UnrealMipmap& mipmap : CompressedMipmaps)
		{
			if (stream->GetVersion() >= 68)
				stream->BeginSkipOffset();
			stream->WriteIndex((int)mipmap.Data.size());
			stream->WriteBytes(mipmap.Data.data(), (int)mipmap.Data.size());
			if (stream->GetVersion() >= 68)
				stream->EndSkipOffset();
			stream->WriteUInt32(mipmap.Width);
			stream->WriteUInt32(mipmap.Height);
			stream->WriteUInt8(mipmap.UBits);
			stream->WriteUInt8(mipmap.VBits);
		}
	}
#endif
}

void UTexture::Update(float elapsed)
{
	if (!Primed)
	{
		// Fire textures needs to run for a bit before showing them for the first time
		for (int i = 0, count = PrimeCount(); i < count; i++)
		{
			TextureModified = false;
			UpdateFrame();
		}
		PrimeCurrent() = PrimeCount();
		Primed = true;
	}

	float maxFrameRate = MaxFrameRate();
	if (maxFrameRate <= 0.0f)
		maxFrameRate = 25.0f; // Original game wasn't designed for 240 hz monitors!

	Accumulator() += elapsed;

	float animationSpeed = 1.0f / maxFrameRate;
#ifdef SURREAL_BADGE
	// At most one step a frame, as the original engine does when frames are slow
	if (Accumulator() > animationSpeed)
	{
		UpdateFrame();
		Accumulator() = std::min(Accumulator() - animationSpeed, animationSpeed);
	}
	return;
#endif
	for (int iteration = 0; Accumulator() > animationSpeed; iteration++)
	{
		UpdateFrame();
		Accumulator() -= animationSpeed;
		if (iteration == 10)
		{
			Accumulator() = 0.0f;
			break;
		}
	}
}

void UTexture::UpdateFrame()
{
	// Loop textures
	UTexture* cur = AnimCurrent();
	if (!cur) cur = this;
	cur = cur->AnimNext();
	if (!cur) cur = this;
	AnimCurrent() = cur;
}
