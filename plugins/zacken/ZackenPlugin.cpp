// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Zacken as a VST3 plug-in: the buses, the note events and the factory. The sound is in
// ZackenEngine, the parameters and the state are in lab::vst::ParamEffect.
//
// The oscillators and the half-band filter delay the output by about 17 samples at 48 kHz.
// Zacken reports no latency for it.

#include "ZackenEngine.h"
#include "ZackenParams.h"

#include "dsp/Denormals.h"
#include "vst/ParamEffect.h"
#include "vst/State.h"

#include "pluginterfaces/vst/ivstevents.h"
#include "public.sdk/source/main/pluginfactory.h"

#include <algorithm>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace zacken {

// A plug-in derived from this one needs its own class ID, vendor and name: a host tells
// plug-ins apart by the ID, and two plug-ins with the same ID cannot both be installed.
const FUID kClassId(0xFD3217E5, 0x98B540F4, 0xAEB5CC6D, 0xCBDF1B00);
constexpr const char *kVendor = "Maschine Plus Lab";
constexpr const char *kName = "Zacken";

constexpr uint32_t kStateMagic = lab::vst::stateMagic('Z', 'A', 'C', 'K');
constexpr uint32_t kStateVersion = 1;

class Plugin : public lab::vst::ParamEffect
{
public:
    Plugin() : ParamEffect(kParams, kStateMagic, kStateVersion) {}

    static FUnknown *createInstance(void *) { return static_cast<IAudioProcessor *>(new Plugin); }

    tresult PLUGIN_API initialize(FUnknown *context) override
    {
        const tresult result = ParamEffect::initialize(context);
        if (result != kResultOk)
            return result;
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        addEventInput(STR16("Event In"), 1);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement *, int32 numIns, SpeakerArrangement *outputs,
                                          int32 numOuts) override
    {
        if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo)
            return ParamEffect::setBusArrangements(nullptr, 0, outputs, 1);
        return kResultFalse;
    }

    tresult PLUGIN_API canProcessSampleSize(int32 size) override
    {
        return size == kSample32 ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup &setup) override
    {
        engine_.prepare(setup.sampleRate);
        return ParamEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setActive(TBool state) override
    {
        engine_.reset();
        return ParamEffect::setActive(state);
    }

    tresult PLUGIN_API process(ProcessData &data) override
    {
        const lab::dsp::ScopedFlushDenormals flushDenormals;

        applyParameterChanges(data.inputParameterChanges);
        // A host may call with no audio only to deliver parameter changes.
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 2)
            return kResultOk;

        Settings settings;
        settings.spread = static_cast<float>(plain(kSpread));
        settings.cutoffHz = static_cast<float>(plain(kCutoff));
        settings.resonance = static_cast<float>(plain(kResonance));
        settings.punch = static_cast<float>(plain(kPunch));
        settings.attackSeconds = static_cast<float>(plain(kAttack));
        settings.decaySeconds = static_cast<float>(plain(kDecay));
        settings.sustainGain = static_cast<float>(plain(kSustain));
        settings.releaseSeconds = static_cast<float>(plain(kRelease));
        engine_.setSettings(settings);

        float *left = data.outputs[0].channelBuffers32[0];
        float *right = data.outputs[0].channelBuffers32[1];

        // Render up to each event, then apply it, so a note starts at its sample and not at the
        // start of the block. The host delivers the events in the order of their offsets.
        IEventList *events = data.inputEvents;
        const int32 numEvents = events ? events->getEventCount() : 0;
        int32 position = 0;
        bool silent = true;
        for (int32 i = 0; i <= numEvents; ++i) {
            Event event{};
            int32 until = data.numSamples;
            if (i < numEvents) {
                if (events->getEvent(i, event) != kResultOk)
                    continue;
                until = std::clamp(event.sampleOffset, position, data.numSamples);
            }
            if (until > position)
                silent = engine_.render(left + position, right + position, until - position) && silent;
            position = until;
            if (i < numEvents)
                handleEvent(event);
        }
        data.outputs[0].silenceFlags = silent ? 0x3 : 0;
        return kResultOk;
    }

private:
    void handleEvent(const Event &event)
    {
        switch (event.type) {
        case Event::kNoteOnEvent:
            // A note-on with velocity 0 is a note-off, as in MIDI.
            if (event.noteOn.velocity > 0.f)
                engine_.noteOn(event.noteOn.pitch, event.noteOn.noteId, event.noteOn.velocity);
            else
                engine_.noteOff(event.noteOn.pitch, event.noteOn.noteId);
            break;
        case Event::kNoteOffEvent: engine_.noteOff(event.noteOff.pitch, event.noteOff.noteId); break;
        case Event::kPolyPressureEvent:
            engine_.pressure(event.polyPressure.pitch, event.polyPressure.noteId, event.polyPressure.pressure);
            break;
        default: break;
        }
    }

    Engine engine_;
};

} // namespace zacken

BEGIN_FACTORY_DEF(zacken::kVendor, "", "")

DEF_CLASS2(INLINE_UID_FROM_FUID(zacken::kClassId), PClassInfo::kManyInstances, kVstAudioEffectClass, zacken::kName, 0,
           "Instrument|Synth", LAB_PLUGIN_VERSION, kVstVersionString, zacken::Plugin::createInstance)

END_FACTORY
