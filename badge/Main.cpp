// Headless test program: loads a map, runs frames, prints heap and work, saves pictures.
//   badge-unreal <game folder> <map> <frames> [picture prefix]
#include "Precomp.h"
#include "Engine.h"
#include "GameFolder.h"
#include "LauncherSettings.h"
#include "GameWindow.h"
#include "BadgeStats.h"
#include "MipCache.h"
#include "Input.h"
#include "SoftRenderDevice.h"
#include "Utils/CommandLine.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Actors/NavigationPoint/UNavigationPoint.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Core/UClass.h"
#include <algorithm>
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

bool BadgeKeepSettings() { return getenv("BADGE_KEEP_SETTINGS") != nullptr; }

void BadgeHeap(const char* where)
{
	auto m = mallinfo2();
	static auto peak = (long (*)(int))dlsym(RTLD_DEFAULT, "heapcap_peak");
	fprintf(stderr, "HEAP %-10s %.2f MB, peak %.2f MB\n", where, (m.uordblks + m.hblkhd) / 1048576.0, peak ? peak(1) / 1048576.0 : 0.0);
}

void BadgeCamera()
{
	static FILE* path = getenv("BADGE_PATH") ? fopen(getenv("BADGE_PATH"), "w") : nullptr; // The camera in each frame
	if (path) { const vec3& l = engine->CameraLocation; const Rotator& r = engine->CameraRotation; fprintf(path, "%f %f %f %d %d %d\n", l.x, l.y, l.z, r.Pitch, r.Yaw, r.Roll); fflush(path); }
	static const bool on = getenv("BADGE_TOUR") != nullptr;
	if (!on) return;
	static std::vector<vec3> spots;
	if (spots.empty())
		for (UActor* a : engine->Level->Actors)
			if (a && UObject::TryCast<UNavigationPoint>(a)) spots.push_back(a->Location());
	if (spots.empty()) return;
	size_t stops = (size_t)std::max(1, Frames / 4);
	size_t stop = FrameNo / 4;
	engine->CameraLocation = spots[(stop * spots.size() / stops) % spots.size()] + vec3(0.0f, 0.0f, 20.0f);
	engine->CameraRotation = Rotator(0, (FrameNo % 4) * 16384, 0);
}

bool BadgeFrame(long long tick, long long draw)
{
	static long long t, d;
	t += tick; d += draw;
	auto* dev = static_cast<SoftRenderDevice*>(engine->window->GetRenderDevice());
	static SoftRenderDevice::Counts sum;
	sum.Surfaces += dev->Last.Surfaces; sum.MeshPolys += dev->Last.MeshPolys; sum.Tiles += dev->Last.Tiles; sum.Pixels += dev->Last.Pixels;
	sum.Loads += dev->Last.Loads; sum.BytesRead += dev->Last.BytesRead;
	static long long worst; worst = std::max(worst, tick + draw);
	usleep(getenv("BADGE_TOUR") ? 1000 : 20000);
	if (++FrameNo % 30 == 0)
	{
		fprintf(stderr, "FRAME %d tick %.2f M draw %.2f M | per frame: surfaces %ld mesh %ld tiles %ld pixels %ld\n", FrameNo, t / 30e6, d / 30e6,
			sum.Surfaces / 30, sum.MeshPolys / 30, sum.Tiles / 30, sum.Pixels / 30);
		fprintf(stderr, "MIPS %.2f MB held, %ld loads, %.2f MB read\n", MipCache::Held / 1048576.0, sum.Loads, sum.BytesRead / 1048576.0);
		sum = {};
		fprintf(stderr, "WORST %.2f M\n", worst / 1e6);
		t = d = worst = 0;
		BadgeHeap("frame");
		if (getenv("BADGE_KEYS") && engine->viewport && engine->viewport->Actor())
		{
			UPlayerPawn* p = engine->viewport->Actor();
			fprintf(stderr, "PLAYER %s map %s at %.0f %.0f %.0f yaw %d health %d weapon %s menu %d\n", p->Class->Name.ToString().c_str(), engine->LevelInfo->URL.Map.c_str(),
				p->Location().x, p->Location().y, p->Location().z, p->Rotation().Yaw, p->Health(), p->Weapon() ? p->Weapon()->Class->Name.ToString().c_str() : "-", (int)p->bShowMenu());
		}
		if (!Prefix.empty()) dev->SavePPM((Prefix + std::to_string(FrameNo) + ".ppm").c_str());
	}
	if (BadgeFlybyDone()) fprintf(stderr, "FLYBY done at frame %d\n", FrameNo);
	return FrameNo < Frames;
}

// BADGE_KEYS=<file>: what a player does, one thing on each line, in order: <frame> down|up|tap <key>, <frame> mouse <dx> <dy>,
// <frame> type <text>. A tap holds the key for 2 frames. Needs BADGE_FRAME_TIME to be the same each time.
static void PollScript()
{
	struct Step { int Frame; std::string What, Key; int X, Y; };
	static std::vector<Step> steps;
	static bool read;
	if (!read)
	{
		read = true;
		if (FILE* f = fopen(getenv("BADGE_KEYS"), "r"))
		{
			char line[200], what[16], key[64], more[64];
			int frame;
			while (fgets(line, sizeof(line), f))
			{
				more[0] = 0;
				if (sscanf(line, "%d %15s %63s %63s", &frame, what, key, more) < 3) continue;
				if (!strcmp(what, "tap")) { steps.push_back({ frame, "down", key, 0, 0 }); steps.push_back({ frame + 2, "up", key, 0, 0 }); }
				else steps.push_back({ frame, what, key, atoi(key), atoi(more) });
			}
			fclose(f);
		}
		std::stable_sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) { return a.Frame < b.Frame; });
	}
	static size_t next;
	for (; next < steps.size() && steps[next].Frame <= FrameNo; next++)
	{
		const Step& s = steps[next];
		const int key = BadgeInput::KeyByName(s.Key.c_str());
		if (s.What == "mouse") BadgeInput::Mouse(s.X, s.Y);
		else if (s.What == "type") for (char c : s.Key) BadgeInput::Type(c);
		else if (key < 0) fprintf(stderr, "KEYS: no key %s\n", s.Key.c_str());
		else BadgeInput::Key(key, s.What == "down");
	}
}

int main(int argc, char** argv)
{
	if (getenv("BADGE_KEYS")) BadgeInput::Poll = PollScript;
	if (argc < 4) { fprintf(stderr, "usage: %s <game folder> <map> <frames> [picture prefix]\n", argv[0]); return 2; }
	Frames = atoi(argv[3]);
	if (argc > 4) Prefix = argv[4];
	SoftRenderDevice::SecondCore = getenv("BADGE_SECOND_CORE") != nullptr;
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
