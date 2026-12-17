#include "SimdRow.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

static_assert(offsetof(SimdJob, Lanes) == 352 && offsetof(SimdJob, Light) == 416 && offsetof(SimdJob, Corners) == 448);
static_assert(sizeof(void*) != 4 || (offsetof(SimdJob, Weight) == 464 && offsetof(SimdJob, U) == 468 && offsetof(SimdJob, Masks) == 480 && offsetof(SimdJob, Texture) == 488 && offsetof(SimdJob, Palette) == 492));

void SimdJob::Setup(unsigned umask, unsigned vmask, unsigned ushift, const uint8_t* texture, const void* palette)
{
	if (!Constants[Two][0])
	{
		static const uint16_t values[NumConstants] = { 2, 0, 0, 0, 64, 2048, 0x18, 0xff, 1, 8191,
			1, 0xf8, 8192, 32, 0xfc, 2048, 2048, 0xf800, 64, 0x07e0, 1, 0x8000 };
		for (int i = 0; i < NumConstants; i++)
			for (int k = 0; k < 8; k++) Constants[i][k] = values[i];
		for (int k = 0; k < 8; k++) { Lanes[0][k] = k << 8; Lanes[1][k] = k; Lanes[2][k] = (k + 8) << 8; Lanes[3][k] = k + 8; }
		Sixteen = 16;
	}
	for (int k = 0; k < 8; k++)
	{
		Constants[UMask][k] = umask;
		Constants[VMask][k] = vmask << 7;
		Constants[VScale][k] = 2 << ushift;
	}
	Texture = texture;
	Palette = palette;
}

static void Model(SimdJob& j, uint16_t* color, uint16_t* depth, int first, int end, bool blended, bool fog)
{
	for (int i = 0; i < 8; i++)
	{
		auto between = [&](const int16_t* above, const int16_t* below) { return above[i] + ((below[i] - above[i]) * j.Weight >> 8); };
		const int left = between(j.Corners[0], j.Corners[1]), right = between(j.Corners[2], j.Corners[3]);
		j.Light[0][i] = left;
		j.Light[1][i] = (right - left) * 16 >> 8;
	}
	const uint8_t* palette = (const uint8_t*)j.Palette;
	for (int i = first * 8; i < end * 8; i++)
	{
		const unsigned u = j.U + j.StepU * i, v = j.V + j.StepV * i;
		const unsigned index = ((u >> 7) & j.Constants[SimdJob::UMask][0]) | ((v & j.Constants[SimdJob::VMask][0]) * j.Constants[SimdJob::VScale][0] >> 8);
		const uint8_t* p = palette + j.Texture[index] * 4;
		const unsigned z = j.Z + 32768 + (j.StepZ * i >> 8);
		if (j.Masks[i >> 3] && !j.Masks[i >> 3][i & 7]) continue;
		int c[3];
		for (int k = 0; k < 3; k++)
		{
			c[k] = p[k] * (j.Light[0][k] + j.Light[1][k] * i) >> 8;
			if (fog) c[k] += j.Light[0][k + 4] + j.Light[1][k + 4] * i;
			c[k] = std::min(c[k], 8191);
		}
		if (blended)
		{
			if (depth[i] > z) continue;
			const int old = color[i];
			c[0] += ((old >> 8) & 0xf8) * (8192 - c[0]) >> 8; c[1] += ((old >> 3) & 0xfc) * (8192 - c[1]) >> 8; c[2] += ((old << 3) & 0xf8) * (8192 - c[2]) >> 8;
		}
		else depth[i] = z;
		color[i] = ((c[0] << 3) & 0xf800) | ((c[1] >> 2) & 0x07e0) | (c[2] >> 8);
	}
}

#ifdef SURREAL_BADGE_SIMD
extern "C"
{
	void SimdRowOpaque(SimdJob* job, uint16_t* color, uint16_t* depth, int count, int first);
	void SimdRowOpaqueFog(SimdJob* job, uint16_t* color, uint16_t* depth, int count, int first);
	void SimdRowBlend(SimdJob* job, uint16_t* color, uint16_t* depth, int count, int first);
	void SimdRowBlendFog(SimdJob* job, uint16_t* color, uint16_t* depth, int count, int first);
}

void SimdRow::Draw(SimdJob& job, uint16_t* color, uint16_t* depth, int first, int end, bool blended, bool fog)
{
	if (blended) (fog ? SimdRowBlendFog : SimdRowBlend)(&job, color + first * 8, depth + first * 8, end - first, first);
	else (fog ? SimdRowOpaqueFog : SimdRowOpaque)(&job, color + first * 8, depth + first * 8, end - first, first);
}
#else
void SimdRow::Draw(SimdJob& job, uint16_t* color, uint16_t* depth, int first, int end, bool blended, bool fog)
{
	Model(job, color, depth, first, end, blended, fog);
}
#endif

alignas(16) uint16_t SimdRow::Masks[8][9][8];

static bool Test()
{
	for (int first = 0; first < 8; first++)
		for (int end = 0; end <= 8; end++)
			for (int i = 0; i < 8; i++) SimdRow::Masks[first][end][i] = i >= first && i < end ? 65535 : 0;

	uint32_t seed = 1;
	auto random = [&](int range) { seed = seed * 1664525 + 1013904223; return (int)((seed >> 8) % (uint32_t)range); };
	static uint8_t texture[65536], palette[1024];
	for (uint8_t& t : texture) t = random(256);
	for (uint8_t& p : palette) p = random(4) ? random(256) : random(2) * 255;
	SimdJob job = {};
	for (int n = 0; n < 400; n++)
	{
		const int ushift = random(9), vshift = random(9);
		const bool blended = n & 1, fog = n & 2;
		job.Setup((1 << ushift) - 1, (1 << vshift) - 1, ushift, texture, palette);
		alignas(16) int16_t corners[4][8];
		for (int c = 0; c < 4; c++)
		{
			for (int i = 0; i < 8; i++) corners[c][i] = 16 + random(i < 4 ? 16392 : 8168);
			job.Corners[c] = corners[c];
		}
		job.Weight = random(256);
		job.U = random(32768) - 16384; job.StepU = random(2001) - 1000;
		job.V = random(32768) - 16384; job.StepV = random(2001) - 1000;
		const int z = 1 + random(65000), ze = 1 + random(65000);
		job.Z = z - 32768;
		job.StepZ = std::min(std::max((ze - z) * 256 / 15, -32768), 32767);
		const int first = random(2), end = first + 1 + random(2 - first);
		for (int i = 0; i < 2; i++) { const int from = random(8); job.Masks[i] = random(2) ? SimdRow::Masks[from][from + 1 + random(8 - from)] : nullptr; }
		alignas(16) uint16_t color[2][16], depth[2][16];
		for (int i = 0; i < 16; i++) { color[0][i] = color[1][i] = random(65536); depth[0][i] = depth[1][i] = random(65536); }
		Model(job, color[0], depth[0], first, end, blended, fog);
		SimdRow::Draw(job, color[1], depth[1], first, end, blended, fog);
		for (int i = 0; i < 16; i++)
			if (color[0][i] != color[1][i] || depth[0][i] != depth[1][i])
			{
				printf("SIMD row: test %d (%s%s), pixel %d: colour %04x, must be %04x; depth %04x, must be %04x\n", n, blended ? "blended" : "opaque", fog ? ", fog" : "", i, color[1][i], color[0][i], depth[1][i], depth[0][i]);
				return false;
			}
	}
	printf("SIMD row: right\n");
	return true;
}

bool SimdRow::Works()
{
	static const bool works = Test();
	return works;
}
