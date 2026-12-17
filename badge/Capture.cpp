// Writes the drawing commands of one picture to a file, with the textures that they use, for a
// replay outside the engine. Only in the 32-bit build for the PC: BADGE_CAPTURE=<picture>:<file>
#include "Precomp.h"
#include "SoftRenderDevice.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace
{
	// The file is one image for this address. It starts with: size of the commands, width, height, 0.
	const uint32_t Base = 0x20000000;
	struct Mip { int Width, Height; uint32_t Pixels, Size; };

	std::vector<uint8_t> Commands, Data;
	std::map<const void*, uint32_t> Places; // In Data
	std::vector<std::pair<uint32_t, int>> MipTables; // Place and number

	uint32_t Add(const void* what, size_t size)
	{
		Data.resize((Data.size() + 127) & ~(size_t)127);
		uint32_t at = (uint32_t)Data.size();
		Data.insert(Data.end(), (const uint8_t*)what, (const uint8_t*)what + size);
		return at;
	}

	// The fields of the copy get their places in Data plus 1, so that 0 stays nothing
	void AddTexture(const TextureInfo& t, TextureInfo& copy)
	{
		if (!t.NumMips) return;
		if (!Places.count(t.Mips))
		{
			std::vector<Mip> mips(t.NumMips);
			for (int i = 0; i < t.NumMips; i++)
			{
				UnrealMipmap& m = t.Mips[i];
				size_t size = m.HasPixels() ? (size_t)m.Width * m.Height * (t.Format == TextureFormat::BGRA8 ? 4 : 1) : 0;
				mips[i] = { m.Width, m.Height, size ? Add(m.Pixels(), size) + 1 : 0, (uint32_t)size };
			}
			Places[t.Mips] = Add(mips.data(), mips.size() * sizeof(Mip));
			MipTables.push_back({ Places[t.Mips], t.NumMips });
		}
		(uint32_t&)copy.Mips = Places[t.Mips] + 1;
		if (t.Palette && !Places.count(t.Palette)) Places[t.Palette] = Add(t.Palette, 1024);
		(uint32_t&)copy.Palette = t.Palette ? Places[t.Palette] + 1 : 0;
	}
}

void SoftRenderDevice::Capture(const DrawQueue::Command& c)
{
	static int wanted = -1;
	static const char* file;
	if (wanted < 0)
	{
		const char* what = getenv("BADGE_CAPTURE");
		wanted = what && sizeof(void*) == 4 ? atoi(what) : 0;
		if (wanted) file = strchr(what, ':') + 1;
	}
	if (!wanted) return;
	static int picture;
	if (picture == wanted)
	{
		size_t at = Commands.size();
		Commands.insert(Commands.end(), (const uint8_t*)&c, (const uint8_t*)&c + c.Size);
		DrawQueue::Command& copy = *(DrawQueue::Command*)&Commands[at];
		switch ((Draw)c.Type)
		{
		case Draw::Surface:
			AddTexture(static_cast<const SurfaceCommand&>(c).Tex, static_cast<SurfaceCommand&>(copy).Tex);
			AddTexture(static_cast<const SurfaceCommand&>(c).Light, static_cast<SurfaceCommand&>(copy).Light);
			AddTexture(static_cast<const SurfaceCommand&>(c).Fog, static_cast<SurfaceCommand&>(copy).Fog);
			break;
		case Draw::Polygon: AddTexture(static_cast<const PolygonCommand&>(c).Tex, static_cast<PolygonCommand&>(copy).Tex); break;
		case Draw::Tile: AddTexture(static_cast<const TileCommand&>(c).Tex, static_cast<TileCommand&>(copy).Tex); break;
		default: break;
		}
		if ((Draw)c.Type == Draw::Present)
		{
			const uint32_t head[4] = { (uint32_t)Commands.size(), (uint32_t)Width, (uint32_t)Height, 0 };
			const uint32_t data = Base + (uint32_t)((sizeof(head) + Commands.size() + 127) & ~(size_t)127);
			auto fix = [&](auto& pointer) { uint32_t& p = (uint32_t&)pointer; if (p) p += data - 1; };
			auto texture = [&](TextureInfo& t) { if (t.NumMips) { fix(t.Mips); fix(t.Palette); } };
			for (size_t i = 0; i < Commands.size();)
			{
				DrawQueue::Command& d = *(DrawQueue::Command*)&Commands[i];
				if ((Draw)d.Type == Draw::Surface) { auto& s = static_cast<SurfaceCommand&>(d); texture(s.Tex); texture(s.Light); texture(s.Fog); }
				if ((Draw)d.Type == Draw::Polygon) texture(static_cast<PolygonCommand&>(d).Tex);
				if ((Draw)d.Type == Draw::Tile) texture(static_cast<TileCommand&>(d).Tex);
				i += d.Size;
			}
			for (auto& m : MipTables)
				for (int i = 0; i < m.second; i++) fix(((Mip*)&Data[m.first])[i].Pixels);
			FILE* f = fopen(file, "wb");
			fwrite(head, 1, sizeof(head), f);
			fwrite(Commands.data(), 1, Commands.size(), f);
			fseek(f, data - Base, SEEK_SET);
			fwrite(Data.data(), 1, Data.size(), f);
			fclose(f);
			fprintf(stderr, "CAPTURE %s: %zu bytes of commands, %zu of textures\n", file, Commands.size(), Data.size());
		}
	}
	if ((Draw)c.Type == Draw::Present) picture++;
}
