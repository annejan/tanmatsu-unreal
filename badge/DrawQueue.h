#pragma once
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Drawing commands from the engine to the second core, in order. One writer, one reader.
// Without a second core each command runs when it is written.
class DrawQueue
{
public:
	struct alignas(8) Command { uint32_t Size; uint32_t Type; }; // The size with this head, a multiple of 8

	DrawQueue(size_t bytes, std::function<void(const Command&)> run, bool secondCore);
	~DrawQueue();

	enum { MaxPart = 8 }; // A command is at most this part of the queue
	size_t MaxSize() const { return Ring.size() * 8 / MaxPart; }
	Command* Reserve(uint32_t type, size_t size); // Waits for room
	void Commit();
	void Finish(); // Waits until all is drawn
	uint32_t Mark() const { return Next; }
	void FinishTo(uint32_t mark); // Waits until all from before the mark is drawn
	bool IsDone(uint32_t mark) const { return (int32_t)(Done.load(std::memory_order_acquire) - mark) >= 0; }
	bool Holds(uint32_t mark) const { return Next - mark <= Bytes; } // Nothing is written over a command after the mark
	static void Pause();
	long long WaitTime = 0; // See BadgeInstructions()

private:
	void Work();
	void WaitFor(uint32_t free);

	std::vector<uint64_t> Ring;
	std::function<void(const Command&)> Run;
	uint32_t Bytes;
	// Counts of bytes that only grow: the place in the ring is the count modulo its size, a power of 2
	std::atomic<uint32_t> Written{ 0 }, Done{ 0 };
	uint32_t Next = 0; // Written, after the command now made
	std::atomic<bool> Asleep{ false }, Quit{ false };
	std::mutex Mutex;
	std::condition_variable Wake;
	std::thread Worker;
};
