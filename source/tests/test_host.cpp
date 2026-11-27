// End-to-end test: loads "OBS Send.vst3" like a DAW would, loads ableton-send.dll
// against a fake obs.dll, streams a test signal through and checks it arrives intact.
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "base/source/fstreamer.h"
#include <windows.h>
#ifndef _WIN32 /* Linux run of the same test, via tests/shim */
#include <dlfcn.h>
#include <cstdio>
typedef void *HMODULE;
static HMODULE LoadLibraryA(const char *p) { HMODULE h = dlopen(p, RTLD_NOW | RTLD_GLOBAL); if (!h) printf("%s\n", dlerror()); return h; }
static void *GetProcAddress(HMODULE h, const char *n) { return dlsym(h, n); }
static HMODULE GetModuleHandleA(const char *) { return dlopen("libobs.so", RTLD_NOW | RTLD_NOLOAD); }
#endif
#include <cstdio>
#include <cmath>
#include <vector>
#include <string>

using namespace Steinberg;
using namespace Steinberg::Vst;

extern "C" {
typedef bool (*load_fn)(void);
typedef const void *(*info_fn)(size_t *);
typedef LONG (*frames_fn)(void);
typedef const float *(*audio_fn)(void);
typedef uint32_t (*sr_fn)(void);
}
// Leading fields of obs_source_info (stable since OBS 1.x).
struct src_info_head {
	const char *id; int type; uint32_t output_flags;
	const char *(*get_name)(void *);
	void *(*create)(void *settings, void *source);
	void (*destroy)(void *data);
};

static int failures = 0;
#define CHECK(c, msg) do { if (c) printf("PASS  %s\n", msg); else { printf("FAIL  %s\n", msg); ++failures; } } while (0)

static std::string u8(const TChar *s) { std::string r; for (; *s; ++s) r += (char)*s; return r; }

struct Plug {
	IComponent *comp = nullptr; IAudioProcessor *proc = nullptr; IEditController *ctl = nullptr;
};

static Plug makePlug(IPluginFactory *f)
{
	Plug p; PClassInfo ci; f->getClassInfo(0, &ci);
	f->createInstance(ci.cid, IComponent::iid, (void **)&p.comp);
	p.comp->initialize(nullptr);
	p.comp->queryInterface(IAudioProcessor::iid, (void **)&p.proc);
	p.comp->queryInterface(IEditController::iid, (void **)&p.ctl);
	SpeakerArrangement st = SpeakerArr::kStereo;
	p.proc->setBusArrangements(&st, 1, &st, 1);
	ProcessSetup ps{kRealtime, kSample32, 512, 48000.0};
	p.proc->setupProcessing(ps);
	p.comp->setActive(true);
	p.proc->setProcessing(true);
	return p;
}

static void runBlock(Plug &p, float *inL, float *inR, float *outL, float *outR, int n)
{
	float *ins[2] = {inL, inR}, *outs[2] = {outL, outR};
	AudioBusBuffers in{}, out{};
	in.numChannels = 2; in.channelBuffers32 = ins;
	out.numChannels = 2; out.channelBuffers32 = outs;
	ProcessData d{};
	d.processMode = kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = n;
	d.numInputs = 1; d.numOutputs = 1; d.inputs = &in; d.outputs = &out;
	p.proc->process(d);
}

static void setState(Plug &p, double send, double slotNorm, double levelNorm)
{
	auto *ms = new MemoryStream();
	{ IBStreamer s(ms, kLittleEndian); s.writeDouble(send); s.writeDouble(slotNorm); s.writeDouble(levelNorm); }
	int64 pos; ms->seek(0, IBStream::kIBSeekSet, &pos);
	p.comp->setState(ms);
	ms->release();
}

int main(int argc, char **argv)
{
	const char *vst = argc > 1 ? argv[1] : "OBS Send.vst3";
	const char *obsplug = argc > 2 ? argv[2] : "ableton-send.dll";

	// ---- VST3 side
	HMODULE vm = LoadLibraryA(vst);
	CHECK(vm != nullptr, "VST3 DLL loads");
	if (!vm) return 1;
#ifdef _WIN32
	auto initDll = (bool (*)())GetProcAddress(vm, "InitDll");
#else
	auto moduleEntry = (bool (*)(void *))GetProcAddress(vm, "ModuleEntry");
	auto initDll = [&]() { return moduleEntry && moduleEntry(vm); };
#endif
	auto getFactory = (IPluginFactory * (*)())GetProcAddress(vm, "GetPluginFactory");
	CHECK(initDll(), "module init succeeds");
	IPluginFactory *f = getFactory();
	PClassInfo ci; f->getClassInfo(0, &ci);
	printf("      class: \"%s\" category \"%s\"\n", ci.name, ci.category);
	CHECK(std::string(ci.category) == kVstAudioEffectClass, "registered as an audio effect");

	Plug a = makePlug(f);
	CHECK(a.proc && a.ctl, "single-component effect exposes processor + controller");
	int pc = a.ctl->getParameterCount();
	CHECK(pc == 3, "exposes 3 parameters");
	for (int i = 0; i < pc; ++i) {
		ParameterInfo pi; a.ctl->getParameterInfo(i, pi);
		String128 str; a.ctl->getParamStringByValue(pi.id, pi.defaultNormalizedValue, str);
		printf("      parameter %d: \"%s\" default \"%s\" %s\n", i, u8(pi.title).c_str(), u8(str).c_str(), u8(pi.units).c_str());
	}

	// ---- OBS side
	HMODULE om = LoadLibraryA(obsplug);
	CHECK(om != nullptr, "OBS plugin DLL loads (against obs.dll)");
	if (!om) return 1;
	HMODULE fake = GetModuleHandleA("obs.dll");
	((load_fn)GetProcAddress(om, "obs_module_load"))();
	size_t isz; auto *info = (const src_info_head *)((info_fn)GetProcAddress(fake, "test_info"))(&isz);
	CHECK(info && std::string(info->id) == "ableton_obs_send_source", "OBS source registered");
	printf("      source name: \"%s\", struct size %zu\n", info->get_name(nullptr), isz);
	auto frames = (frames_fn)GetProcAddress(fake, "test_frames");
	auto audio = (audio_fn)GetProcAddress(fake, "test_audio");
	auto srate = (sr_fn)GetProcAddress(fake, "test_sr");
	void *src = info->create(nullptr, (void *)0x1);

	// ---- stream a sawtooth counter through at real-time pace
	const int N = 512, BLOCKS = 150;
	std::vector<float> inL(N), inR(N), outL(N), outR(N);
	long k = 0; bool passthrough = true;
	for (int b = 0; b < BLOCKS; ++b) {
		for (int i = 0; i < N; ++i, ++k) { inL[i] = (float)(k % 1000) / 2000.0f; inR[i] = -inL[i]; }
		runBlock(a, inL.data(), inR.data(), outL.data(), outR.data(), N);
		for (int i = 0; i < N; ++i) passthrough &= outL[i] == inL[i] && outR[i] == inR[i];
		Sleep(10);
	}
	Sleep(100);
	long got = frames();
	CHECK(passthrough, "Ableton hears the audio unchanged (pass-through)");
	printf("      sent %d frames, OBS received %ld at %u Hz\n", N * BLOCKS, got, srate());
	CHECK(got > N * BLOCKS * 0.9, "OBS received the stream (>90%, rest is start-up)");
	CHECK(srate() == 48000, "sample rate passed to OBS");
	const float *r = audio(); int jumps = 0;
	for (long i = 1; i < got; ++i) {
		float d = r[i] - r[i - 1];
		if (fabsf(d - 0.0005f) > 1e-5f && fabsf(d + 0.4995f) > 1e-4f) ++jumps;
	}
	CHECK(jumps == 0, "no dropouts or glitches in received audio");

	// ---- a second instance on the same slot must not garble the first
	Plug b2 = makePlug(f);
	long before = frames();
	std::vector<float> loud(N, 0.9f);
	for (int b = 0; b < 40; ++b) {
		for (int i = 0; i < N; ++i, ++k) { inL[i] = (float)(k % 1000) / 2000.0f; inR[i] = -inL[i]; }
		runBlock(a, inL.data(), inR.data(), outL.data(), outR.data(), N);
		runBlock(b2, loud.data(), loud.data(), outL.data(), outR.data(), N);
		Sleep(10);
	}
	Sleep(100);
	int intruders = 0;
	for (long i = before; i < frames(); ++i) if (r[i] > 0.8f) ++intruders;
	CHECK(intruders == 0, "second OBS Send on the same slot is ignored (first one wins)");

	// ---- turning Send off stops the stream; OBS goes quiet
	setState(a, 0.0, 0.0, 24.0 / 36.0);
	b2.comp->setActive(false);
	before = frames();
	for (int b = 0; b < 40; ++b) { runBlock(a, inL.data(), inR.data(), outL.data(), outR.data(), N); Sleep(10); }
	Sleep(100);
	CHECK(frames() == before, "Send to OBS = Off stops audio to OBS");

	// ---- gain: OBS Level -6 dB
	setState(a, 1.0, 0.0, 18.0 / 36.0);
	Sleep(900); // let the reader notice the writer is back
	before = frames();
	std::vector<float> half(N, 0.5f);
	for (int b = 0; b < 30; ++b) { runBlock(a, half.data(), half.data(), outL.data(), outR.data(), N); Sleep(10); }
	Sleep(100);
	float lastv = frames() > before ? r[frames() - 1] : 0.0f;
	printf("      0.5 in at -6 dB -> %.4f in OBS\n", lastv);
	CHECK(fabsf(lastv - 0.5f * powf(10.f, -6.f / 20.f)) < 1e-3f, "OBS Level applies to the OBS copy only");

	info->destroy(src);
	a.comp->setActive(false);
	a.comp->terminate(); b2.comp->terminate();
	printf(failures ? "\n%d FAILED\n" : "\nALL TESTS PASSED\n", failures);
	return failures;
}
