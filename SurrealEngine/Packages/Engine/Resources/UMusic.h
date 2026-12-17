#pragma once

#include "Packages/Core/UObject.h"

class UMusic : public UObject
{
public:
	using UObject::UObject;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

	NameString Format;
	Array<uint8_t> Data;
#ifdef SURREAL_BADGE
	Package* Source = nullptr;
	uint32_t FileOffset = 0;
	uint32_t FileSize = 0;
#endif
};
