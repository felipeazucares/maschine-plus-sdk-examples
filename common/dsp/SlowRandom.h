// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"
#include "Random.h"

namespace lab::dsp {

/// A slow, smooth random modulation signal for pitch drift and delay-time wander. It picks a
/// random target at random intervals and follows it through two one-poles in series. Two poles
/// keep the slope continuous: applied to pitch, a single pole gives an audible bend at each new
/// target. Call next() at a control rate, not per sample.
class SlowRandom
{
public:
    /// `hz` sets how fast the signal moves: targets change about twice per 1/hz seconds.
    void prepare(float hz, float controlRate, uint32_t seed)
    {
        random_ = Random(seed);
        coef_ = onePoleCoef(1.f / (2.f * kPi * 2.f * hz), controlRate);
        meanInterval_ = controlRate / (2.f * hz);
        countdown_ = 0;
        // Start somewhere in the range, so two instances do not begin at the same point.
        stage1_ = stage2_ = random_.bipolar() * 0.5f;
    }

    /// In [-1, 1]. The typical magnitude is about 0.35.
    float next()
    {
        if (--countdown_ <= 0) {
            target_ = random_.bipolar();
            countdown_ = static_cast<int>(meanInterval_ * (0.5f + random_.unipolar()));
        }
        stage1_ += coef_ * (target_ - stage1_);
        stage2_ += coef_ * (stage1_ - stage2_);
        return stage2_;
    }

private:
    Random random_;
    float coef_ = 1.f;
    float meanInterval_ = 1.f;
    int countdown_ = 0;
    float target_ = 0.f;
    float stage1_ = 0.f;
    float stage2_ = 0.f;
};

} // namespace lab::dsp
