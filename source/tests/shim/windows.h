/* Test-only: just enough of the Win32 API (on POSIX) to run the real plugin sources on Linux. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
typedef void *HANDLE; typedef uint32_t DWORD; typedef void *LPVOID; typedef int32_t LONG;
typedef union { int64_t QuadPart; } LARGE_INTEGER;
#define WINAPI
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define PAGE_READWRITE 4
#define FILE_MAP_ALL_ACCESS 0xF001F
#define INFINITE 0xFFFFFFFF
#define THREAD_PRIORITY_TIME_CRITICAL 15
static inline uint64_t shim_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec; }
static inline uint64_t GetTickCount64(void) { return shim_ns() / 1000000ull; }
static inline int QueryPerformanceFrequency(LARGE_INTEGER *l) { l->QuadPart = 1000000000; return 1; }
static inline int QueryPerformanceCounter(LARGE_INTEGER *l) { l->QuadPart = (int64_t)shim_ns(); return 1; }
static inline DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }
static inline void Sleep(DWORD ms) { usleep(ms * 1000); }
static inline LONG InterlockedCompareExchange(volatile LONG *p, LONG x, LONG c) { return __sync_val_compare_and_swap(p, c, x); }
static inline LONG InterlockedExchange(volatile LONG *p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
struct shim_map { int fd; size_t size; };
static inline HANDLE CreateFileMappingW(HANDLE f, void *sa, DWORD prot, DWORD hi, DWORD lo, const wchar_t *name)
{
	(void)f; (void)sa; (void)prot; (void)hi;
	char n[128] = "/"; size_t j = 1;
	for (const wchar_t *w = name; *w && j < 120; ++w) n[j++] = (*w == L'\\') ? '_' : (char)*w;
	n[j] = 0;
	int fd = shm_open(n, O_RDWR | O_CREAT, 0600);
	if (fd < 0) return NULL;
	if (ftruncate(fd, lo) != 0) { close(fd); return NULL; }
	struct shim_map *m = (struct shim_map *)malloc(sizeof *m); m->fd = fd; m->size = lo; return m;
}
static size_t shim_map_size;
static inline void *MapViewOfFile(HANDLE h, DWORD a, DWORD b, DWORD c, size_t size)
{
	(void)a; (void)b; (void)c; struct shim_map *m = (struct shim_map *)h;
	shim_map_size = size; void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, m->fd, 0); return p == MAP_FAILED ? NULL : p;
}
static inline int UnmapViewOfFile(const void *p) { return munmap((void *)p, shim_map_size) == 0; }
static inline int CloseHandle(HANDLE h)
{
	if (!h) return 0;
	if (((uintptr_t)h & 1) == 1) { pthread_join(*(pthread_t *)((uintptr_t)h & ~(uintptr_t)1), NULL); free((void *)((uintptr_t)h & ~(uintptr_t)1)); return 1; }
	struct shim_map *m = (struct shim_map *)h; close(m->fd); free(m); return 1;
}
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);
struct shim_thr { LPTHREAD_START_ROUTINE fn; LPVOID arg; };
static inline void *shim_tramp(void *p) { struct shim_thr t = *(struct shim_thr *)p; free(p); t.fn(t.arg); return NULL; }
static inline HANDLE CreateThread(void *a, size_t s, LPTHREAD_START_ROUTINE fn, LPVOID arg, DWORD fl, DWORD *id)
{
	(void)a; (void)s; (void)fl; (void)id;
	pthread_t *t = (pthread_t *)aligned_alloc(16, sizeof(pthread_t) < 16 ? 16 : sizeof(pthread_t));
	struct shim_thr *st = (struct shim_thr *)malloc(sizeof *st); st->fn = fn; st->arg = arg;
	pthread_create(t, NULL, shim_tramp, st); return (HANDLE)((uintptr_t)t | 1);
}
static inline int SetThreadPriority(HANDLE h, int p) { (void)h; (void)p; return 1; }
/* joined in CloseHandle */
static inline DWORD WaitForSingleObject(HANDLE h, DWORD ms) { (void)h; (void)ms; return 0; }
