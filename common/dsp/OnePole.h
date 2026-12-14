// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"

namespace lab::dsp {

/// A 6 dB/octave filter with a low-pass and a high-pass output, for tone shaping where the exact
/// response near the Nyquist frequency does not matter.
class OnePole
{
public:
    void setCutoff(float hz, float sampleRate) { coef_ = 1.f - std::exp(-2.f * kPi * hz / sampleRate); }

    void reset() { state_ = 0.f; }

    float lowpass(float x)
    {
        state_ += coef_ * (x - state_);
        return state_;
    }

    float highpass(float x) { return x - lowpass(x); }

private:
    float coef_ = 1.f;
    float state_ = 0.f;
};

} // namespace lab::dsp
