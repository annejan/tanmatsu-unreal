#pragma once

#include <cstdlib>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

inline void* AlignedAlloc(std::size_t alignment, std::size_t size)
{
#ifdef _MSC_VER
	return _aligned_malloc(size, alignment);
#else
	// std::aligned_alloc requires an alignment accepted by the platform and a
	// size that is an exact multiple of that alignment. Also, macOS refuse
	// alignments smaller than sizeof(void*)
	alignment = alignment < alignof(void*) ? alignof(void*) : alignment;
	const std::size_t remainder = size % alignment;
	if (remainder != 0)
		size += alignment - remainder;
#ifdef ESP_PLATFORM
	if (alignment <= 4) // What malloc gives
		return std::malloc(size);
	return heap_caps_aligned_alloc(alignment, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
	return std::aligned_alloc(alignment, size);
#endif
#endif
}

inline void AlignedFree(void* data)
{
#ifdef _MSC_VER
	_aligned_free(data);
#else
	std::free(data);
#endif
}
