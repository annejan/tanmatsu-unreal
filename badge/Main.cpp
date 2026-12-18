// Headless test program: loads a map, runs frames, prints heap and work, saves pictures.
//   badge-unreal <game folder> <map> <frames> [picture prefix]
#include "Precomp.h"
#include "Utils/Logger.h"
#include "Engine.h"
#include "GameFolder.h"
#include "LauncherSettings.h"
#include "GameWindow.h"
#include "BadgeStats.h"
#include "MipCache.h"
#include "BadgeAudio.h"
#include "Input.h"
#include "Script.h"
#include "SoftRenderDevice.h"
#include "Utils/CommandLine.h"
#include "VM/Frame.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Actors/NavigationPoint/UNavigationPoint.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "VM/ScriptCall.h"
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

// How the bots move (BADGE_BOTS): the distance, the falls, and the seconds that they want to move but stay in place
static void BotReport()
{
	struct Bot { vec3 last, mark; int frames = 0, falls = 0, stuck = 0, moving = 0; double way = 0.0; bool falling = false; };
	static std::map<std::string, Bot> bots;
	static const double dt = getenv("BADGE_FRAME_TIME") ? atof(getenv("BADGE_FRAME_TIME")) : 0.02;
	const int second = std::max(1, (int)(1.0 / dt));
	for (UActor* a : engine->Level->Actors)
	{
		UPawn* p = UObject::TryCast<UPawn>(a);
		if (!p || UObject::TryCast<UPlayerPawn>(a) || p->Health() <= 0) continue;
		Bot& b = bots[p->Name.ToString()];
		if (b.frames++ == 0) b.last = b.mark = p->Location();
		const double step = length(p->Location() - b.last);
		if (step < 400.0) b.way += step; // Not a teleporter or a new start
		b.last = p->Location();
		const bool falling = p->Physics() == PHYS_Falling;
		if (falling && !b.falling) b.falls++;
		b.falling = falling;
		if (dot(p->Acceleration(), p->Acceleration()) > 1.0f) b.moving++;
		if (b.frames % second == 0)
		{
			if (b.moving > second * 3 / 4 && length(p->Location() - b.mark) < 40.0f)
			{
				b.stuck++;
				UActor* to = p->MoveTarget();
				const vec3 goal = p->Destination() - p->Location();
				fprintf(stderr, "STUCK %s frame %d at %.0f %.0f %.0f state %s physics %d latent %d to %s by %.0f %.0f %.0f timer %.1f\n", p->Name.ToString().c_str(), FrameNo,
					p->Location().x, p->Location().y, p->Location().z, p->GetStateName().ToString().c_str(), (int)p->Physics(), p->StateFrame ? (int)p->StateFrame->GetLatentState() : -1,
					to ? to->Name.ToString().c_str() : "-", goal.x, goal.y, goal.z, p->MoveTimer());
				const vec3 way = p->Location() + normalize(p->Acceleration()) * 20.0f;
				for (auto& hit : engine->Level->Collision.Trace(p->Location(), way, p->CollisionHeight(), p->CollisionRadius(), true, true, false))
					fprintf(stderr, "  HIT %s at %.3f normal %.2f %.2f %.2f blocks %d %d, speed %.0f radius %.0f height %.0f\n", hit.Actor ? hit.Actor->Name.ToString().c_str() : "-", hit.Fraction,
						hit.Normal.x, hit.Normal.y, hit.Normal.z, hit.Actor ? (int)hit.Actor->bBlockActors() : -1, hit.Actor ? (int)hit.Actor->bBlockPlayers() : -1, length(p->Velocity()), p->CollisionRadius(), p->CollisionHeight());
			}
			b.mark = p->Location();
			b.moving = 0;
		}
	}
	if (FrameNo + 1 < Frames) return;
	for (auto& it : bots)
		fprintf(stderr, "BOT %s seconds %.0f speed %.0f falls %d stuck %d\n", it.first.c_str(), it.second.frames * dt, it.second.way / (it.second.frames * dt), it.second.falls, it.second.stuck);
}

bool BadgeFrame(long long tick, long long draw)
{
	static const bool report = getenv("BADGE_BOTS") != nullptr;
	if (report && engine->Level) BotReport();
	static long long t, d;
	t += tick; d += draw;
	auto* dev = static_cast<SoftRenderDevice*>(engine->window->GetRenderDevice());
	static SoftRenderDevice::Counts sum;
	sum.Surfaces += dev->Last.Surfaces; sum.MeshPolys += dev->Last.MeshPolys; sum.Tiles += dev->Last.Tiles; sum.Pixels += dev->Last.Pixels;
	sum.Loads += dev->Last.Loads; sum.BytesRead += dev->Last.BytesRead;
	static long long worst; worst = std::max(worst, tick + draw);
	usleep(getenv("BADGE_TOUR") ? 1000 : 20000);
	BadgeScript::AfterFrame();
	{
		// The sound for this frame's time: into BADGE_WAV, or nowhere (voices still end)
		static FILE* wav = getenv("BADGE_WAV") ? fopen(getenv("BADGE_WAV"), "wb") : nullptr;
		static uint32_t written = 0;
		static const double dt = getenv("BADGE_FRAME_TIME") ? atof(getenv("BADGE_FRAME_TIME")) : 0.02;
		static double owed = 0.0;
		owed += dt * BadgeAudio::Rate;
		const int frames = (int)owed;
		owed -= frames;
		std::vector<int16_t> pcm(2 * (size_t)frames);
		BadgeAudio::Fill(pcm.data(), frames);
		if (wav)
		{
			if (written == 0) fseek(wav, 44, SEEK_SET);
			fwrite(pcm.data(), 4, frames, wav);
			written += 4 * frames;
			const uint32_t rate = BadgeAudio::Rate, header[11] = { 0x46464952, 36 + written, 0x45564157, 0x20746d66, 16, 0x00020001, rate, rate * 4, 0x00100004, 0x61746164, written };
			fseek(wav, 0, SEEK_SET);
			fwrite(header, 4, 11, wav);
			fseek(wav, 0, SEEK_END);
			fflush(wav);
		}
	}
	if (getenv("HEAPPROF_FRAME") && FrameNo + 1 == atoi(getenv("HEAPPROF_FRAME"))) // The heap in play (heapprof.so)
		if (auto dump = (void (*)())dlsym(RTLD_DEFAULT, "heapprof_dump")) dump();
	if (++FrameNo % 30 == 0)
	{
		fprintf(stderr, "FRAME %d tick %.2f M draw %.2f M | per frame: surfaces %ld mesh %ld tiles %ld pixels %ld\n", FrameNo, t / 30e6, d / 30e6,
			sum.Surfaces / 30, sum.MeshPolys / 30, sum.Tiles / 30, sum.Pixels / 30);
		fprintf(stderr, "MIPS %.2f MB held, %ld loads, %.2f MB read\n", MipCache::Held / 1048576.0, sum.Loads, sum.BytesRead / 1048576.0);
		sum = {};
		fprintf(stderr, "WORST %.2f M\n", worst / 1e6);
		t = d = worst = 0;
		BadgeHeap("frame");
		if (getenv("BADGE_ACTORS") && engine->Level && FrameNo % 150 == 0)
		{
			std::map<std::string, int> count;
			for (UActor* a : engine->Level->Actors) if (a) count[a->Class->Name.ToString()]++;
			std::vector<std::pair<int, std::string>> top;
			for (auto& c : count) top.push_back({ c.second, c.first });
			std::sort(top.rbegin(), top.rend());
			fprintf(stderr, "ACTORS");
			for (size_t i = 0; i < top.size() && i < 12; i++) fprintf(stderr, " %s %d", top[i].second.c_str(), top[i].first);
			fprintf(stderr, "\n");
		}
		if (getenv("BADGE_KEYS") && engine->viewport && engine->viewport->Actor())
		{
			BadgeScript::ShowPlayer();
		}
		if (!Prefix.empty()) dev->SavePPM((Prefix + std::to_string(FrameNo) + ".ppm").c_str());
	}
	if (BadgeFlybyDone()) fprintf(stderr, "FLYBY done at frame %d\n", FrameNo);
	return FrameNo < Frames;
}

int main(int argc, char** argv)
{
	if (argc > 4) Prefix = argv[4];
	BadgeScript::Log = [](const char* line) { fprintf(stderr, "%s\n", line); };
	if (getenv("BADGE_KEYS")) BadgeInput::Poll = [] { BadgeScript::Run(FrameNo); };
	if (getenv("BADGE_KEYS") && !BadgeScript::Load(getenv("BADGE_KEYS"), Prefix)) fprintf(stderr, "KEYS: no file\n");
	if (getenv("BADGE_LOG")) Logger::Get()->SetCallback([](const LogMessageLine& line) { fprintf(stderr, "LOG %s: %s\n", line.Source.c_str(), line.Text.c_str()); });
	if (argc < 4) { fprintf(stderr, "usage: %s <game folder> <map> <frames> [picture prefix]\n", argv[0]); return 2; }
	Frames = atoi(argv[3]);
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
