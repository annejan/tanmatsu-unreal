// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Draws one picture from badge/Capture.cpp with badge/SoftRenderDevice.cpp, in rvsim or on the PC.
#define private public
#include "Precomp.h"
#include "SoftRenderDevice.h"
#undef private
#include "MipCache.h"
#include "SimdRow.h"
#include "SimdWater.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include <cstdio>
#include <cstdlib>

size_t MipCache::Budget, MipCache::Held;
std::atomic<uint32_t> MipCache::Loads, MipCache::BytesRead, MipCache::LoadTime;
void MipCache::NextFrame() { }
long long BadgeInstructions() { return 0; }
void SoftRenderDevice::Capture(const DrawQueue::Command&) { }
DrawQueue::~DrawQueue() { }
DrawQueue::DrawQueue(size_t, std::function<void(const Command&)>, bool) { }
DrawQueue::Command* DrawQueue::Reserve(uint32_t, size_t) { return nullptr; }
void DrawQueue::Commit() { }
void DrawQueue::Finish() { }
void DrawQueue::FinishTo(uint32_t) { }
void DrawQueue::Pause() { }

#ifdef __riscv
extern "C" {
extern char _end[];
static char* Top;
static uint32_t call(uint32_t number, uint32_t value)
{
	register uint32_t a0 __asm__("a0") = value;
	register uint32_t a7 __asm__("a7") = number;
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
	return a0;
}
void* malloc(size_t n) // Never freed
{
	if (!Top) Top = _end;
	uintptr_t p = ((uintptr_t)Top + 127) & ~(uintptr_t)127;
	Top = (char*)(p + n);
	return (void*)p;
}
void free(void*) { }
void* memalign(size_t, size_t n) { return malloc(n); } // At most 128
void* aligned_alloc(size_t, size_t n) { return malloc(n); }
int printf(const char* text, ...) { __builtin_va_list l; __builtin_va_start(l, text); for (const char* c = text; *c; c++) if (*c == '%') { call(1, __builtin_va_arg(l, uint32_t)); } call(2, (uint32_t)text); return 0; }
int puts(const char* text) { call(2, (uint32_t)text); return 0; }
void abort() { call(2, (uint32_t)"abort"); call(0, 0); for (;;) { } }
int draw(uint8_t* image, const char* picture);
void begin(uint8_t* image) { call(1, draw(image, nullptr)); call(0, 0); }
__attribute__((naked, section(".text.start"))) void _start() { __asm__(".option push\n.option norelax\nla gp, __global_pointer$\n.option pop\nj begin"); }
}
void* operator new(size_t n) { return malloc(n); }
void* operator new[](size_t n) { return malloc(n); }
void operator delete(void*) noexcept { }
void* operator new(size_t n, std::align_val_t) { return malloc(n); }
void operator delete(void*, std::align_val_t) noexcept { }
void operator delete(void*, size_t) noexcept { }
void operator delete[](void*) noexcept { }
static void count(bool on) { call(on ? 3 : 4, 0); }
#else
#include <sys/mman.h>
static void count(bool) { }
extern "C" int draw(uint8_t* image, const char* picture);
int main(int argc, char** argv)
{
	FILE* f = fopen(argv[1], "rb");
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	rewind(f);
	void* image = mmap((void*)0x20000000, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	if (image == MAP_FAILED || fread(image, 1, size, f) != (size_t)size) return 1;
	printf("%d\n", draw((uint8_t*)image, argc > 2 ? argv[2] : nullptr));
}
#endif

extern "C" int draw(uint8_t* image, const char* picture)
{
	const uint32_t* head = (const uint32_t*)image;
	alignas(16) static char memory[sizeof(SoftRenderDevice)];
	SoftRenderDevice& d = *new(memory) SoftRenderDevice(nullptr);
	const size_t pixels = (size_t)head[1] * head[2];
	d.Width = head[1];
	d.Height = head[2];
	d.Buffer.assign(pixels, 0);
	d.Depth.assign(pixels, 0);
	d.Stencil.assign(pixels, 0);
	d.BareWords = (d.Width + 31) / 32;
	d.Bare.assign((size_t)d.BareWords * d.Height, 0);
	d.Color = d.Buffer.data();
#ifdef __riscv
	call(1, SimdRow::Works());
	alignas(16) static int16_t water[5][32];
	SimdWater::Step(water[0], water[1], water[2] + 8, water[3], water[4], 8); // Tests itself
#endif
	count(true);
	for (uint32_t at = 0; at < head[0];)
	{
		const auto& c = *(const DrawQueue::Command*)(image + 16 + at);
		d.Run(c);
		at += c.Size;
	}
	count(false);
	uint32_t sum = 0;
	for (size_t i = 0; i < pixels; i++) sum = sum * 31 + d.Complete.Picture[i];
#ifdef __riscv
	call(5, (uint32_t)d.Complete.Picture);
#else
	if (picture) d.SavePPM(picture);
#endif
	return (int)sum;
}
