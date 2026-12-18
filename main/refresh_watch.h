// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
// Counts late refreshes of the panel (refresh_watch.c). Debug builds only.
#pragma once

/// Log the refreshes since the last call, and who held each late one up.
void refresh_watch_log(void);
