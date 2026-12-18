// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The speed test: what badge/Main.cpp does on a PC, with times in place of
// instruction counts. On the map "Unreal" it is the game's own intro, the
// flight round the castle: one loop, 52 seconds at any speed, so the number of
// frames is the score. On other maps the camera stands on path nodes all over
// the level and turns a full circle on each, 15 degrees a frame, as a player
// would look around. Each frame's times go to frames.csv at the end.
#include "Precomp.h"
#include "Engine.h"
#include "GameFolder.h"
#include "LauncherSettings.h"
#include "GameWindow.h"
#include "BadgeStats.h"
#include "MipCache.h"
#include "BadgeAudio.h"
#include "SoftRenderDevice.h"
#include "Utils/CommandLine.h"
#include "Utils/Logger.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Actors/NavigationPoint/UNavigationPoint.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include "bsp/display.h"
#include "Input.h"
#include "Script.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_timer.h"
#include "esp_freertos_hooks.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"

extern "C" void refresh_watch_log(void);
extern "C" bool ue_display_ready; // main.c: the game picker set the display up
static std::atomic<uint32_t> SoundUs; // Time in the mixer since the last heartbeat
#include "ue_port.h"

extern "C" { volatile unsigned ue_frames; bool ue_profile_drawing; }

namespace
{
	struct FrameTime { uint32_t Wall, Tick, Draw, Raster, Wait, Load, Present; uint32_t Pixels; uint16_t Surfaces, Meshes, Loads, ReadKB; };
	enum { MaxFrames = 4000, TurnFrames = 24, Stops = 16 };
	FrameTime* Times;
	std::string Folder;
	int64_t StartUs, EndUs, SecondsUs;
	uint16_t* Pictures[2];
	uint32_t PresentUs;
	enum { MaxShown = 4000 };
	uint32_t *ShownAt, *GameAt; // Of each picture: when it went to the panel, and the game's time in it
	unsigned ShownCount;
	int ScriptErrors;
	bool Playing, Flyby, FlybyDone;
	uintptr_t PanelBuffers[2];
	size_t PanelBytes;
	std::atomic<uint32_t> SyncUs, SyncsSkipped;
}

// The PPA and the panel's driver each put the whole panel buffer (768 KB) in step with the cache for each picture. Only
// the PPA writes there and only the panel reads, so once the first pictures are out there is nothing in the cache.
extern "C" esp_err_t __real_esp_cache_msync(void* address, size_t size, int flags);
extern "C" esp_err_t __wrap_esp_cache_msync(void* address, size_t size, int flags)
{
	for (uintptr_t buffer : PanelBuffers)
		if (buffer && (uintptr_t)address - buffer < PanelBytes && ue_frames > 4) { SyncsSkipped++; return ESP_OK; }
	const int64_t t = esp_timer_get_time();
	const esp_err_t result = __real_esp_cache_msync(address, size, flags);
	SyncUs += (uint32_t)(esp_timer_get_time() - t);
	return result;
}

// Who runs on the second core? Asked in each tick.
static struct { TaskHandle_t Task; uint32_t Ticks; } Runners[12];
static void IRAM_ATTR CountRunner()
{
	const TaskHandle_t now = xTaskGetCurrentTaskHandle();
	for (auto& r : Runners)
	{
		if (!r.Task) r.Task = now;
		if (r.Task == now) { r.Ticks++; return; }
	}
}

static void FindPanelBuffers()
{
	esp_lcd_panel_handle_t panel = nullptr;
	void *a = nullptr, *b = nullptr;
	size_t width = 0, height = 0;
	bsp_display_color_format_t format = {};
	bsp_display_endianness_t order = {};
	if (bsp_display_get_parameters(&width, &height, &format, &order) != ESP_OK || bsp_display_get_panel(&panel) != ESP_OK ||
		esp_lcd_dpi_panel_get_frame_buffer(panel, 2, &a, &b) != ESP_OK) return;
	PanelBytes = width * height * 2;
	PanelBuffers[0] = (uintptr_t)a;
	PanelBuffers[1] = (uintptr_t)b;
}

long long BadgeInstructions() { return esp_timer_get_time(); } // Microseconds here

bool BadgeKeepSettings() { return Playing; }

void BadgeHeap(const char* where)
{
	tpk_sdlog_printf("UE heap %s at %lld ms: PSRAM %u free, least %u; internal %u free\n", where, esp_timer_get_time() / 1000,
		(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
		(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
	tpk_sdlog_sync();
	tpk_crashlog_progress();
}

void BadgeCamera()
{
	if (Playing || Flyby) return; // The player or the level moves the camera
	static std::vector<vec3> spots;
	if (spots.empty())
		for (UActor* a : engine->Level->Actors)
			if (a && UObject::TryCast<UNavigationPoint>(a)) spots.push_back(a->Location());
	if (spots.empty()) return;
	size_t stop = (ue_frames / TurnFrames) % Stops;
	engine->CameraLocation = spots[(stop * spots.size() / Stops) % spots.size()] + vec3(0.0f, 0.0f, 20.0f);
	engine->CameraRotation = Rotator(0, (int)(ue_frames % TurnFrames) * (65536 / TurnFrames), 0);
}

bool BadgeFrame(long long tick, long long draw)
{
	auto* dev = static_cast<SoftRenderDevice*>(engine->window->GetRenderDevice());
	const int64_t now = esp_timer_get_time();
	static int64_t last;
	const uint32_t wall = last ? (uint32_t)(now - last) : 0; // From the end of the last drawing to this one's
	last = now;
	if (!StartUs) { StartUs = now; EndUs = now + SecondsUs; }

	// The pixel work is that of the picture before this one
	const auto& drawn = dev->Last;
	if (Times && ue_frames < MaxFrames)
		Times[ue_frames] = { wall, (uint32_t)tick, (uint32_t)draw, (uint32_t)drawn.RasterTime, (uint32_t)drawn.WaitTime, (uint32_t)drawn.LoadTime, PresentUs, (uint32_t)drawn.Pixels,
			(uint16_t)drawn.Surfaces, (uint16_t)drawn.MeshPolys, (uint16_t)drawn.Loads, (uint16_t)(drawn.BytesRead / 1024) };

	if (Playing)
	{
		static int64_t second;
		static unsigned frames;
		static uint64_t tickSum, drawSum, rasterSum, waitSum;
		static uint32_t worst;
		tickSum += tick; drawSum += draw; rasterSum += drawn.RasterTime; waitSum += drawn.WaitTime;
		worst = std::max(worst, wall);
		BadgeScript::AfterFrame();
		ue_frames = ue_frames + 1;
		tpk_crashlog_progress();
		if (ue_frames % 16 == 0) vTaskDelay(1); // The idle task of this core
		if (now - second >= 10000000)
		{
			const double n = std::max(1u, ue_frames - frames);
			if (second) tpk_sdlog_printf("UE play: %.1f frames a second, worst frame %.0f ms; average tick %.1f ms, draw %.1f ms (pixels %.1f, waiting %.1f); PSRAM %u free, least %u; internal %u; mips %u KB, purged %u\n", (ue_frames - frames) * 1e6 / (now - second),
				worst / 1e3, tickSum / n / 1e3, drawSum / n / 1e3, rasterSum / n / 1e3, waitSum / n / 1e3, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
				(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)(MipCache::Held / 1024), (unsigned)MipCache::Purges);
			if (second)
			{
				int voices = 0, kilobytes = 0;
				uint32_t busy = 0;
				BadgeAudio::Stats(voices, kilobytes, busy);
				const uint32_t mixUs = SoundUs.exchange(0);
				tpk_sdlog_printf("UE sound: %d voices, %d KB of samples, mixing %.1f%% of core 1 (music %.1f%%)\n", voices, kilobytes, mixUs * 100.0 / (now - second), busy * 100.0 / (now - second));
#if !CONFIG_LOG_DEFAULT_LEVEL_NONE
				refresh_watch_log(); // Late refreshes of the panel, and who held them up (main/refresh_watch.c)
#endif
			}
			if (ue_script[0]) BadgeScript::ShowPlayer();
			second = now;
			frames = ue_frames;
			tickSum = drawSum = rasterSum = waitSum = 0;
			worst = 0;
		}
		return !ue_leaving;
	}

	if (GameAt && ue_frames < MaxShown) GameAt[ue_frames] = (uint32_t)(engine->TotalTime * 1e6);
	if (ue_frames % 96 == 5 && !getenv("UE_NO_SHOTS"))
	{
		// The time of the picture is not the game's: hide it from its clock and from ours
		int64_t s = esp_timer_get_time();
		dev->SavePPM((Folder + "/shot" + std::to_string(ue_frames / 96) + ".ppm").c_str());
		BadgeHeap("frame");
		s = esp_timer_get_time() - s;
		engine->lastTime += s; EndUs += s; last += s;
	}
	if (ue_frames == 0) esp_register_freertos_tick_hook_for_cpu(CountRunner, 1);
	ue_frames = ue_frames + 1;
	tpk_crashlog_progress();
	if (ue_frames == 1 && ue_profile_drawing) tpk_profiler_start(xTaskGetHandle("ue-draw"), 1);
	if (ue_frames % 16 == 0) vTaskDelay(1); // The idle task of this core
	if (Flyby) FlybyDone = BadgeFlybyDone();
	return !(Flyby ? FlybyDone : ue_frames >= TurnFrames * Stops) && esp_timer_get_time() < EndUs;
}

static uint32_t Percentile(std::vector<uint32_t>& v, int p) { return v.empty() ? 0 : v[std::min(v.size() - 1, v.size() * p / 100)]; }

static void Report()
{
	const int n = std::min<int>(ue_frames, MaxFrames);
	std::vector<uint32_t> all;
	uint64_t wall = 0, tick = 0, draw = 0, raster = 0, wait = 0, load = 0, present = 0, pixels = 0;
	for (int i = 0; i < n; i++)
	{
		const FrameTime& f = Times[i];
		if (i) all.push_back(f.Wall);
		wall += f.Wall; load += f.Load; tick += f.Tick; draw += f.Draw; raster += f.Raster; wait += f.Wait; present += f.Present; pixels += f.Pixels;
	}
	std::sort(all.begin(), all.end());
	if (n > 1)
		tpk_sdlog_printf("UE result: %s, %d frames, %.2f frames a second; average frame %.1f ms: tick %.1f ms, draw %.1f ms of which waiting for the second core %.1f ms; second core %.1f ms, card %.1f ms, present %.1f ms, %u pixels; frame p10 %.1f p50 %.1f p90 %.1f worst %.1f ms\n",
			Flyby ? FlybyDone ? "castle flyby complete" : "castle flyby cut short" : n == TurnFrames * Stops ? "tour complete" : "tour cut short", n, (n - 1) * 1e6 / wall, wall / 1e3 / (n - 1), tick / 1e3 / n, draw / 1e3 / n, wait / 1e3 / n, raster / 1e3 / n, load / 1e3 / n, present / 1e3 / n, (unsigned)(pixels / n),
			Percentile(all, 10) / 1e3, Percentile(all, 50) / 1e3, Percentile(all, 90) / 1e3, all.back() / 1e3);
	if (n)
	{
		static const char* const names[] = { "clear", "clear depth", "scene", "stencil", "surfaces", "meshes", "portals", "tiles", "flash", "present", "textures" };
		std::string line = "UE second core:";
		for (int i = 0; i < 11; i++) { char text[48]; snprintf(text, sizeof(text), " %s %.2f", names[i], SoftRenderDevice::TypeTime[i] / 1e3 / n); line += text; }
		tpk_sdlog_printf("%s ms a frame\n", line.c_str());
	}
	esp_deregister_freertos_tick_hook_for_cpu(CountRunner, 1);
	std::string runners;
	for (auto& r : Runners)
		if (r.Task) runners += std::string(" ") + pcTaskGetName(r.Task) + " " + std::to_string(r.Ticks);
	tpk_sdlog_printf("UE ticks on the second core:%s\n", runners.c_str());
	if (n) tpk_sdlog_printf("UE cache: %.2f ms of syncs a frame, %u skipped\n", SyncUs / 1e3 / n, (unsigned)SyncsSkipped);
	if (FILE* f = fopen((Folder + "/frames.csv").c_str(), "w"))
	{
		fprintf(f, "frame,wall_us,tick_us,draw_us,raster_us,wait_us,load_us,present_us,pixels,surfaces,meshes,loads,read_kb,game_us,shown_us\n");
		for (int i = 0; i < n; i++)
		{
			const FrameTime& t = Times[i];
			fprintf(f, "%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", i, (unsigned)t.Wall, (unsigned)t.Tick, (unsigned)t.Draw, (unsigned)t.Raster, (unsigned)t.Wait, (unsigned)t.Load, (unsigned)t.Present, (unsigned)t.Pixels, t.Surfaces, t.Meshes, t.Loads, t.ReadKB, (unsigned)(GameAt ? GameAt[i] : 0), (unsigned)(ShownAt ? ShownAt[i] : 0));
		}
		fclose(f);
	}
}


static int Run(const char* folder, const char* map)
{
	Folder = folder;
	for (uint16_t*& p : Pictures) p = tpk_display_alloc_buffer(400, 240);
	if ((!Times && !Playing) || !Pictures[0] || !Pictures[1] || (ue_display_ready ? tpk_display_set_picture_size(400, 240) : tpk_display_init(400, 240)) != ESP_OK) { tpk_sdlog_printf("UE no memory for the test\n"); return 1; }
	FindPanelBuffers();
	setenv("HOME", folder, 1);
	// Each allocation that fails, before the new_handler gives back cached memory: its size and the free PSRAM.
	// Not the largest free block: heap_caps_get_largest_free_block() walks the heap with interrupts off,
	// the panel's refresh comes late, and the panel blinks light blue (the heartbeat did that up to version 44).
	heap_caps_register_failed_alloc_callback([](size_t size, uint32_t caps, const char* function)
	{
		static int logged;
		if (logged++ < 20)
			tpk_sdlog_printf("UE alloc of %u bytes failed (caps 0x%x); PSRAM %u free\n", (unsigned)size, (unsigned)caps,
				(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
	});
	// The sound: a task on core 1 pulls from the mixer
	BadgeAudio::Rate = TPK_AUDIO_SAMPLE_RATE;
	tpk_audio_start([](int16_t* samples, int frames)
	{
		const int64_t t = esp_timer_get_time();
		BadgeAudio::Fill(samples, frames);
		SoundUs += (uint32_t)(esp_timer_get_time() - t);
	});
	SoftRenderDevice::SecondCore = true;
	SoftRenderDevice::Present = [](uint16_t* picture)
	{
		const int64_t t = esp_timer_get_time();
		if (ue_leaving) vTaskDelay(portMAX_DELAY); // The app restarts: the PPA must be idle
		if (picture && ShownAt && ShownCount < MaxShown) ShownAt[ShownCount++] = (uint32_t)t;
		if (picture) tpk_display_present_async(picture);
		uint16_t* next = picture == Pictures[0] ? Pictures[1] : Pictures[0];
		while (tpk_display_picture_busy(next)) vTaskDelay(1);
		PresentUs = (uint32_t)(esp_timer_get_time() - t);
		return next;
	};
	try
	{
		Logger::Get()->SetCallback([](const LogMessageLine& line)
		{
			// A script error costs an exception, 100 ms and more: show the first ones, count all
			static int lines;
			if (line.Text.find("rror") != std::string::npos) { ScriptErrors++; lines = 8; }
			if (line.Text.find("Missing game file") != std::string::npos || line.Text.find("could not load") != std::string::npos || line.Text.find("Saved game") != std::string::npos || line.Text.find("Saving error") != std::string::npos || line.Text.find("Unloaded") == 0 || line.Text.find("Freed") == 0 || line.Text.find("usic") != std::string::npos)
			{
				tpk_sdlog_printf("UE log %s: %s\n", line.Source.c_str(), line.Text.c_str());
				return;
			}
			if (lines > 0 && ScriptErrors <= 12) { lines--; tpk_sdlog_printf("UE log %s: %s\n", line.Source.c_str(), line.Text.c_str()); }
		});
		Array<std::string> args;
		if (*map) args.push_back(std::string("--url=") + map);
		static CommandLine cmd(args);
		commandline = &cmd;
		LauncherSettings::Get().Games.SearchList.push_back(folder);
		GameFolderSelection::UpdateList();
		BadgeHeap("start");
		// Never destroyed: the badge restarts after the test
		Engine* e = new Engine(GameFolderSelection::GetLaunchInfo(0));
		e->Run();
	}
	catch (const std::exception& e) { tpk_sdlog_printf("UE EXCEPTION %s\n", e.what()); if (!Playing) Report(); return 1; }
	catch (...) { tpk_sdlog_printf("UE EXCEPTION of an unknown type\n"); if (!Playing) Report(); return 1; }
	if (!Playing) Report();
	tpk_sdlog_printf("UE script errors: %d\n", ScriptErrors);
	BadgeHeap("end");
	return 0;
}

extern "C" int ue_speed_test(const char* folder, const char* map, int seconds)
{
	Flyby = strcasecmp(map, "Unreal") == 0;
	SecondsUs = (int64_t)seconds * 1000000;
	Times = (FrameTime*)heap_caps_calloc(MaxFrames, sizeof(FrameTime), MALLOC_CAP_SPIRAM);
	ShownAt = (uint32_t*)heap_caps_calloc(MaxShown, 4, MALLOC_CAP_SPIRAM);
	GameAt = (uint32_t*)heap_caps_calloc(MaxShown, 4, MALLOC_CAP_SPIRAM);
	return Run(folder, map);
}

extern "C" int ue_play(const char* folder, const char* map)
{
	Playing = true;
	BadgeScript::Log = [](const char* line) { tpk_sdlog_printf("UE %s\n", line); };
	const std::string script = std::string(folder) + "/" + ue_script;
	if (ue_script[0] && BadgeScript::Load(script.c_str(), std::string(folder) + "/shot-"))
		BadgeInput::Poll = [] { tpk_crashlog_progress(); BadgeScript::Run(ue_frames); };
	else
		ue_input_start();
	return Run(folder, map);
}
