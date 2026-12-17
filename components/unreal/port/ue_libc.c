// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
// POSIX calls that std::filesystem and the engine link to and the badge does not have.
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int lstat(const char* path, struct stat* st) { return stat(path, st); }
