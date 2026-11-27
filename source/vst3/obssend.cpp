/*
 * OBS Send - VST3 audio effect for Ableton Live (Windows).
 *
 * Put it on the Master track (or any track). Audio passes through unchanged
 * and a copy is written into a shared-memory ring that the "Ableton Send"
 * OBS source reads.
 *
 * No custom editor on purpose: Live shows its own parameter panel, which
 * Live 12's screen-reader support (NVDA / JAWS / Narrator) can read.
 */
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/vst/vstparameters.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "pluginterfaces/base/ibstream.h"
#include "base/source/fstreamer.h"

#include <atomic>
#include <cmath>
#include <cstring>

#include "../shared/obs_send_shm.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

enum ParamIds : ParamID { kParamSend = 0, kParamSlot = 1, kParamLevel = 2 };

constexpr double kLevelMinDb = -24.0;
constexpr double kLevelMaxDb = 12.0;

// {4A7C1E52-6B0D-4F3A-9C8E-2D51B7A0E913}
static const FUID kOBSSendUID(0x4A7C1E52, 0x6B0D4F3A, 0x9C8E2D51, 0xB7A0E913);

double slotFromNorm(double n) { return 1.0 + std::floor(n * 7.0 + 0.5); }
double dbFromNorm(double n) { return kLevelMinDb + n * (kLevelMaxDb - kLevelMinDb); }

uint64_t makeInstanceId(const void *self)
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	uint64_t id = (uint64_t)t.QuadPart ^ ((uint64_t)(uintptr_t)self << 16) ^
		      ((uint64_t)GetCurrentProcessId() << 40);
	return id ? id : 1;
}

} // namespace

class OBSSend : public SingleComponentEffect
{
public:
	OBSSend() : instanceId(makeInstanceId(this)) {}

	static FUnknown *createInstance(void *) { return (IAudioProcessor *)new OBSSend; }

	tresult PLUGIN_API initialize(FUnknown *context) SMTG_OVERRIDE
	{
		tresult r = SingleComponentEffect::initialize(context);
		if (r != kResultOk)
			return r;

		addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
		addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);

		// Names are written to read well with a screen reader.
		auto *send = new StringListParameter(STR16("Send to OBS"), kParamSend, nullptr,
						     ParameterInfo::kCanAutomate | ParameterInfo::kIsList);
		send->appendString(STR16("Off"));
		send->appendString(STR16("On"));
		send->setNormalized(1.0);
		send->getInfo().defaultNormalizedValue = 1.0;
		parameters.addParameter(send);
		parameters.addParameter(new RangeParameter(STR16("OBS Slot"), kParamSlot, nullptr, 1, 8, 1, 7,
							   ParameterInfo::kCanAutomate));
		auto *level = new RangeParameter(STR16("OBS Level"), kParamLevel, STR16("dB"), kLevelMinDb,
						 kLevelMaxDb, 0.0, 0, ParameterInfo::kCanAutomate);
		level->setPrecision(1);
		parameters.addParameter(level);

		openAllSlots();
		return kResultOk;
	}

	tresult PLUGIN_API terminate() SMTG_OVERRIDE
	{
		releaseOwnership();
		for (int i = 0; i < OBSSEND_MAX_SLOTS; ++i) {
			obssend_close(slots[i], handles[i]);
			slots[i] = nullptr;
			handles[i] = nullptr;
		}
		return SingleComponentEffect::terminate();
	}

	tresult PLUGIN_API canProcessSampleSize(int32 size) SMTG_OVERRIDE
	{
		return size == kSample32 ? kResultTrue : kResultFalse;
	}

	tresult PLUGIN_API setBusArrangements(SpeakerArrangement *inputs, int32 numIns,
					      SpeakerArrangement *outputs, int32 numOuts) SMTG_OVERRIDE
	{
		// Accept stereo, or mono in -> mono out (copied to both OBS channels).
		if (numIns == 1 && numOuts == 1 && inputs[0] == outputs[0] &&
		    (inputs[0] == SpeakerArr::kStereo || inputs[0] == SpeakerArr::kMono))
			return SingleComponentEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
		return kResultFalse;
	}

	tresult PLUGIN_API setupProcessing(ProcessSetup &setup) SMTG_OVERRIDE
	{
		sampleRate = (uint32_t)(setup.sampleRate + 0.5);
		return SingleComponentEffect::setupProcessing(setup);
	}

	tresult PLUGIN_API setActive(TBool state) SMTG_OVERRIDE
	{
		if (!state)
			releaseOwnership();
		return SingleComponentEffect::setActive(state);
	}

	tresult PLUGIN_API process(ProcessData &data) SMTG_OVERRIDE
	{
		readParameterChanges(data);

		if (data.numSamples <= 0 || data.numInputs < 1 || data.numOutputs < 1)
			return kResultOk;

		AudioBusBuffers &in = data.inputs[0];
		AudioBusBuffers &out = data.outputs[0];
		const int32 n = data.numSamples;
		const int32 inCh = in.numChannels;
		const int32 outCh = out.numChannels;

		// Pass-through: the plugin never changes what Ableton hears.
		for (int32 c = 0; c < outCh; ++c) {
			float *dst = out.channelBuffers32[c];
			const float *src = in.channelBuffers32[c < inCh ? c : inCh - 1];
			if (inCh > 0 && dst != src)
				std::memcpy(dst, src, sizeof(float) * (size_t)n);
		}
		out.silenceFlags = in.silenceFlags;

		if (inCh > 0)
			sendToOBS(in.channelBuffers32, inCh, n);
		return kResultOk;
	}

	tresult PLUGIN_API setState(IBStream *state) SMTG_OVERRIDE
	{
		IBStreamer s(state, kLittleEndian);
		double send = 1.0, slot = 0.0, level = dbToNorm(0.0);
		if (!s.readDouble(send) || !s.readDouble(slot) || !s.readDouble(level))
			return kResultFalse;
		applyParam(kParamSend, send);
		applyParam(kParamSlot, slot);
		applyParam(kParamLevel, level);
		setParamNormalized(kParamSend, send);
		setParamNormalized(kParamSlot, slot);
		setParamNormalized(kParamLevel, level);
		return kResultOk;
	}

	tresult PLUGIN_API getState(IBStream *state) SMTG_OVERRIDE
	{
		IBStreamer s(state, kLittleEndian);
		s.writeDouble(sendNorm.load());
		s.writeDouble(slotNorm.load());
		s.writeDouble(levelNorm.load());
		return kResultOk;
	}

private:
	static double dbToNorm(double db) { return (db - kLevelMinDb) / (kLevelMaxDb - kLevelMinDb); }

	void openAllSlots()
	{
		for (int i = 0; i < OBSSEND_MAX_SLOTS; ++i)
			slots[i] = obssend_open(i + 1, &handles[i]);
	}

	void applyParam(ParamID id, double v)
	{
		switch (id) {
		case kParamSend: sendNorm.store(v); break;
		case kParamSlot: slotNorm.store(v); break;
		case kParamLevel: levelNorm.store(v); break;
		default: break;
		}
	}

	void readParameterChanges(ProcessData &data)
	{
		IParameterChanges *changes = data.inputParameterChanges;
		if (!changes)
			return;
		const int32 count = changes->getParameterCount();
		for (int32 i = 0; i < count; ++i) {
			IParamValueQueue *q = changes->getParameterData(i);
			if (!q || q->getPointCount() <= 0)
				continue;
			int32 offset = 0;
			ParamValue value = 0;
			if (q->getPoint(q->getPointCount() - 1, offset, value) == kResultTrue)
				applyParam(q->getParameterId(), value);
		}
	}

	void releaseOwnership()
	{
		if (ownedSlot >= 0 && slots[ownedSlot]) {
			uint64_t expected = instanceId;
			OBSSEND_CAS(&slots[ownedSlot]->owner_id, &expected, (uint64_t)0);
		}
		ownedSlot = -1;
	}

	// Two "OBS Send" instances on the same slot would garble each other,
	// so the first one wins. A dead owner is taken over after a short time.
	bool claim(int idx, uint64_t now)
	{
		obssend_shm *shm = slots[idx];
		uint64_t owner = OBSSEND_LOAD(&shm->owner_id);
		if (owner == instanceId)
			return true;
		uint64_t beat = OBSSEND_LOAD(&shm->heartbeat_ms);
		if (owner != 0 && now - beat < (uint64_t)OBSSEND_STALE_MS)
			return false;
		return OBSSEND_CAS(&shm->owner_id, &owner, instanceId);
	}

	void sendToOBS(float **ch, int32 numCh, int32 n)
	{
		const bool enabled = sendNorm.load() >= 0.5;
		const int idx = (int)slotFromNorm(slotNorm.load()) - 1;

		if (!enabled || idx < 0 || idx >= OBSSEND_MAX_SLOTS || !slots[idx]) {
			releaseOwnership();
			return;
		}
		if (idx != ownedSlot)
			releaseOwnership();

		const uint64_t now = GetTickCount64();
		if (!claim(idx, now))
			return;
		ownedSlot = idx;

		obssend_shm *shm = slots[idx];
		const float gain = (float)std::pow(10.0, dbFromNorm(levelNorm.load()) / 20.0);
		const float *l = ch[0];
		const float *r = ch[numCh > 1 ? 1 : 0];

		if (OBSSEND_LOAD(&shm->sample_rate) != sampleRate)
			OBSSEND_STORE(&shm->sample_rate, sampleRate);

		int64_t wp = OBSSEND_LOAD(&shm->write_pos);
		for (int32 i = 0; i < n; ++i) {
			const uint32_t pos = (uint32_t)((uint64_t)(wp + i) & OBSSEND_MASK);
			shm->data[pos * 2] = l[i] * gain;
			shm->data[pos * 2 + 1] = r[i] * gain;
		}
		OBSSEND_STORE(&shm->write_pos, wp + n);
		OBSSEND_STORE(&shm->heartbeat_ms, now);
	}

	const uint64_t instanceId;
	obssend_shm *slots[OBSSEND_MAX_SLOTS] = {};
	HANDLE handles[OBSSEND_MAX_SLOTS] = {};
	int ownedSlot = -1;
	uint32_t sampleRate = 48000;
	std::atomic<double> sendNorm{1.0};
	std::atomic<double> slotNorm{0.0};
	std::atomic<double> levelNorm{(0.0 - kLevelMinDb) / (kLevelMaxDb - kLevelMinDb)};
};

BEGIN_FACTORY_DEF("OBS Send", "https://obsproject.com", "")

DEF_CLASS2(INLINE_UID_FROM_FUID(kOBSSendUID), PClassInfo::kManyInstances, kVstAudioEffectClass,
	   "OBS Send", 0, "Fx|Tools", "1.0.0", kVstVersionString, OBSSend::createInstance)

END_FACTORY
