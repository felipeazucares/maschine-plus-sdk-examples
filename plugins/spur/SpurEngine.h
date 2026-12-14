// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "dsp/Allpass.h"
#include "dsp/DelayLine.h"
#include "dsp/EnvelopeFollower.h"
#include "dsp/OnePole.h"
#include "dsp/SlowRandom.h"
#include "dsp/Smoother.h"

namespace spur {

/// The eight parameters in the units the engine works in.
struct Settings
{
    float timeSeconds = 0.32f;
    float feedback = 0.42f;    // the gain of the loop, 0 to 0.96
    float diffusion = 0.35f;   // 0 to 1
    float width = 0.65f;       // 0 to 1
    float drift = 0.15f;       // 0 to 1
    float toneHz = 5500.f;
    float duck = 0.2f;         // 0 to 1
    float mix = 0.28f;         // 0 to 1
};

/// The delay without the plug-in around it: stereo audio and settings in, stereo audio out.
///
///     in ──┬──────────────────────────────────────────────────────────── dry ──┐
///          │                                                                   mix ── out
///          ├─ (+) ─ delay line ─┬─ tap at Time ─ width ─ duck ─────────── wet ──┘
///          │   ▲                └─ tap at Time - lead ─ 3 all-passes ─┐
///          │   └── soft clip ─ x Feedback ─ low-pass ─ high-pass ◄────┘
///          └─ envelope follower ─► duck
///
/// One such path per channel. The wet output is what the delay line holds, so the first repeat
/// is a copy of the input. All-passes and filters work only on what goes around the loop, and
/// each further repeat has passed them once more.
///
/// Diffusion. Each all-pass spreads a repeat over time without a change in level at any
/// frequency. The Diffusion setting raises the coefficient of the all-passes from 0. At 0 an
/// all-pass is a plain delay, and the loop takes its signal from the delay line earlier by the
/// sum of these delays (the "lead"), so one trip around the loop is always the Time setting and
/// a repeat spreads to both sides of its beat.
///
/// The left and right all-passes have different lengths. A centered repeat therefore gets a
/// different pattern of echoes on each side, and each trip around the loop adds side signal.
///
/// The lead needs a Time longer than the all-passes together. Below 50 ms the all-pass lengths
/// shrink in proportion to Time.
///
/// Time changes. The delay line is read at a whole number of samples, and a new Time fades to a
/// second set of taps over 30 ms. A tap that moved instead would shift the pitch of the
/// tail. While the knob keeps moving, each fade starts where the last one ended. The fade is
/// linear in amplitude: an equal-power fade of two taps that hold nearly the same signal would
/// raise the loop gain above 1.
///
/// Every method except prepare() is safe on the audio thread: none allocates, locks or blocks.
class Engine
{
public:
    static constexpr float kMinTimeSeconds = 0.02f;
    static constexpr float kMaxTimeSeconds = 2.f;

    /// Allocates. Call it when the sample rate is known, before any other method.
    void prepare(double sampleRate);

    /// Empties the delay and takes the settings without a transition.
    void reset();

    /// The settings take effect smoothly. Call it once per block.
    void setSettings(const Settings &settings) { settings_ = settings; }

    /// `frames` samples from the inputs to the outputs. An output may be the same buffer as the
    /// input of that channel. For a mono input, pass the same buffer twice.
    void process(const float *inLeft, const float *inRight, float *outLeft, float *outRight, int frames);

private:
    // The read positions in the delay line and the all-passes for one Time setting, in samples.
    struct TapSet
    {
        int delay = 1;
        int allpass[2][3] = {{1, 1, 1}, {1, 1, 1}};
        int lead[2] = {3, 3};   // the sum of the all-pass lengths of the channel
    };

    // A value moving in a straight line from one control period to the next. At the start of a
    // period it is exactly the target of the period before, so a setting of 0 gives a gain of
    // exactly 0 and not a small remainder.
    struct Ramp
    {
        void aim(float target, float perFrame, bool snap)
        {
            value_ = snap ? target : end_;
            end_ = target;
            step_ = (end_ - value_) * perFrame;
        }
        float next()
        {
            const float value = value_;
            value_ += step_;
            return value;
        }

    private:
        float value_ = 0.f, end_ = 0.f, step_ = 0.f;
    };

    TapSet tapSetFor(float seconds) const;
    void updateControl();
    float smooth(lab::dsp::Smoother &smoother, float target) const;

    float rate_ = 48000.f;
    int controlFrames_ = 32;
    int framesToControl_ = 0;
    bool snap_ = true;           // the next control period takes the settings without a transition
    Settings settings_;

    lab::dsp::DelayLine line_[2];
    lab::dsp::Allpass allpass_[2][3];
    lab::dsp::OnePole highpass_[2], lowpass_[2];

    TapSet taps_, nextTaps_;
    bool fading_ = false;
    float fadePhase_ = 0.f;
    float fadeStep_ = 0.f;

    lab::dsp::SlowRandom driftSource_[2];
    int driftRange_ = 96;        // the largest drift, in samples
    Ramp driftOffset_[2];

    lab::dsp::EnvelopeFollower follower_;

    lab::dsp::Smoother feedbackSmoother_, diffusionSmoother_, widthSmoother_, driftSmoother_, toneSmoother_,
        duckSmoother_, mixSmoother_;
    Ramp feedback_, allpassGain_, width_, dryGain_, wetGain_;
};

} // namespace spur
