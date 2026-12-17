// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/// Run the speed test: load `map`, fly through it for `seconds`, write the
/// frame times and pictures to `folder`. Returns 0 when all went well.
int ue_speed_test(const char* folder, const char* map, int seconds);
/// Play the game: from `map`, or from the game's own start when it is empty. Returns when the player quits.
int ue_play(const char* folder, const char* map);
/// In play mode: a file in the folder with what a player does, or "" (SurrealEngine/badge/Script.h).
extern char ue_script[32];
/// Keys and mouse, from ue_input.cpp.
void ue_input_start(void);
void ue_input_stop(void);
/// Back to the launcher, from any task (main.c).
void ue_leave(const char* why);
/// Profile the second core, which draws, from the first frame on.
extern bool ue_profile_drawing;
/// Frames made since the start.
extern volatile unsigned ue_frames;
/// The app leaves: no more pictures.
extern volatile bool ue_leaving;
#ifdef __cplusplus
}
#endif
