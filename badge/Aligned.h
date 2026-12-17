#pragma once
#include <cstddef>
#include <new>
#include <vector>

// The vector instructions need places that are a multiple of 16; the badge's heap gives multiples of 4
template<typename T> struct Aligned
{
	using value_type = T;
	Aligned() = default;
	template<typename U> Aligned(const Aligned<U>&) { }
	T* allocate(size_t n) { return (T*)::operator new(n * sizeof(T), std::align_val_t(64)); }
	void deallocate(T* p, size_t) { ::operator delete(p, std::align_val_t(64)); }
	bool operator==(const Aligned&) const { return true; }
};
template<typename T> using AlignedVector = std::vector<T, Aligned<T>>;
