#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
// Texture pixels read from the package files on demand, least recently used out first.
class MipCache
{
public:
	static void NextFrame();
	static void CloseFiles(); // Before a package file is replaced or its package goes away. Only while nothing is drawn
	static size_t Budget;
	static size_t Held;
	// When new finds no memory, the pixels nothing draws now go, and new tries again
	static std::atomic<uint32_t> Purges;
	static size_t Purge();
	// Since the start, of both cores. They only grow.
	static std::atomic<uint32_t> Loads, BytesRead;
	static std::atomic<uint32_t> LoadTime; // see BadgeInstructions()
};
