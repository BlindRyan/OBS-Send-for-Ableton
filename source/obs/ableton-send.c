/*
 * Ableton Send - OBS Studio audio source (Windows).
 *
 * Reads the audio that the "OBS Send" VST3 plugin writes from inside
 * Ableton Live and outputs it as an OBS audio source.
 */
#include <obs-module.h>
#include <util/platform.h>
#include <windows.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "../shared/obs_send_shm.h"

OBS_DECLARE_MODULE()

#define SOURCE_ID "ableton_obs_send_source"
#define CHUNK_FRAMES 1024
#define POLL_MS 2
#define RESYNC_NS 100000000LL /* 100 ms */

struct ableton_send {
	obs_source_t *source;
	volatile LONG slot;
	volatile LONG stop;
	HANDLE thread;
	float left[CHUNK_FRAMES];
	float right[CHUNK_FRAMES];
};

static const char *as_get_name(void *unused)
{
	(void)unused;
	return "Ableton Live (OBS Send)";
}

static void push_chunk(struct ableton_send *as, uint32_t frames, uint32_t sr, uint64_t *next_ts)
{
	uint64_t dur = (uint64_t)frames * 1000000000ULL / sr;
	uint64_t now = os_gettime_ns();
	int64_t start = (int64_t)(now - dur);
	int64_t diff = start - (int64_t)*next_ts;
	if (*next_ts == 0 || diff > RESYNC_NS || diff < -RESYNC_NS)
		*next_ts = (uint64_t)start;

	struct obs_source_audio audio;
	memset(&audio, 0, sizeof(audio));
	audio.data[0] = (const uint8_t *)as->left;
	audio.data[1] = (const uint8_t *)as->right;
	audio.frames = frames;
	audio.speakers = SPEAKERS_STEREO;
	audio.format = AUDIO_FORMAT_FLOAT_PLANAR;
	audio.samples_per_sec = sr;
	audio.timestamp = *next_ts;
	obs_source_output_audio(as->source, &audio);

	*next_ts += dur;
}

static DWORD WINAPI reader_thread(LPVOID param)
{
	struct ableton_send *as = param;
	obssend_shm *shm = NULL;
	HANDLE map = NULL;
	int open_slot = 0;
	int64_t rp = 0;
	uint32_t cur_sr = 0;
	uint64_t next_ts = 0;
	bool synced = false;
	bool was_alive = false;

	timeBeginPeriod(1);

	while (!InterlockedCompareExchange(&as->stop, 0, 0)) {
		int want = (int)InterlockedCompareExchange(&as->slot, 0, 0);
		if (want != open_slot) {
			obssend_close(shm, map);
			shm = obssend_open(want, &map);
			open_slot = want;
			synced = false;
			if (!shm)
				blog(LOG_WARNING, "[ableton-send] could not open slot %d", want);
		}
		if (!shm) {
			Sleep(200);
			continue;
		}

		uint64_t beat = OBSSEND_LOAD(&shm->heartbeat_ms);
		uint32_t sr = OBSSEND_LOAD(&shm->sample_rate);
		int64_t wp = OBSSEND_LOAD(&shm->write_pos);
		bool alive = beat != 0 && GetTickCount64() - beat < OBSSEND_STALE_MS && sr >= 8000 &&
			     sr <= 384000;

		if (alive != was_alive) {
			blog(LOG_INFO, "[ableton-send] slot %d: %s", open_slot,
			     alive ? "receiving audio from Ableton" : "no audio from Ableton");
			was_alive = alive;
		}
		if (!alive) {
			synced = false;
			Sleep(20);
			continue;
		}

		if (!synced || sr != cur_sr || wp < rp || wp - rp > (int64_t)OBSSEND_CAPACITY / 2) {
			rp = wp;
			cur_sr = sr;
			next_ts = 0;
			synced = true;
		}

		while (wp > rp) {
			int64_t avail = wp - rp;
			uint32_t n = avail > CHUNK_FRAMES ? CHUNK_FRAMES : (uint32_t)avail;
			for (uint32_t i = 0; i < n; ++i) {
				uint32_t pos = (uint32_t)((uint64_t)(rp + i) & OBSSEND_MASK);
				as->left[i] = shm->data[pos * 2];
				as->right[i] = shm->data[pos * 2 + 1];
			}
			/* If the writer lapped us while copying, drop and resync. */
			if (OBSSEND_LOAD(&shm->write_pos) - rp > (int64_t)OBSSEND_CAPACITY) {
				synced = false;
				break;
			}
			push_chunk(as, n, sr, &next_ts);
			rp += n;
		}

		Sleep(POLL_MS);
	}

	timeEndPeriod(1);
	obssend_close(shm, map);
	return 0;
}

static int clamp_slot(long long v)
{
	return v < 1 ? 1 : (v > OBSSEND_MAX_SLOTS ? OBSSEND_MAX_SLOTS : (int)v);
}

static void as_update(void *data, obs_data_t *settings)
{
	struct ableton_send *as = data;
	InterlockedExchange(&as->slot, clamp_slot(obs_data_get_int(settings, "slot")));
}

static void *as_create(obs_data_t *settings, obs_source_t *source)
{
	struct ableton_send *as = calloc(1, sizeof(*as));
	if (!as)
		return NULL;
	as->source = source;
	as->slot = clamp_slot(obs_data_get_int(settings, "slot"));
	as->thread = CreateThread(NULL, 0, reader_thread, as, 0, NULL);
	if (as->thread)
		SetThreadPriority(as->thread, THREAD_PRIORITY_TIME_CRITICAL);
	return as;
}

static void as_destroy(void *data)
{
	struct ableton_send *as = data;
	InterlockedExchange(&as->stop, 1);
	if (as->thread) {
		WaitForSingleObject(as->thread, INFINITE);
		CloseHandle(as->thread);
	}
	free(as);
}

static void as_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "slot", 1);
}

static obs_properties_t *as_properties(void *unused)
{
	(void)unused;
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_int(props, "slot", "OBS Slot (match the OBS Send plugin in Ableton)", 1,
						   OBSSEND_MAX_SLOTS, 1);
	obs_property_set_long_description(
		p, "Put the OBS Send plugin on your Master track in Ableton Live and set its OBS Slot parameter to this same number. Slot 1 is the default on both sides.");
	return props;
}

static struct obs_source_info ableton_send_info = {
	.id = SOURCE_ID,
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_AUDIO,
	.get_name = as_get_name,
	.create = as_create,
	.destroy = as_destroy,
	.update = as_update,
	.get_defaults = as_defaults,
	.get_properties = as_properties,
	.icon_type = OBS_ICON_TYPE_AUDIO_INPUT,
};

MODULE_EXPORT const char *obs_module_name(void)
{
	return "Ableton Send";
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Receives audio from the OBS Send VST3 plugin running in Ableton Live.";
}

bool obs_module_load(void)
{
	obs_register_source(&ableton_send_info);
	blog(LOG_INFO, "[ableton-send] loaded (version 1.0.0)");
	return true;
}
