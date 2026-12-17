#pragma once
// One line of the water of UWaterTexture, 8 texels at a time: with the vector instructions of the ESP32-P4
// (SimdWater.S), elsewhere with a model in C++ that gives the same numbers.
#include <cstdint>

namespace SimdWater
{
	enum { One = 4096, MaxPressure = 8191, MaxVelocity = 16383 }; // Of a pressure and a velocity
	// Makes the next pressures and velocities of a line. The others are the old pressures, with one more on each
	// side of 'line'. All places are a multiple of 16 bytes, the width is one of 8.
	void Step(int16_t* pressure, int16_t* velocity, const int16_t* line, const int16_t* above, const int16_t* below, int width);
}
