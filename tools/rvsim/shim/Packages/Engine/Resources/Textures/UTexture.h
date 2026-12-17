#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include "Utils/Array.h"
#include "TextureFormat.h"
// As badge/Capture.cpp writes it
struct UnrealMipmap
{
	int Width = 0, Height = 0;
	struct
	{
		const uint8_t* Pointer = nullptr;
		uint32_t Size = 0;
		const uint8_t* data() const { return Pointer; }
		bool empty() const { return Size == 0; }
	} Data;
	const uint8_t* Pixels() { return Data.Pointer; }
	bool HasPixels() const { return Data.Size != 0; }
};
class UTexture;
