// LD_PRELOAD heap profiler for the 32-bit build: live bytes by call site at exit.
// gcc -m32 -O2 -shared -fPIC -o heapprof.so heapprof.c -ldl
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define SLOTS (1 << 21)
#define DEPTH 9
struct Rec { void* p; unsigned size; void* bt[DEPTH]; };
static struct Rec* tab;
static __thread int busy;
static void* (*rmalloc)(size_t); static void (*rfree)(void*); static void* (*rrealloc)(void*, size_t); static void* (*raligned)(size_t, size_t);
static void* (*rcalloc)(size_t, size_t);
static char boot[65536]; static size_t bootn;
static void init(void) {
	if (tab) return; busy++;
	rmalloc = dlsym(RTLD_NEXT, "malloc"); rfree = dlsym(RTLD_NEXT, "free"); rrealloc = dlsym(RTLD_NEXT, "realloc"); raligned = dlsym(RTLD_NEXT, "aligned_alloc");
	rcalloc = dlsym(RTLD_NEXT, "calloc"); tab = rcalloc(SLOTS, sizeof(*tab)); busy--; }
static unsigned h(void* p) { return ((unsigned)(size_t)p >> 3) * 2654435761u >> 11; }
static void add(void* p, size_t n) {
	if (!p || busy) return; busy++; void* b[DEPTH + 2]; int c = backtrace(b, DEPTH + 2);
	unsigned i = h(p); while (tab[i].p && tab[i].p != (void*)1) i = (i + 1) % SLOTS;
	tab[i].p = p; tab[i].size = n; memset(tab[i].bt, 0, sizeof(tab[i].bt)); for (int k = 2; k < c; k++) tab[i].bt[k - 2] = b[k]; busy--; }
static void del(void* p) { if (!p || !tab) return; unsigned i = h(p); while (tab[i].p) { if (tab[i].p == p) { tab[i].p = (void*)1; return; } i = (i + 1) % SLOTS; } }
void* malloc(size_t n) { if (!rmalloc) { if (busy) { void* p = boot + bootn; bootn += (n + 15) & ~15; return p; } init(); } void* p = rmalloc(n); add(p, n); return p; }
void* calloc(size_t a, size_t b) { if (!rcalloc) { if (busy) { void* p = boot + bootn; bootn += (a * b + 15) & ~15; return p; } init(); } void* p = rcalloc(a, b); add(p, a * b); return p; }
void free(void* p) { if ((char*)p >= boot && (char*)p < boot + sizeof(boot)) return; if (!rfree) init(); del(p); rfree(p); }
void* realloc(void* p, size_t n) { if (!rrealloc) init(); del(p); void* q = rrealloc(p, n); add(q, n); return q; }
void* aligned_alloc(size_t a, size_t n) { if (!raligned) init(); void* p = raligned(a, n); add(p, n); return p; }
void heapprof_dump(void) { busy++; const char* fn = getenv("HEAPPROF_OUT"); FILE* f = fopen(fn ? fn : "heapprof.txt", "w");
	for (int i = 0; i < SLOTS; i++) if (tab[i].p && tab[i].p != (void*)1) { fprintf(f, "%u", tab[i].size); for (int k = 0; k < DEPTH; k++) fprintf(f, " %p", tab[i].bt[k]); fputc('\n', f); } fclose(f); busy--; }
