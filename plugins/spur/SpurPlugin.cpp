// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Spur as a VST3 plug-in: the buses, the tail length and the factory. The sound is in
// SpurEngine, the parameters and the state are in lab::vst::ParamEffect.

#include "SpurEngine.h"
#include "SpurParams.h"

#include "dsp/Denormals.h"
#include "vst/ParamEffect.h"
#include "vst/State.h"

#include "public.sdk/source/main/pluginfactory.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace spur {

const FUID kClassId(0x6B2B9711, 0x4A2341C1, 0xB220A1F7, 0x21C2BF0F);
constexpr const char *kVendor = "Maschine Plus Lab";
constexpr const char *kName = "Spur";

constexpr uint32_t kStateMagic = lab::vst::stateMagic('S', 'P', 'U', 'R');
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
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        return kResultOk;
    }

    // Stereo to stereo, and mono to stereo: a mono input goes to both sides, and the all-passes
    // and the drift make the repeats stereo.
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement *inputs, int32 numIns, SpeakerArrangement *outputs,
                                          int32 numOuts) override
    {
        if (numIns == 1 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo
            && (inputs[0] == SpeakerArr::kStereo || inputs[0] == SpeakerArr::kMono))
            return ParamEffect::setBusArrangements(inputs, 1, outputs, 1);
        return kResultFalse;
    }

    tresult PLUGIN_API canProcessSampleSize(int32 size) override
    {
        return size == kSample32 ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup &setup) override
    {
        engine_.prepare(setup.sampleRate);
        silence_.assign(static_cast<size_t>(std::max<int32>(setup.maxSamplesPerBlock, 1)), 0.f);
        sampleRate_.store(setup.sampleRate, std::memory_order_relaxed);
        return ParamEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setActive(TBool state) override
    {
        engine_.reset();
        return ParamEffect::setActive(state);
    }

    // The time after which the repeats of the last input are 60 dB down, for the current Time
    // and Feedback: the trips around the loop needed for 60 dB, and one more Time for the first
    // repeat. The half second covers what the all-passes add at the end of a repeat. The value
    // changes with the two parameters, and the host gets the new one when it asks again.
    uint32 PLUGIN_API getTailSamples() override
    {
        const double feedback = plain(kFeedback);
        const double trips = feedback > 0.001 ? std::ceil(std::log(0.001) / std::log(feedback)) : 0.0;
        const double seconds = (trips + 1.0) * 0.001 * plain(kTime) + 0.5;
        return static_cast<uint32>(seconds * sampleRate_.load(std::memory_order_relaxed));
    }

    tresult PLUGIN_API process(ProcessData &data) override
    {
        const lab::dsp::ScopedFlushDenormals flushDenormals;
        applyParameterChanges(data.inputParameterChanges);
        // A host may call with no audio only to deliver parameter changes.
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 2)
            return kResultOk;

        Settings settings;
        settings.timeSeconds = static_cast<float>(0.001 * plain(kTime));
        settings.feedback = static_cast<float>(plain(kFeedback));
        settings.diffusion = static_cast<float>(plain(kDiffusion));
        settings.width = static_cast<float>(plain(kWidth));
        settings.drift = static_cast<float>(plain(kDrift));
        settings.toneHz = static_cast<float>(plain(kTone));
        settings.duck = static_cast<float>(plain(kDuck));
        settings.mix = static_cast<float>(plain(kMix));
        engine_.setSettings(settings);

        float *outLeft = data.outputs[0].channelBuffers32[0];
        float *outRight = data.outputs[0].channelBuffers32[1];
        const bool hasInput = data.numInputs >= 1 && data.inputs[0].numChannels >= 1;
        if (hasInput) {
            const float *inLeft = data.inputs[0].channelBuffers32[0];
            const float *inRight = data.inputs[0].numChannels >= 2 ? data.inputs[0].channelBuffers32[1] : inLeft;
            engine_.process(inLeft, inRight, outLeft, outRight, data.numSamples);
        } else {
            // No input bus: the tail still has to come out. In pieces, in case the host sends a
            // longer block than it announced.
            const int32 piece = static_cast<int32>(silence_.size());
            for (int32 position = 0; position < data.numSamples; position += piece)
                engine_.process(silence_.data(), silence_.data(), outLeft + position, outRight + position,
                                std::min(piece, data.numSamples - position));
        }
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

private:
    Engine engine_;
    std::vector<float> silence_;
    std::atomic<double> sampleRate_{48000.0};   // getTailSamples() may run on another thread
};

} // namespace spur

BEGIN_FACTORY_DEF(spur::kVendor, "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(spur::kClassId), PClassInfo::kManyInstances, kVstAudioEffectClass, spur::kName, 0,
           "Fx|Delay", LAB_PLUGIN_VERSION, kVstVersionString, spur::Plugin::createInstance)
END_FACTORY
