// Headless test program: loads a map, runs frames, prints heap and work, saves pictures.
//   badge-unreal <game folder> <map> <frames> [picture prefix]
#include "Precomp.h"
#include "Engine.h"
#include "GameFolder.h"
#include "LauncherSettings.h"
#include "GameWindow.h"
#include "BadgeStats.h"
#include "MipCache.h"
#include "SoftRenderDevice.h"
#include "Utils/CommandLine.h"
#include <cstdio>
#include <cstdlib>
#include <malloc.h>
#include <unistd.h>
#include <dlfcn.h>
#include <linux/perf_event.h>
#include <sys/syscall.h>

static int Frames, FrameNo;
static std::string Prefix;

long long BadgeInstructions()
{
	static int fd = -2;
	if (fd == -2)
	{
		perf_event_attr a{};
		a.type = PERF_TYPE_HARDWARE; a.size = sizeof(a); a.config = PERF_COUNT_HW_INSTRUCTIONS;
		a.exclude_kernel = 1; a.exclude_hv = 1;
		fd = (int)syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
	}
	long long v = 0;
	if (fd >= 0 && read(fd, &v, 8) != 8) v = 0;
	return v;
}

void BadgeHeap(const char* where)
{
	auto m = mallinfo2();
	fprintf(stderr, "HEAP %-10s %.2f MB\n", where, (m.uordblks + m.hblkhd) / 1048576.0);
}

bool BadgeFrame(long long tick, long long draw)
{
	static long long t, d;
	t += tick; d += draw;
	usleep(20000);
	if (++FrameNo % 30 == 0)
	{
		auto* dev = static_cast<SoftRenderDevice*>(engine->window->GetRenderDevice());
		fprintf(stderr, "FRAME %d tick %.2f M draw %.2f M | per frame: surfaces %ld mesh %ld tiles %ld pixels %ld\n", FrameNo, t / 30e6, d / 30e6,
			dev->Count.Surfaces / 30, dev->Count.MeshPolys / 30, dev->Count.Tiles / 30, dev->Count.Pixels / 30);
		fprintf(stderr, "MIPS %.2f MB held, %ld loads, %.2f MB read\n", MipCache::Held / 1048576.0, MipCache::Loads, MipCache::BytesRead / 1048576.0);
		MipCache::Loads = 0; MipCache::BytesRead = 0;
		dev->Count = {};
		t = d = 0;
		BadgeHeap("frame");
		if (!Prefix.empty()) dev->SavePPM((Prefix + std::to_string(FrameNo) + ".ppm").c_str());
	}
	return FrameNo < Frames;
}

int main(int argc, char** argv)
{
	if (argc < 4) { fprintf(stderr, "usage: %s <game folder> <map> <frames> [picture prefix]\n", argv[0]); return 2; }
	Frames = atoi(argv[3]);
	if (argc > 4) Prefix = argv[4];
	try
	{
		Array<std::string> args;
		args.push_back(std::string("--url=") + argv[2]);
		CommandLine cmd(args);
		commandline = &cmd;
		LauncherSettings::Get().Games.SearchList.push_back(argv[1]);
		GameFolderSelection::UpdateList();
		BadgeHeap("start");
		Engine e(GameFolderSelection::GetLaunchInfo(0));
		e.Run();
	}
	catch (const std::exception& e) { fprintf(stderr, "EXCEPTION %s\n", e.what()); _Exit(1); }
	if (auto dump = (void (*)())dlsym(RTLD_DEFAULT, "heapprof_dump")) dump();
	_Exit(0);
}
