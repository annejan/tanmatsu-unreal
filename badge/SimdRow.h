#pragma once
// Draws pieces of a row, 8 pixels at a time: on the ESP32-P4 with its vector instructions (SimdRow.S), elsewhere with
// a model in C++ that gives the same numbers. A piece starts at a column that is a multiple of 16.
#include <cstdint>

// SimdRow.S knows the places of all members
struct alignas(16) SimdJob
{
	// Constants in the order in which the loop reads them, 8 times the same number each
	enum { Two, UMask, VMask, VScale, WordScale, ByteScale, ByteMask, Low8, One, Full,
		BlendOne, BlendHigh5, BlendUnit, Blend32, BlendHigh6, BlendBlue, RedScale, RedMask, GreenScale, GreenMask, One2, Sign, NumConstants };
	uint16_t Constants[NumConstants][8];
	uint16_t Lanes[4][8];       // 0 to 7 times 256, 0 to 7, 8 to 15 times 256, 8 to 15
	int16_t Light[2][8];        // Work space: the light of the first pixel, and the step
	// Red, green, blue, 0, then the same of the fog: above and below on the left, above and below 16 pixels to the right.
	// Light: 8192 is 1.0. Fog: 8160 is full. 16 more than that, for steps round down.
	const int16_t* Corners[4];
	int16_t Weight, Sixteen;    // 0 to 255: how far from above to below
	// U and V: 128 is a texel, from -64 to 64 texels and up to 128 outside. Z: the depth less 32768, its step times 256.
	int16_t U, StepU, V, StepV, Z, StepZ;
	const uint16_t* Masks[2];   // Null: all 8 pixels. Otherwise 65535 for each pixel to draw.
	const uint8_t* Texture;
	const void* Palette;        // R, G, B, A

	void Setup(unsigned umask, unsigned vmask, unsigned ushift, const uint8_t* texture, const void* palette); // At most 256x256
};

namespace SimdRow
{
	extern uint16_t Masks[8][9][8]; // [first pixel][end]
	bool Works(); // Call it first. Do the vector instructions give the same numbers as the model?
	// The pixels from 8 * first to 8 * end, of 16. Blended: draws where Z is not less than the depth, and leaves the depth.
	void Draw(SimdJob& job, uint16_t* color, uint16_t* depth, int first, int end, bool blended, bool fog);
}
