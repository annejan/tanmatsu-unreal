#pragma once
#include <cstddef>
// Texture pixels read from the package files on demand, least recently used out first.
class MipCache
{
public:
	static void NextFrame();
	static size_t Budget;
	static size_t Held;
	static long Loads;
	static size_t BytesRead;
	static long long LoadTime; // see BadgeInstructions()
};
