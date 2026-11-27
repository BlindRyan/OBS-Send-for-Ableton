/*
 * obs_send_shm.h - shared-memory audio ring used by the "OBS Send" VST3
 * plugin (writer, inside Ableton Live) and the "Ableton Send" OBS source
 * (reader, inside OBS Studio).
 *
 * One named mapping per slot:  Local\AbletonOBSSend_Slot<N>   (N = 1..8)
 * Audio is stored as interleaved stereo float32. write_pos counts frames
 * ever written (monotonic); the reader keeps its own read position.
 *
 * Clean-room design. Not derived from REAPER/ReaRoute code.
 */
#ifndef OBS_SEND_SHM_H
#define OBS_SEND_SHM_H

#include <stdint.h>

#define OBSSEND_MAGIC      0x4F425344u /* "OBSD" */
#define OBSSEND_VERSION    1u
#define OBSSEND_CHANNELS   2u
#define OBSSEND_CAPACITY   65536u /* frames, power of two (~1.36 s at 48 kHz) */
#define OBSSEND_MASK       (OBSSEND_CAPACITY - 1u)
#define OBSSEND_MAX_SLOTS  8
#define OBSSEND_STALE_MS   750 /* writer silent this long = not sending */

typedef struct obssend_shm {
	uint32_t magic;
	uint32_t version;
	uint32_t channels;
	uint32_t capacity;
	uint32_t sample_rate;     /* written by writer, read with acquire */
	uint32_t reserved0;
	uint64_t owner_id;        /* id of the plugin instance that owns the slot, 0 = free */
	uint64_t heartbeat_ms;    /* GetTickCount64() at the writer's last block */
	int64_t  write_pos;       /* total frames written, release-stored after data */
	uint64_t reserved[8];
	float    data[OBSSEND_CAPACITY * OBSSEND_CHANNELS];
} obssend_shm;

#define OBSSEND_SHM_SIZE sizeof(obssend_shm)

/* Atomic helpers (GCC/Clang builtins; both sides are built with MinGW-w64). */
#define OBSSEND_LOAD(p)      __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define OBSSEND_STORE(p, v)  __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define OBSSEND_CAS(p, expected_ptr, desired) \
	__atomic_compare_exchange_n((p), (expected_ptr), (desired), 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)

#if defined(_WIN32) || defined(OBSSEND_WIN_SHIM)
#include <windows.h>
#include <wchar.h>

/* Opens (or creates) the mapping for a slot. Either side may start first. */
static inline obssend_shm *obssend_open(int slot, HANDLE *out_handle)
{
	wchar_t name[64];
	swprintf(name, 64, L"Local\\AbletonOBSSend_Slot%d", slot);
	HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
				      (DWORD)OBSSEND_SHM_SIZE, name);
	if (!h)
		return NULL;
	obssend_shm *shm = (obssend_shm *)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, OBSSEND_SHM_SIZE);
	if (!shm) {
		CloseHandle(h);
		return NULL;
	}
	/* A brand-new mapping is zero-filled; stamp the header once. */
	uint32_t zero = 0;
	if (__atomic_compare_exchange_n(&shm->magic, &zero, OBSSEND_MAGIC, 0, __ATOMIC_ACQ_REL,
					__ATOMIC_ACQUIRE)) {
		shm->version = OBSSEND_VERSION;
		shm->channels = OBSSEND_CHANNELS;
		shm->capacity = OBSSEND_CAPACITY;
	}
	*out_handle = h;
	return shm;
}

static inline void obssend_close(obssend_shm *shm, HANDLE h)
{
	if (shm)
		UnmapViewOfFile(shm);
	if (h)
		CloseHandle(h);
}
#endif

#endif
