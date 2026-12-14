// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"

namespace lab::dsp {

/// A one-pole smoother for a continuous parameter. A knob arrives as steps, one per block or
/// slower, and a step in a gain or a cutoff is audible as zipper noise.
class Smoother
{
public:
    /// `rate` is how often next() runs per second: the sample rate, or a control rate.
    void setTime(float seconds, float rate) { coef_ = onePoleCoef(seconds, rate); }

    void reset(float value) { value_ = value; }

    float next(float target)
    {
        value_ += coef_ * (target - value_);
        return value_;
    }

    float value() const { return value_; }

private:
    float coef_ = 1.f;
    float value_ = 0.f;
};

} // namespace lab::dsp
