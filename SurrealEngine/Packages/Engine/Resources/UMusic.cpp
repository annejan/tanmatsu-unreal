
#include "Precomp.h"
#include "UMusic.h"

void UMusic::Load(ObjectStream* stream)
{
	UObject::Load(stream);

	Format = stream->ReadName();
	if (stream->GetVersion() > 61)
		stream->ReadUInt32(); // lazy array skip offset
	uint32_t size = stream->ReadIndex();
#ifdef SURREAL_BADGE // Played from the package file
	Source = stream->GetPackage();
	FileOffset = stream->Tell();
	FileSize = size;
	stream->Skip(size);
#else
	Data.resize(size);
	stream->ReadBytes(Data.data(), size);
#endif
}

void UMusic::Save(PackageStreamWriter* stream)
{
	UObject::Save(stream);

	stream->WriteName(Format);
	if (stream->GetVersion() > 61)
		stream->BeginSkipOffset();
#ifdef SURREAL_BADGE
	stream->WriteIndex((int)FileSize);
	stream->WriteFromPackage(Source, FileOffset, FileSize);
#else
	stream->WriteIndex((int)Data.size());
	stream->WriteBytes(Data.data(), (uint32_t)Data.size());
#endif
	if (stream->GetVersion() > 61)
		stream->EndSkipOffset();
}
