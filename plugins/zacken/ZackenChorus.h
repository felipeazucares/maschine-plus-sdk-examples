// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "dsp/DelayLine.h"
#include "dsp/OnePole.h"
#include "dsp/Smoother.h"

namespace zacken {

/// A stereo chorus that adds two modulated copies of a mono send signal to the unchanged dry
/// signal.
///
/// The delay times follow one triangle LFO in opposite directions: while one copy is slightly
/// sharp, the other is slightly flat. A triangle gives a constant pitch offset that only changes
/// sign, so the detune never passes through a moment of none, as it does with a sine.
///
/// Each output gets one copy, and the other copy inverted at a lower level:
///
///     left  = dry + wet * (a - kCross * b)
///     right = dry + wet * (b - kCross * a)
///
/// The copies therefore mostly cancel in the mono sum, left + right = 2 dry +
/// wet (1 - kCross) (a + b), and the comb filter that a chorus puts on a mono sum stays shallow:
/// at the full wet level the ripple is within +-1.3 dB.
///
/// The send signal is high-passed, so the chorus adds no width to the fundamentals of low notes.
/// The low-pass imitates the dark output of a bucket-brigade delay and keeps the copies behind
/// the dry signal.
class Chorus
{
public:
    /// Allocates the delay line.
    void prepare(float sampleRate)
    {
        sampleRate_ = sampleRate;
        line_.prepare(static_cast<size_t>((kCenterSeconds + kDepthSeconds) * sampleRate) + 2);
        highpass_.setCutoff(200.f, sampleRate);
        lowpass_.setCutoff(7000.f, sampleRate);
        lfoSmoothing_.setCutoff(6.f, sampleRate);
        wet_.setTime(0.03f, sampleRate);
        reset();
    }

    void reset()
    {
        line_.clear();
        highpass_.reset();
        lowpass_.reset();
        lfoSmoothing_.reset();
        lfoPhase_ = 0.25f;
        wet_.reset(wetTarget_);
    }

    /// `wet`: the level of the copies, 0 to 1. Takes effect smoothly.
    void setWet(float wet) { wetTarget_ = wet * kMaxWet; }

    /// Adds the copies of `send` to `left` and `right`.
    void process(float *left, float *right, const float *send, int samples)
    {
        const float lfoStep = kRateHz / sampleRate_;
        const float center = kCenterSeconds * sampleRate_;
        const float depth = kDepthSeconds * sampleRate_;
        for (int i = 0; i < samples; ++i) {
            line_.write(lowpass_.lowpass(highpass_.highpass(send[i])));

            lfoPhase_ += lfoStep;
            if (lfoPhase_ >= 1.f)
                lfoPhase_ -= 1.f;
            const float triangle = 4.f * (lfoPhase_ < 0.5f ? lfoPhase_ : 1.f - lfoPhase_) - 1.f;
            // Rounds the corners of the triangle: a corner is a jump in pitch, which clicks.
            const float lfo = lfoSmoothing_.lowpass(triangle);

            const float a = line_.read(center + depth * lfo);
            const float b = line_.read(center - depth * lfo);
            const float wet = wet_.next(wetTarget_);
            left[i] += wet * (a - kCross * b);
            right[i] += wet * (b - kCross * a);
        }
    }

    /// The longest delay, for a caller that waits for the chorus to run empty.
    static constexpr float kMaxDelaySeconds = 0.0065f;

private:
    // 3 to 6 ms: long enough to detune, too short to be heard as an echo. With the rate below,
    // the copies are about 4 cents sharp and flat.
    static constexpr float kCenterSeconds = 0.0045f;
    static constexpr float kDepthSeconds = 0.0015f;
    static constexpr float kRateHz = 0.4f;
    static constexpr float kMaxWet = 0.35f;
    static constexpr float kCross = 0.6f;

    float sampleRate_ = 48000.f;
    lab::dsp::DelayLine line_;
    lab::dsp::OnePole highpass_, lowpass_, lfoSmoothing_;
    lab::dsp::Smoother wet_;
    float wetTarget_ = 0.f;
    float lfoPhase_ = 0.25f;
};

} // namespace zacken
