#include "SimdWater.h"
#include <algorithm>
#include <cstdio>

static int Limit(int v, int most) { return std::min(std::max(v, -most), most); }

static void Model(int16_t* pressure, int16_t* velocity, const int16_t* line, const int16_t* above, const int16_t* below, int width)
{
	for (int x = 0; x < width; x++)
	{
		int p = line[x];
		int v = Limit(velocity[x] + ((line[x - 1] + line[x + 1]) * 8192 >> 15) + ((above[x] + below[x]) * 8192 >> 15) - p, SimdWater::MaxVelocity);
		p = Limit(p + v, SimdWater::MaxPressure);
		v -= p * 164 >> 15;          // The spring
		velocity[x] = v - (v * 66 >> 15);
		pressure[x] = p - (p * 33 >> 15);
	}
}

#ifdef SURREAL_BADGE_SIMD
// In the order in which the loop reads them
extern "C" alignas(16) const int16_t SimdWaterConstants[7][8] = {
#define EIGHT(n) { n, n, n, n, n, n, n, n }
	EIGHT(8192), EIGHT(SimdWater::MaxVelocity), EIGHT(-SimdWater::MaxVelocity), EIGHT(SimdWater::MaxPressure), EIGHT(-SimdWater::MaxPressure), EIGHT(164), EIGHT(66) };
extern "C" alignas(16) const int16_t SimdWaterDamp[8] = EIGHT(33);
extern "C" void SimdWaterStep(int16_t* pressure, int16_t* velocity, const int16_t* line, const int16_t* above, const int16_t* below, int count);

static bool Works()
{
	uint32_t seed = 1;
	auto random = [&](int most) { seed = seed * 1664525 + 1013904223; return (int16_t)((int)((seed >> 8) % (uint32_t)(2 * most + 1)) - most); };
	for (int n = 0; n < 100; n++)
	{
		alignas(16) int16_t pressure[2][16], velocity[2][16], line[32], above[16], below[16];
		const int most = n & 1 ? SimdWater::MaxPressure : 100;
		for (int16_t& i : line) i = random(most);
		for (int i = 0; i < 16; i++) { above[i] = random(most); below[i] = random(most); velocity[0][i] = velocity[1][i] = random(2 * most); pressure[0][i] = pressure[1][i] = 0; }
		Model(pressure[0], velocity[0], line + 8, above, below, 16);
		SimdWaterStep(pressure[1], velocity[1], line + 8, above, below, 2);
		for (int i = 0; i < 16; i++)
			if (pressure[0][i] != pressure[1][i] || velocity[0][i] != velocity[1][i])
			{
				printf("SIMD water: test %d, place %d: pressure %d, must be %d; velocity %d, must be %d\n", n, i, pressure[1][i], pressure[0][i], velocity[1][i], velocity[0][i]);
				return false;
			}
	}
	printf("SIMD water: right\n");
	return true;
}

void SimdWater::Step(int16_t* pressure, int16_t* velocity, const int16_t* line, const int16_t* above, const int16_t* below, int width)
{
	static const bool works = Works();
	if (works) SimdWaterStep(pressure, velocity, line, above, below, width >> 3);
	else Model(pressure, velocity, line, above, below, width);
}
#else
void SimdWater::Step(int16_t* pressure, int16_t* velocity, const int16_t* line, const int16_t* above, const int16_t* below, int width)
{
	Model(pressure, velocity, line, above, below, width);
}
#endif
