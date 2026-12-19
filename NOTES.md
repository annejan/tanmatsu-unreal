# Unreal for Tanmatsu: notes

## The human's answers

- 2026-12-17: yes to a PC prototype in a local fork of SurrealEngine, then to
  test runs on the badge with nobody there.
- 2026-12-17: the repository was private until the port worked as a tech demo.
  Public since that day, on the human's word. The engine is its
  branch `surrealengine`, a submodule here. GitHub Actions is off, or
  upstream's workflow would build on each push.

## Decisions

Engine: SurrealEngine with a software renderer, 400x240, pixels read from the
SD card on demand.

Badge app: `main/` and `components/unreal/`, a speed test that leaves by
itself. Game folder `/sd/unreal`; `run.txt` there can hold the map, the seconds
and the word `profile` (the engine) or `profile drawing` (the second core), one a line. Results: `log.txt` (the line `UE result`),
`frames.csv` and `shot*.ppm` in the same folder.

Ways back to the launcher: the end of the tour; a timer from the first moment
(60 s for the start-up, then load limit + test time + 30 s, 15 s for the way
out); a task for a hang of the engine; a flag kept over a restart, so that a
run after a crash, stall or watchdog leaves and does not test again.

## Towards a playable game

The app repository waits until the game is fully playable (the human, 2026-12-17).

- Done on the PC, with scripted keys (`BADGE_KEYS`, badge/Main.cpp): the menu with its pointer, New Game, the first
  level (Vortex2), walking, turning, collision.
- Version 26, badge: without `run.txt`, or with `play` in it, the app is the game. It starts and runs; keys not tried yet.
- Keys: `Engine::LoadKeybindings` sets them once (marker `[Tanmatsu] Keys` in the user settings). In a menu the arrow
  keys move the pointer and Enter clicks (badge/Platform.cpp).
- Version 26, badge: Esc did nothing. The BSP's keyboard task has priority 0 and got no time. Version 27 raises it.
- The flight of the intro jerked (the human, with a USB mouse connected). Each mouse move or turn key changed the view
  for one picture, up to 5 degrees, until the path set it back. The path now gives the view (Engine.cpp, `PathRotation`);
  version 28. Frame times add less: a model of the two cores gives steps that are 18% too long or short at the 5th and
  95th percentile, and smoothing the game's clock improved that to 13 to 16% only, so it is not done.
- Version 27, badge: Esc arrives. The game then stopped: "Package.NewObject called with a null objclass". The card had no
  `System/UBrowser.u`, which the Multiplayer menu needs; the same folder on the PC gives the same error. Version 28
  writes "Missing game file: <name>" to the log.
- Version 28, badge: the human played about 35 seconds of Vortex2 ("plays well"), 21 to 28 frames a second, no script
  errors, 8.65 MB of PSRAM free, 13 KB of internal memory free at the end. Left with no error.
- Version 29, badge: crash on a lift in Vortex2: "Load access fault" in `xQueueSemaphoreTake` from the destructor of a
  `shared_ptr`. This C++ library makes a mutex in internal RAM for each one, and each object with a state frame has one:
  internal RAM was full. Version 30 has `_GLIBCXX_HAVE_ATOMIC_LOCK_POLICY` (see tanmatsu-xcom) and lists folders with
  `readdir`. AddressSanitizer on the PC, all 35 movers of Vortex2 and saving: one read past a palette, fixed.
- `run.txt` line 3: a file with keys for a test without hands (SurrealEngine/badge/Script.h).
- Version 29 (`PSRAM_CODE_KB=1392`: 1376 is too small now): saving and loading (PC: save, load, save over the same slot, load: same place, same picture; a save of
  Vortex2 is 2.6 MB). Not on the badge yet. Each load or level change keeps the old level in memory, 3.7 MB: upstream
  has `GC::Collect()` in UnloadMap switched off. That comes next.
- Version 30, badge (`PSRAM_CODE_KB=1392`), scripted: New Game, all 35 movers of Vortex2, a save and a load. No crash,
  internal RAM 47 KB free (13 KB in version 29). The second save failed ("stoi (value = [0])": the settings writer read
  `Key[0]=` as an index, IniFile.cpp), and the second load ran out of PSRAM.
- Version 31 (`PSRAM_CODE_KB=1408`): a level change or a load frees the old level package and the packages of content
  that nothing uses anymore (PackageManager `FreePackages`, `UnusedPackages`). `array = {}` kept its memory, so the mip
  cache never gave any back (Array.h). Saving loads only what goes into the file. PC: memory stays at 13.2 MB over six
  loads (39 MB before), the whole campaign through the real exits runs (Vortex2 to ExtremeDGen, 34 levels), heap at
  most 28.6 MB (Bluff, which alone is 24.8 MB). AddressSanitizer: saving, loading and a level change clean.
- ExtremeDGen's exit to ExtremeDark did not fire. The map holds two LevelInfos (1 and 5); the engine took the
  lowest-numbered one, but the actors point at LevelInfo5, whose `Game` was never set, so `Level.Game.SendPlayer` did
  nothing. Version 37 takes the level's first actor, as UE1 does (SurrealEngine 7982d5c8). PC: the scripted campaign
  now runs from Vortex2 to Endgame (40 levels), the first 35 exits as before, heap at most 28.6 MB (Bluff).
- Version 31, badge: NyLeve fell to 0.3 pictures a second: slow pictures give long steps, and its flies and fish need
  far more work for a long step (PC: 120 times the work at 2.5 s). Steps are now 0.1 s at most: 3.5 pictures a second,
  260 ms of game logic. Still too slow; next to profile.
- Version 32: fewer allocations in collision and events (collision buckets as arrays, hit lists sorted in place,
  event arguments on the stack). PC, NyLeve: 140 times fewer mallocs. Badge, NyLeve: game logic 410 to 170 ms,
  2.3 to 4.9 pictures a second.
- Badge, version 32, campaign script (menu, New Game, save and load, `exit -` 9 times): `bad_alloc` going from
  Ceremony to Dark. Dark's level object is 6.36 MB and was read into one buffer; after a few levels the PSRAM has no
  block that big. Version 33 reads objects over 256 KB through a 64 KB window, and a `new_handler` drops cached pixels
  when memory runs out. Version 33, same script: all 9 level changes (Vortex2 to TerraLift), 3 saves, loads, no crash,
  least PSRAM 2.6 MB, no purge was needed.
- Versions 33 to 36: point traces, actor cylinder traces and the ray setup in float on the badge (PC checks against the
  double code over the whole campaign: 0 of 5.4 million culled nodes wrong; 5 of about 600000 cylinder traces differ,
  each a hit exactly at the end of the trace), and a cache for `dynamic_cast` results (`UObject::TryCast`).
  Badge, Chizra: game logic about 500 to 400 ms. Version 35 reset the badge at its start: a `thread_local` used by a
  static constructor, before there are tasks.
- Frame rates in the version 33 campaign run (pictures a second, game logic / drawing in ms): Vortex2 8-12, NyLeve
  3.4-11.7 (logic up to 276), Dig 4-8, Dug 9-20, Passage 4-8 (logic 210), Chizra 1.6-3.7 (logic 400-570, flies and
  fish), Ceremony 6-8, Dark 11, Harobed 7, TerraLift 4.8 (drawing 170).
- Version 36, same campaign script on the badge: all 9 level changes, 3 saves, loads, no crash. Pictures a second:
  Vortex2 7-12, NyLeve 4.7-13.7, Dig 6-9, Dug 13, Passage 7.5-13, Chizra 2.6-4.2 (logic 264-367 ms), Ceremony 7-8,
  Dark 8-12, Harobed 10-13, TerraLift 4.8 (drawing 178 ms).
- Version 37, badge: TerraLift from its start 8.4-9.2 pictures a second, drawing 85 ms of which pixels 67 ms (the
  178 ms was at the campaign's arrival point). Bluff from a fresh start loads (map 22 s) and plays at 4.2-5, tick
  116-197 ms, 2.8 MB PSRAM free. Scripted campaign Terraniux to VeloraEnd (13 levels) went through; VeloraEnd to
  Bluff ended in `std::bad_alloc`.
- Version 38: sound and music. The engine's mixer works in float and double for each sample and keeps each sound
  resampled as float; badge/Audio.cpp is a mixer of its own: WAVs read from their package when they first play
  (1 MB cache), 8 and 16-bit integer mixing with linear steps, smpl loops, volume, pan and Doppler as
  AudioPlayerDevice, a limiter. Music: libxmp-lite (submodule, MIT, -Os), the song read from its package; no music
  when the largest PSRAM block is under twice the song plus 1.5 MB. 44 AppFS pages (42 before). PC: BADGE_WAV.
- Version 39: SurrealEngine's Array allocated with malloc and threw bad_alloc at once, so the new_handler never gave
  the mip cache back for the big level arrays (Bluff's BSP nodes are one 2.3 MB block). It now calls the handler, and
  the handler also drops unplayed sound samples. Failed allocations are logged with the largest free block. PC: Bluff
  takes 26.9 MB with its caches full (22 MB of live blocks), 27.4 MB when reached from VeloraEnd; after a level is
  unloaded 9.7 MB stays (base 5.9 MB, the rest cached mips and sounds).
- Version 39, badge (44 AppFS pages, 2 left): SkyBase, VeloraEnd, Bluff, DasaPass, DasaCellars through the exits, no
  crash; Bluff from VeloraEnd at 4.7-5.3 pictures a second with 0.5 MB PSRAM free at the least (no purge needed).
  Mixing takes 1.5-8% of core 1 (13 voices: 8%). No music in Bluff, DasaPass, DasaCellars: the largest block was
  2.1-2.9 MB and a song needs twice its size plus 1.5 MB, because libxmp loads from a copy in memory.
- Version 40: libxmp reads the song from its package file (xmp_load_module_from_callbacks): a song needs its own
  size plus 2.5 MB free, no copy in memory. PC: S3M and IT (QueenSong) load.
- Version 41: every pawn probing SeePlayer checked every other living pawn (three traces each, every 0.2-0.4 s), and
  the monsters then reacted to each other. UE1 shows only bIsPlayer pawns. PC game tick: Chizra 54.8M to 3.8M
  instructions a frame, NyLeve 7.0M to 2.9M (and it no longer grows with the fly swarm). Campaign unchanged.
- Version 41, badge, Chizra (run-ch: god, 250 frames): 12.5 pictures a second, tick 39 ms, drawing 32 ms
  (version 36: 2.5-4.4, tick 218-417 ms). Music plays (Chizra1, S3M). Mixing took 19.8% of core 1 with 7 voices and
  the song: libxmp was all built with -Os. Version 42 builds its mixer with -O2 (44 pages still).
- Version 42 (libxmp mixer -O2): no change, 19.9%. Version 43 splits the music off: 9.8% music, 10.3% the effects
  mixer for 7 voices, far more than its instructions: it ran from PSRAM code, which core 1's drawing evicts from
  the cache. Version 44: output at 22050 Hz (Unreal's sounds are 22050 and 11025 Hz) and the mixer in IRAM:
  mixing 13.0% of core 1 (music 7.8%), Chizra 12.6 pictures a second, pixels 31 ms (35 before).
- Version 44 played by the user: short full-screen light-blue blinks in play and in the menu, not in the flyby.
  Cause as in tanmatsu-fallout and tanmatsu-halflife: heap_caps_get_largest_free_block() in the 10 s heartbeat
  (and in the failed-allocation report) walks the PSRAM heap with interrupts off. Version 45 logs the free size only,
  and main/refresh_watch.c (from tanmatsu-halflife) logs late refreshes with the interrupted code.
  Version 45 played by the user: "it plays well", saving and loading work, no blinks seen;
  sound and music "both sounded great" (22050 Hz, effects mixer in IRAM, libxmp).
  No music after the flyby in the version 44 session: Vortex2 has no song (PC: "Map Vortex2, music none"); NyLeve plays Dusk.
- Release 0.1.0 (revision 1): data screen, release build, metadata, icons, CI. GitHub Actions was off on the
  repository; the user turned it on. The CI binary (tag v0.1.0, 2706720 bytes) ran a scripted Chizra start
  (12.7 fps), then went to /sd/apps/com.annejan.unreal as the app repository package; the user started it from the
  launcher, loaded a saved game and played. App repository pull request: Nicolai-Electronics/app-repository#324.
- To do: Chizra and NyLeve game logic (traces: the double
  setup per trace and the AABB sweep), TerraLift's drawing, the 27 s load, a screen when there is no game data.

## Unreal Tournament (from 2026-12-18)

The Steam GOTY edition (436), folder `/sd/ut`. The game picker in `main/main.c` shows when both games are on the card.

- PC: deathmatch, domination, capture the flag, assault, the intro and the game's own menu run with bots, without
  exceptions. The heap is 20 to 27 MB in a match (the badge has about 29.3 MB free at the start).
- Version 46, badge, DM-Deck16][ with 5 bots, 100 s: 3.8 to 8.0 pictures a second, tick 65 to 632 ms, no crash, no blinks.
- Version 47: `FindBestInventoryPath` did a path search for each item on the map, from the item back to the bot. One
  search from the bot gives all distances. PC: game logic 9.2 M to 4.5 M instructions a frame. Badge: 5.8 to 12.0
  pictures a second, tick 62 to 143 ms.
- Version 48: deleted actors are freed (`PackageManager::FreeDeletedActors`, at 400 of them), and a timer gives one event
  in a tick. The intro went from 42 MB and growing to 23 MB on the PC.
  Badge: the intro at 12.6 pictures a second, then a level change to a match, no crash.
- Version 49: the heartbeat logs averages and the worst frame; the tick times of versions 46 and 47 above are single
  frames. Badge, DM-Deck16][ with 5 bots: 6.0 to 9.3 pictures a second, tick 63 to 146 ms, drawing 21 to 55 ms. Freeing 401
  actors took 298 ms: to do, spread it over frames.
- Version 50: the cleanup looks only at objects made since the level started and at a list of older ones that can point to an
  actor. Badge: 83 to 105 ms for 400 actors, from 298. Version 52 frees 100 at a time: 41 to 52 ms.
- Version 51: walking does half of the traces (one for the step down, none again after a free step). PC: 13 to 19% less game
  logic. Badge, the same scripted match, averages of 80 to 90 s: version 49 7.5 pictures a second (tick 105 ms), 50 8.3 (90 ms),
  51 8.4 (85 ms). The bots play differently each time: small differences say nothing.
- Version 53: pawns that are not the player walk in steps of 60 ms, not 20 (`BADGE_WALK_STEP` on the PC). Over 64 bot
  matches the bots moved the same, for 25% less game logic. `BADGE_BOTS=1` on the PC reports the speed of each bot and the
  seconds that it wants to move and stays in place. That report showed bots stuck for 15.5% of the time, for reasons in
  SurrealEngine, all fixed:
  - `MoveTimer` never went below zero, so a blocked move never ended.
  - `PickWallAdjust` stepped aside by 1 unit. Now it looks for a jump over, or a place at a side from where the way is free.
  - `MoveTo`, `StrafeTo` and the others changed the acceleration one tick late: the pawn hit the wall again, and that
    ended the side step. This one counted most (13% to 6.5%).
  - A pawn heard of walls that it only brushed past (`MinHitWall` was not used).
  - On a wall that leans over, the slide pointed into the floor. The player had this too.
  - A fall in a corner of two walls stopped there for good.
  Now 3.9% stuck, speed 217 from 172 units a second, and game logic 8.0 M instructions a frame from 12.1 M (120 ms frames).
  Badge, DM-Deck16][ with 5 bots, one match of 50 s: 11.5 pictures a second from 8.4, tick 53 ms from 85, 0 blinks, 0 script
  errors, least PSRAM 5.0 MB.
- Version 54: "Start Unreal Tournament" crashed when the first match loaded (found by the user; it did so in all versions with
  UT). Esc in the intro goes to the entry level, which gets a player pawn. That pawn stayed there when the next map came, the
  entry level goes on ticking, and `FindRegion` took the zones of the current map: after its unload the pawn had no zone.
  Now the pawn goes when the player leaves the entry level, and zones come from the actor's own level. Behind it: the
  ladder's `LadderInventory` was dropped (an absolute travel with items), and its class references travelled as empty
  objects; they travel by name now. PC test: the menus by mouse into DM-Tutorial and DM-Oblivion, address sanitizer clean.
  A test that opens a map directly does not see any of this: go through the menus.
- Badge, version 54: menus, character, DM-Oblivion by script: 14 to 17 pictures a second, clean exit. Three rounds of the
  intro (it reloads its map after each flight): the same memory after each reload, least PSRAM 0.85 MB.
- Version 55: the ladder keeps its progress. UT renames "Player" to "Player1" in a match; the travel data went out under the
  new name and was looked up under the old one, where the data of the map before still stood. The settings (the tournament's
  saved games are in SE-User.ini) now go to the card when a script saves a class's settings and at each new map, not only at
  a clean exit. PC: win Oblivion, Stalwart opens, restart, "Player - Matches Won: 1" in the slot, resume. Badge: the same win by script, saved on the card. The test script
  has `N win -`: it ends the match with the player as the winner. `BADGE_KEEP_SETTINGS=1` writes the settings on the PC.
- Test scripts for UT go in /sd/ut, not /sd/unreal.
- Release 0.2.0 (revision 2, the code of version 55): the CI binary (tag v0.2.0, 2776544 bytes) on the badge by script:
  a bot match on DM-Deck16][ at 10 to 15 pictures a second and NyLeve at 19, no script errors, clean exits. It is in AppFS
  (version 2) and in /sd/apps/com.annejan.unreal. From now on the AppFS version of test builds is 2, as the card's revision.
- SurrealEngine's own desktop CI on the branch `surrealengine` starts by hand only (the user's decision, 2026-12-18).

## Badge results (2026-12-17, DmDeathFan, 400x240, nobody at the badge)

The tour: 16 places, 24 frames each, a full turn on each place. Averages per
frame. Every run went back to the launcher by itself.

| Run | Build | Frame | Tick | Draw | Raster | Tour |
|---|---|---|---|---|---|---|
| 1 | first | 960 ms | 749 ms | 202 ms | 123 ms | 5 of 16 places in 120 s |
| 2 | first, with the profiler | 969 ms | 756 ms | 203 ms | 123 ms | 5 of 16 |
| 3 | first, engine code in PSRAM | 949 ms | 744 ms | 195 ms | 122 ms | 5 of 16 |
| 4 | `int` conversions fixed | 278 ms | 36 ms | 237 ms | 129 ms | all 16 |
| 5 | no 64-bit conversion, short pixel loop, float traces | 158 ms | 19 ms | 138 ms | 72 ms | all 16 |
| 6 | as 5, engine code in PSRAM (`PSRAM_CODE_KB=1328`) | 149 ms | 17 ms | 131 ms | 72 ms | all 16 |

Run 6: 6.7 frames a second; the slowest place 175 ms a frame, the fastest 127,
the worst single frame 462. The profiler ran in 2 to 6.

Run 7, the castle flyby (`Unreal.unr`, the game's own benchmark; run 6's engine):
one loop, 52 s, 154 frames, **2.94 frames a second**. Frame 340 ms, tick 56,
draw 288 of which raster 123; p50 284, p90 614, worst 905. Draw without raster is
the biggest part: 166 ms, and 360 to 380 near the end of the loop, with 400 to
460 surfaces and 220 mesh polygons in view. PSRAM free at the least 15.9 MB. No
script errors. On the PC the loop is 52 s too, peak heap 12.6 MB. No profile of
it yet. This is the benchmark from now on (the human, 2026-12-17).

Runs 1 to 3 saw fewer places than run 4, so their draw times do not compare.
Loading takes 27 s: 19 s for the packages, 4 s for the map. PSRAM free after
the tour: 18 MB. The picture is right, with the HUD, from run 4 on.

Runs 1 to 3: `int32_t` is `long` on the P4, so `ToType<int&>` fell into the
general template and threw an exception in each frame, and each throw searches
all unwind data (70% of the time). Scripts' `int` arguments were 0, and the
game stayed at "LOADING".

Profile of run 4: 18% was the rasteriser's `float` to 64-bit conversion, 14%
line traces and sweeps in software `double`. Both are changed in run 5. Profile of run 5: `Raster` 37%, `BspClipper`
15%, locks (most in malloc and queues) 7%, `SampleLight` 6%, ROM 5%.

The app with the flyby is installed on the badge since run 7 (the human asked for
it; 40 pages, none left). `/sd/unreal` has the files for DmDeathFan and the flyby.

Runs 8 to 12, the same flyby (one loop, about 52 s of game time):

| Run | Change | Frames a second |
|---|---|---|
| 7, 8 | as run 6 | 2.94 |
| 9 | only what is visible is drawn: one bit a pixel for the visibility, and the spans go to the renderer | 7.14 |
| 10 | a drawing thread on the second core; sweeps in single precision | 9.27 |
| 12 | the next tick and the visibility run while the second core draws; a short row for fog | 11.71 |

Run 11 crashed at the end: the buffers were freed while the last picture was
being drawn. Run 12: 603 frames, 85.4 ms a frame: tick 15.3, draw 70.9 of which
19.6 waiting for the second core; the second core 65.3. p10 53, p50 79, p90 128,
worst 216. Script errors 0.

After run 12, PC and simulator only: surfaces drawn with the vector
instructions, 105.0 to 67.8 M instructions over six captured pictures.

Runs 13 to 25, the same flyby:

| Run | Change | Frames a second |
|---|---|---|
| 13 | vector rows: the self-test failed on the chip, so the plain loop drew | 13.30 |
| 14 | fire and water on the second core; vector rows right, but not used (the depth was not aligned) | 12.78 |
| 15 | depth on a multiple of 16; the drawing thread spins 2 ms before it sleeps | 14.82 |
| 17 | light maps in two buffers, so no wait in the middle of a frame; back faces rejected; water with vectors; light of flickering lamps kept for each lamp | 16.71 |
| 18 | the panel's buffers are not put in step with the cache: 0.1 ms, no more | 16.82 |
| 20 | only pixels that nothing covers are cleared (5.4 ms); flames of the logo with vectors | 17.90 |
| 21 | less set-up for each 16 pixels | 18.54 |
| 22 | visibility: stop when the screen is full, a ball round each surface, no box test for branches under 16 nodes (4 ms of the engine's core, which then waited) | 18.60 |
| 24 | the engine makes animated textures while it waits for the second core | 19.66 |
| 25 | light at each 16th line, not each 8th, where it changes slowly (surfaces 36.8 to 36.0 ms) | 19.82 |

Run 24: 1016 frames, 50.9 ms: tick 14.9, draw 36.0 of which 4.4 waiting; second
core 49.1 (surfaces 36.8, tiles 3.3, meshes 2.6, textures 2.5, portals 2.3).
p10 30.9, p50 46.3, p90 74.2. Frames 730 to 1016 have 260 to 490 surfaces and
take about 75 ms, on both cores.

No gain: the prefetcher of the second cache (autoload) over all PSRAM: 18.63
after a miss, 18.28 after both, 18.60 without it.

### What the vector work taught

- The picture is drawn in rows of 11.5 pixels on average: the set-up of a row
  cost more than its pixels. One set-up for each surface, light at the corners
  of a 16-pixel grid, and the mip kept for 8 lines paid more than the vectors.
- The vector instructions take only x8 to x15 and x24 to x31 as plain
  registers. Loads and stores are aligned to 16 bytes, whatever the address.
- The badge has revision 1.x silicon. The public manual describes the newer one,
  with saturation and rounding operands that this one has not. So no value may
  depend on either, and `SimdRow::Works()` compares 400 random jobs with the C++
  model at the start. If one differs, the plain loop draws.
- `tools/rvsim` runs the badge compiler's object code on captured pictures.

## Speed: how it was before the second core was used

Cheaper light and the second core are done since. Not started: the 27 s load.
Not tested on the badge: input, sound, walking, a bigger map.

## Speed: to try after the first run on the badge

From the GTA 3 session (2026-12-17), measured in that port, not here:

- Done, 6% here: engine code in PSRAM and not in flash: 7.0 to 8.2 fps there. An L2 miss costs
  1305 cycles from flash, 187 from PSRAM (Half-Life's figure). Code to copy:
  `~/Projects/tanmatsu-gta/main/psram_code/` and the ends of its
  `CMakeLists.txt` and `main/CMakeLists.txt`; the pointer goes in
  `.init_array.00010`.
- Count instructions on the PC with the badge's cache sizes (callgrind):
  `tools/profile_host.sh` there.
- Triangles: reject with cheap tests first, work out gradients at the first
  visible pixel.
- Second core: it draws the world while the first one ticks, and the first
  helps when its tick is done. 7 to 17% less time a frame in 7 of 8 blocks
  (162 to 146 ms in traffic). It paid only once the next draw list was built
  during the drawing too. Physics gets slower meanwhile, probably because of
  the shared L2 cache. Our tick is 17 of 149 ms, so the split here must be
  inside the draw: BSP clipping and the draw list on one core, `Raster` on the
  other. Code: `engine/openrw/rwengine/src/render/SoftCrew.cpp` and
  `SoftRenderer.cpp` there.
- Light held still for runs of 4 to 16 pixels: 78 to 41 instructions a pixel,
  worst picture 43 dB. `always_inline` on lambdas that work per row, no
  `std::max({...})` in them. Try it on `SampleLight`.
- Compare two ways inside one run: switch every 16 frames, leave out the first
  3 of each turn, log both means. Two runs could not show a 10% difference
  there.
- `tools/rvsim` there runs the badge compiler's object code on a captured
  frame: 25.4 M instructions, the chip counted 26.7 M.
- Already here: file reads into 128-byte-aligned buffers (`BufferedFile`).

From the review: BSP line traces and swept collision use software `double`;
the span set-up calls `__fixsfdi` twice for every 16 pixels.

## Scout results (2026-12-17, PC only)

Game data: Unreal Gold 226b, Steam
(`~/.local/share/Steam/steamapps/common/Unreal Gold`).

### Code bases

- dpjudas/SurrealEngine 9eca164: a reimplementation, zlib licence, C++20.
  Renderers: Vulkan, OpenGL, D3D11. No software renderer. Its "No AI Code
  Rule" asks that LLM-made changes are not sent as pull requests and stay in
  a fork. `Docs/Status.md`: AI not fully functional, saving not fully
  implemented, movers do not crush or return, semisolid brushes let the
  player fall through.
- fgsfdsfgs/UE1: the v200 engine source with SDL2 and a Vita port. The
  repository has no licence. It wants the v200 retail data, not Gold.
- stephank/surreal: parts of the UT 432 source only, not a full engine.

### Measured: SurrealEngine, x86-64, 400x240, a renderer that draws nothing

`tools/scout/`: the patch and the run script (paths are of the scout
session). Heap from `mallinfo2`. Packed size: the sum of `ObjSize` of the
loaded exports in the packages, without the map file itself. Instructions:
user mode, per frame, average over 60 frames, no pixel work.

| Map | Heap | Packed size | Map file | Tick | Draw front end |
|---|---|---|---|---|---|
| DmDeathFan | 86 MB | 13.8 MB | 0.4 MB | 0.9 M | 8.9 M |
| Vortex2 | 110 MB | 18.7 MB | 3.6 MB | 1.4 M | 24.8 M |
| NyLeve | 125 MB | 21.9 MB | 5.5 MB | 5.7 M | 8.3 M |
| Chizra | 163 MB | 28.0 MB | 7.3 MB | 41.3 M | 5.7 M |
| Dig | 185 MB | 24.6 MB | 6.6 MB | 6.7 M | 25.1 M |
| Dark | 211 MB | 25.6 MB | 9.5 MB | 6.9 M | 11.8 M |
| Bluff | 240 MB | 32.2 MB | 9.4 MB | 17.5 M | 31.3 M |
| SkyTown | 296 MB | 30.0 MB | 7.2 MB | 20.0 M | 19.4 M |

Where the heap goes (heaptrack, SkyTown): `ULodMesh::CheckBuffers` 146 MB
(mesh buffers for the GPU), `UMesh::Load` 53 MB (4-byte packed vertices
kept as 12-byte vectors plus 12-byte normals), textures 22 MB, BSP 11 MB,
sounds 10 MB, objects and property maps about 25 MB.

Packed size by class (Bluff): textures 11.2, sounds 9.9, meshes 7.6, script
source text 1.5, music 0.8 MB.

### Code size for the P4 (riscv32-esp-elf-gcc 15.2, -Os)

264 of 274 files compile with a small shim (`aligned_alloc`, `PATH_MAX`).
Text 2.85 MB before linking, with 238 KB for Deus Ex and other games.
`.bss` 1.1 MB. AppFS limit 3200K.

## Prototype results (2026-12-17, PC only, 32-bit x86)

The human said yes to the PC prototype. Not asked yet: badge work, pushing,
publishing. The code is in `SurrealEngine/` (now a submodule), a clone with
local branch `tanmatsu` from 9eca164. Upstream refuses code made with an LLM: never
send it there.

Gate: NyLeve under 28 MB in a 32-bit build. **Passed: peak 18.8 MB.**

Test: `tools/fly-through.sh 240 <maps>`. 240 frames, the camera visits path
nodes over the whole map and turns by 90 degrees each frame, 400x240.
Peak is the largest heap during the run, loading included.

| Map | Heap after load | Peak | Work per frame, average | Worst |
|---|---|---|---|---|
| DmDeathFan | 7.6 MB | 11.3 MB | 36 M | 75 M |
| Vortex2 | 11.2 MB | 15.7 MB | 34 M | 120 M |
| NyLeve | 11.8 MB | 18.8 MB | 38 M | 88 M |
| Dig | 15.8 MB | 24.8 MB | 58 M | 267 M |
| SkyTown | 17.7 MB | 27.0 MB | 56 M | 288 M |
| Bluff | 19.6 MB | 30.2 MB | 61 M | 254 M |

Work is x86 instructions (tick and draw), not P4 time. NyLeve, DmDeathFan and
Vortex2 also ran with a hard heap limit of 22 MB.

The first prototype needed 104 MB for NyLeve at the spawn point. What went:
pixels, mesh vertices and shadow bits stay in the package files behind one
2.5 MB cache; sounds and music keep only their place in the file; script text
is skipped and bytecode is decoded at the first run; plain `Brush` actors are
not loaded (their geometry is in the BSP); lightmaps have 8 bits a channel and
a 1 MB limit; names are stored once.

Not tested: sound (silent, its memory is not in the figures), input, walking,
menus, mirrors and warp zones on purpose, level changes, saved games. Saving a
level does not work in this build: light maps are not written. Bluff and
SkyTown read 42 and 70 MB in 240 frames, because the camera jumps; walking
must be measured on the SD card.

## Lessons for the skill
- Light-blue full-screen blinks in play and in the menu, not in a benchmark run: the third port where the cause was
  `heap_caps_get_largest_free_block()` in the heartbeat (every 10 s, and in a failed-allocation callback). The
  benchmark had its own heartbeat without it, which is why the flyby never blinked. Copying tanmatsu-halflife's
  `main/refresh_watch.c` (wrap `dw_gdma_channel_enable_ctrl`) proved the fix: 0 late refreshes in a 9-minute
  session, longest 16.7 ms. Grep a new port for the call before the first playtest. Source: components/unreal/port/
  ue_test.cpp, main/refresh_watch.c (a4c4e96). Badge: yes. Belongs: symptoms/5-picture.md.
- GitHub Actions can be off on a new public repository (not a fork) while the account's other repositories run CI:
  the push of the tag made no run. Check `gh api repos/<owner>/<repo>/actions/permissions` before the tag; turning
  it on is the human's call. The workflow's `workflow_dispatch` input `tag` then built and released the existing
  tag without moving it. Source: .github/workflows/build.yml (85ad5ca). Badge: n/a. Belongs: release.md.
- An app installed with `appfs_install` (badgelink) has no icon in the launcher: the launcher reads metadata from
  /sd/apps/<slug> or /int/apps/<slug>. Test the app repository package as it will land: `make install-sd BIN=<CI
  binary> SD_APP_DIR=/sd/apps/<slug> APP_EXECUTABLE=<name>.bin`, plus LICENSE (install-sd does not copy it).
  Source: port-kit/port-kit.mk. Badge: yes. Belongs: release.md, checklist step 13.
- Badge sound mixer: output at the game's own sample rate (Unreal: 22050 Hz) halves the mixing; libxmp's mixer at
  -O2 instead of -Os gained nothing measurable. Source: sdkconfigs/tanmatsu (bd4b21d), components/libxmp/
  CMakeLists.txt (cc811be). Badge: yes. Belongs: audio.md.
- A tracker song can be played straight from the game's package file with `xmp_load_module_from_callbacks`
  (read/seek/tell over the file): no copy of the song in memory. Source: SurrealEngine badge/Audio.cpp (v40).
  Badge: yes. Belongs: audio.md.
- Code that runs from PSRAM or flash on core 1 shares the cache with the drawing there: a small sound mixer took
  10% of core 1 for 7 voices until it moved to IRAM (IRAM_ATTR, about 1 KB). Time each part of the sound task
  separately in the heartbeat. Source: SurrealEngine badge/Audio.cpp (v44). Badge: yes. Belongs: audio.md.
- Profile the game tick by inclusive cost before speeding up its leaves: four rounds made Chizra's traces faster,
  while one call site (UPawn tick: each monster's SeePlayer check against each other pawn, which UE1 never did) was
  most of them. Source: SurrealEngine UPawn_Tick.cpp (v41). Badge: yes (Chizra 2.5-4.4 to 12.5 pictures a second). Belongs: symptoms/6-slow.md.
- A container with its own malloc (SurrealEngine's Array) skips the new_handler: a cache that gives memory back from
  the handler never sees those allocations fail. Call the handler and retry, as operator new does. Source:
  SurrealEngine Utils/Array.h reserve (9474c5d7). Badge: yes (VeloraEnd to Bluff passes in version 39). Belongs: storage-memory.md.
- A UE1 map can hold more than one LevelInfo. The level's own is `Level->Actors[0]`, not the lowest-numbered
  `LevelInfoN` object; the wrong one has no `Game`, and script calls through `Level.Game` silently do nothing.
  Source: SurrealEngine Engine.cpp GetLevelInfoObject (7982d5c8). Badge: no (PC). Belongs: symptoms.md (a level exit
  that does not fire).

- The BSP task that reads the Tanmatsu keyboard ("Tanmatsu coprocessor interrupt task") has priority 0 and reads the state of the keys, not events. A game that fills both cores gets no keys, or loses short presses: raise it with xTaskGetHandle() and vTaskPrioritySet(). Source: components/unreal/port/ue_input.cpp, tanmatsu_coprocessor.c:228. Badge: the dead keys yes, the fix not yet. Belongs: input.md.

- `esp.vmul.u16` on the P4's revision 1.x gives 65535 when the product does not fit; the manual for newer chips lets you think it wraps. Mask before you multiply, and let a simulator try both. Source: badge/SimdRow.S, tools/rvsim `RVSIM_SATURATE`. Badge: yes. Belongs: symptoms/6-slow.md.
- PIE instructions, cycles on the badge with all data in the first cache: nearly all 1; a load or `vmul` whose result the next instruction needs 2; `vmul` and then `ldxq.32` 4 for both; a taken branch 3; `fadd.s` 2, or 4 when each needs the last; 16 textured, lit pixels 296. Source: tools/ue_bench.cpp. Badge: yes. Belongs: symptoms/6-slow.md.
- `std::vector` and `malloc` in PSRAM give multiples of 4: vector code that tests the alignment and falls back does so without a word. Log which loop runs. Badge: yes. Belongs: symptoms/6-slow.md.
- To clear a 400x240 picture and its depth costs 5.4 ms a frame (384 KB through the cache). In a game with closed rooms mark pixels as bare and clear only what nothing covers. Source: SoftRenderDevice `Cover`, `Settle`. Badge: yes. Belongs: symptoms/6-slow.md.
- `tpk_profiler` can show an old place of a task: 10% of the samples of a drawing thread sat in `xTaskNotifyGive`, and a tick hook that counts `xTaskGetCurrentTaskHandle()` showed that the display task took 1%. Time each kind of work with `esp_timer` as well. Badge: yes. Belongs: diagnostics.md.
- A thread that sleeps between pieces of work costs both cores a lock each time. Spin about 2 ms first. Source: badge/DrawQueue.cpp. Badge: yes (part of 12.8 to 14.8 fps). Belongs: symptoms/6-slow.md.
- With the work split over two cores, look at which core waits after each change: 4 ms less on the one that waits gives nothing. Move small independent jobs (animated textures) to whoever is waiting, with a claim flag. Source: SoftRenderDevice `FinishLast`. Badge: yes. Belongs: symptoms/6-slow.md.
- The L2 prefetcher (`Cache_Enable_L2_Cache_Autoload`) over all PSRAM gained nothing here. Badge: yes. Belongs: symptoms/dead-ends.md.
- Measure a 3D engine's memory while the camera goes over the whole map, not at the spawn point: NyLeve was 22.7 MB standing still and 31.8 MB peak on the tour. Source: badge/Main.cpp `BadgeCamera`. Badge: no. Belongs: storage-memory.md.
- Build the PC prototype with `-m32`: pointers have the size of the P4's, and an LD_PRELOAD with a heap limit shows if a map fits. Source: badge/heapcap.c. Badge: no. Belongs: diagnostics.md.
- Unreal levels hold a Brush actor with model and polygons for each editor brush; the game does not need them. Source: Package.cpp `LoadExportObject`. Badge: no. Belongs: storage-memory.md.
- Before a field is removed as unused, search for both `.name` and `->name`. Badge: no. Belongs: scaffold/patching.md.
- A picture that differs between two builds can be a blinking light: run each build several times before you blame the change. Badge: no. Belongs: diagnostics.md.
- The stall detector of `tpk_crashlog` restarts with plain `esp_restart()`, so the same app starts again: an app that runs a test at its start loops for ever. Keep a flag in RTC_NOINIT memory and leave when it is set. Source: main/main.c `run_magic`. Badge: no (found in review). Belongs: diagnostics.md.
- `char` is unsigned on RISC-V: build engines from x86 with `-fsigned-char`. Source: components/unreal/CMakeLists.txt. Badge: no. Belongs: scaffold/toolchain.md.
- `int32_t` is `long` on the P4: C++ template specialisations for `int32_t` do not match `int`, and a general template takes the call without a warning. Add the `int` ones, and a `static_assert` in the general template. Source: VM/ExpressionValue.h. Badge: yes (960 to 278 ms a frame). Belongs: scaffold/toolchain.md.
- A C++ throw is slow: `linear_search_fdes` in a profile means exceptions, also those that are caught quietly. Source: run 2's profile. Badge: yes. Belongs: symptoms/6-slow.md.
- `(int)(int64_t)f` in a span loop calls `__fixsfdi` in ROM: 18% of a frame. Convert to `int` when the value fits. Source: badge/SoftRenderDevice.cpp `wrapToInt`. Badge: the 18% yes. Belongs: symptoms/6-slow.md.
- An engine that steps by the real frame time can spiral: a slow frame gives a long step, and swarms (NyLeve's flies) need more than linear work for it. Cap the step. Source: Engine.cpp `CalcTimeElapsed`. Badge: yes (0.3 to 3.5 pictures a second). Belongs: symptoms/6-slow.md.
- A container class with `operator=(std::initializer_list)` keeps its capacity on `x = {}`, which does not reach the move assignment: a cache that "frees" that way never gives memory back. Source: Utils/Array.h. Badge: yes. Belongs: storage-memory.md.
- A badge MCP claim runs out while a long test runs: claim for the whole test with room to spare. Badge: yes. Belongs: shared-badge.md.
- `thread_local` in code that a static constructor reaches resets the P4 at start: constructors run before FreeRTOS has tasks and TLS. Source: UObject.h `TryCast`. Badge: yes (version 35). Belongs: scaffold/toolchain.md.
- On the P4, `dynamic_cast` compares type names with `strcmp` (libsupc++ has its own `type_info::operator==` copies, which `--wrap` cannot reach): cache the result per vtable. Source: UObject.h `TryCast`. Badge: yes (12% of game logic). Belongs: symptoms/6-slow.md.
- `std::stable_sort` takes a heap buffer on each call: a malloc and a lock on the P4. Use an insertion sort for short lists. Source: CollisionHit.h. Badge: yes. Belongs: symptoms/6-slow.md.
- After a few levels the PSRAM has no big blocks left: read big objects from the file through a window, not into one buffer. Do not log the largest free block in a heartbeat: `heap_caps_get_largest_free_block()` walks the heap with interrupts off and the panel blinks light blue (next lesson). Source: ObjectStream.h. Badge: yes (`bad_alloc` going from Ceremony to Dark: a 6.36 MB level object read into one buffer; version 33 reads objects over 256 KB through a 64 KB window). Belongs: storage-memory.md.
- To move double code to float, keep the double code and check each float result against it over a long scripted run first (counters to stderr), then remove the check. Source: TraceRayModel.cpp, TraceTest.cpp. Badge: no. Belongs: diagnostics.md.
- To compare pictures of two builds, fix the frame time and run the old build twice first: the rest is noise. Source: Engine.cpp `BADGE_FRAME_TIME`. Badge: no. Belongs: diagnostics.md.
- SurrealEngine never frees an actor before the level ends (`Engine.cpp` has `GC::Collect()` commented out): each shot and
  effect stays. Watch the memory of a match over minutes, not only after the map load. A freed object needs its names
  used again too, when names are never freed. Source: PackageManager.cpp `FreeDeletedActors`. Badge: no (PC). Belongs: storage-memory.md.
- To test code that frees objects, make it run 40 times as often as in the game and build a 64-bit PC version with
  `-fsanitize=address`. Source: `BADGE_DELETED`. Badge: no (PC). Belongs: diagnostics.md.
- An event loop that catches up (`while (counter > rate)`) makes a slow machine slower: at 10 pictures a second a fast timer gives
  many events a frame. Source: UActor.cpp `Tick`. Badge: no (PC). Belongs: symptoms/6-slow.md.
