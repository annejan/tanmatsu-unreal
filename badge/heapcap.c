// LD_PRELOAD for the 32-bit build: live and peak heap, and a limit like the badge's (HEAPCAP_MB).
// gcc -m32 -O2 -fno-builtin -shared -fPIC -o heapcap.so heapcap.c -ldl
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void* (*rmalloc)(size_t); static void (*rfree)(void*); static void* (*rrealloc)(void*, size_t); static void* (*raligned)(size_t, size_t);
static long live, peak, cap = -1; static int busy; static char boot[65536]; static size_t bootn;
static void init(void) { busy = 1; rmalloc = dlsym(RTLD_NEXT, "malloc"); rfree = dlsym(RTLD_NEXT, "free"); rrealloc = dlsym(RTLD_NEXT, "realloc"); raligned = dlsym(RTLD_NEXT, "aligned_alloc");
	const char* e = getenv("HEAPCAP_MB"); cap = e ? (long)(atof(e) * 1048576) : 0; busy = 0; }
static int full(size_t n) { if (cap > 0 && live + (long)n > cap) { fprintf(stderr, "HEAPCAP: %lu bytes refused, %.2f MB live\n", (unsigned long)n, live / 1048576.0); errno = ENOMEM; return 1; } return 0; }
static void* add(void* p) { if (p) { live += malloc_usable_size(p) + 4; if (live > peak) peak = live; } return p; }
static void sub(void* p) { if (p) live -= malloc_usable_size(p) + 4; }
void* malloc(size_t n) { if (!rmalloc) { if (busy) { void* p = boot + bootn; bootn += (n + 15) & ~15; return p; } init(); } return full(n) ? 0 : add(rmalloc(n)); }
void* calloc(size_t a, size_t b) { void* p = malloc(a * b); if (p) memset(p, 0, a * b); return p; }
void free(void* p) { if ((char*)p >= boot && (char*)p < boot + sizeof(boot)) return; if (!rfree) init(); sub(p); rfree(p); }
void* realloc(void* p, size_t n) { if (!rrealloc) init(); if (full(n)) return 0; sub(p); return add(rrealloc(p, n)); }
void* aligned_alloc(size_t a, size_t n) { if (!raligned) init(); return full(n) ? 0 : add(raligned(a, n)); }
long heapcap_peak(int reset) { long p = peak; if (reset) peak = live; return p; }
