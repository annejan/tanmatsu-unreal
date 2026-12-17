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
/// Profile the second core, which draws, from the first frame on.
extern bool ue_profile_drawing;
/// Frames made since the start.
extern volatile unsigned ue_frames;
/// The app leaves: no more pictures.
extern volatile bool ue_leaving;
#ifdef __cplusplus
}
#endif
