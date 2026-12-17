#include "Precomp.h"
#include "DrawQueue.h"
#include "BadgeStats.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#endif

static const uint32_t Skip = 0xffffffff; // The rest of the ring is too short for the next command

#ifdef ESP_PLATFORM
static const int Patience = 10000; // About 2 ms
#else
static const int Patience = 200;
#endif

static inline void Pause()
{
#ifdef ESP_PLATFORM
	for (int i = 0; i < 64; i++) __asm__ volatile("nop");
#else
	std::this_thread::yield();
#endif
}

DrawQueue::DrawQueue(size_t bytes, std::function<void(const Command&)> run, bool secondCore) : Ring(bytes / 8), Run(std::move(run)), Bytes((uint32_t)bytes)
{
	if (!secondCore) return;
#ifdef ESP_PLATFORM
	esp_pthread_cfg_t old = esp_pthread_get_default_config(), cfg = old;
	cfg.stack_size = 12 * 1024; // It reads textures from the card too
	cfg.prio = 5;
	cfg.pin_to_core = 1;
	cfg.thread_name = "ue-draw";
	cfg.stack_alloc_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
	esp_pthread_set_cfg(&cfg);
	Worker = std::thread([this] { Work(); });
	esp_pthread_set_cfg(&old);
#else
	Worker = std::thread([this] { Work(); });
#endif
}

DrawQueue::~DrawQueue()
{
	if (!Worker.joinable()) return;
	Finish();
	{
		std::lock_guard<std::mutex> lock(Mutex);
		Quit = true;
	}
	Wake.notify_one();
	Worker.join();
}

void DrawQueue::WaitFor(uint32_t free)
{
	if (Bytes - (Next - Done.load(std::memory_order_acquire)) >= free) return;
	long long start = BadgeInstructions();
	while (Bytes - (Next - Done.load(std::memory_order_acquire)) < free) Pause();
	WaitTime += BadgeInstructions() - start;
}

DrawQueue::Command* DrawQueue::Reserve(uint32_t type, size_t size)
{
	size = (size + 7) & ~(size_t)7;
	uint32_t at = Next & (Bytes - 1);
	if (at + size > Bytes)
	{
		const uint32_t rest = Bytes - at;
		WaitFor(rest);
		*(Command*)&Ring[at / 8] = { rest, Skip };
		Next += rest;
		Commit();
		at = 0;
	}
	WaitFor((uint32_t)size);
	Command* c = (Command*)&Ring[at / 8];
	*c = { (uint32_t)size, type };
	Next += (uint32_t)size;
	return c;
}

void DrawQueue::Commit()
{
	if (!Worker.joinable())
	{
		uint32_t at = Written.load();
		const Command& c = *(const Command*)&Ring[(at & (Bytes - 1)) / 8];
		if (c.Type != Skip) Run(c);
		Written = Next;
		Done = Next;
		return;
	}
	Written.store(Next);
	if (Asleep.load())
	{
		std::lock_guard<std::mutex> lock(Mutex);
		Wake.notify_one();
	}
}

void DrawQueue::Finish() { WaitFor(Bytes); }
void DrawQueue::FinishTo(uint32_t mark) { if ((int32_t)(Next - mark) < (int32_t)Bytes) WaitFor(Bytes - (Next - mark)); }

void DrawQueue::Work()
{
	uint32_t at = 0;
	while (true)
	{
		// To sleep and wake costs both cores a lock, so it only sleeps when the engine is not drawing
		for (int i = 0; i < Patience && Written.load(std::memory_order_acquire) == at; i++) Pause();
		if (Written.load(std::memory_order_acquire) == at)
		{
			std::unique_lock<std::mutex> lock(Mutex);
			Asleep = true;
			Wake.wait(lock, [&] { return Quit || Written.load() != at; });
			Asleep = false;
			if (Written.load() == at) return; // Quit
		}
		const Command& c = *(const Command*)&Ring[(at & (Bytes - 1)) / 8];
		const uint32_t size = c.Size;
		if (c.Type != Skip) Run(c);
		at += size;
		Done.store(at, std::memory_order_release);
	}
}
