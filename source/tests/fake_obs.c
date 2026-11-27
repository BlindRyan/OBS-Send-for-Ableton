/* Minimal stand-in for obs.dll: records registered source + received audio. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define EXP __declspec(dllexport)
static const void *g_info; static size_t g_info_size;
static float g_audio[48000*4]; static volatile LONG g_frames; static uint32_t g_sr; static uint64_t g_last_ts;
static long long g_slot = 1;
EXP void obs_register_source_s(const void *info, size_t size) { g_info = info; g_info_size = size; }
struct audio { const uint8_t *data[8]; uint32_t frames; int speakers; int format; uint32_t sr; uint64_t ts; };
EXP void obs_source_output_audio(void *src, const struct audio *a) {
  (void)src; LONG f = g_frames; const float *l = (const float*)a->data[0];
  for (uint32_t i=0;i<a->frames && f+i < 48000*4;i++) g_audio[f+i]=l[i];
  g_sr = a->sr; g_last_ts = a->ts; InterlockedExchange(&g_frames, f + a->frames);
}
EXP long long obs_data_get_int(void *d, const char *n) { (void)d; (void)n; return g_slot; }
EXP void obs_data_set_default_int(void *d, const char *n, long long v) { (void)d;(void)n;(void)v; }
EXP void *obs_properties_create(void) { static int x; return &x; }
EXP void *obs_properties_add_int(void *p, const char *n, const char *desc, int a, int b, int s) { printf("  property: %s = \"%s\" (%d..%d)\n", n, desc, a, b); (void)p;(void)s; static int y; return &y; }
EXP void obs_property_set_long_description(void *p, const char *d) { (void)p; (void)d; }
EXP uint64_t os_gettime_ns(void) { LARGE_INTEGER f,c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (uint64_t)((double)c.QuadPart*1e9/(double)f.QuadPart); }
EXP void blog(int lvl, const char *fmt, ...) { va_list a; va_start(a, fmt); printf("  [obs log %d] ", lvl); vprintf(fmt, a); printf("\n"); va_end(a); }
/* test accessors */
EXP const void *test_info(size_t *sz) { *sz = g_info_size; return g_info; }
EXP LONG test_frames(void) { return g_frames; }
EXP const float *test_audio(void) { return g_audio; }
EXP uint32_t test_sr(void) { return g_sr; }
EXP void test_reset(void) { InterlockedExchange(&g_frames, 0); }
