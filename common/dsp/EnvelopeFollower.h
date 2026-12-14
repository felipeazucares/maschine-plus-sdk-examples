// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"

namespace lab::dsp {

/// A peak envelope follower: a one-pole that rises with one time constant and falls with
/// another. For level detection in a compressor, a ducker or a meter.
///
/// next() takes a magnitude, not a signal. For a detector linked across channels, pass
/// the largest magnitude of the channels: all channels then get the same gain, and the stereo
/// image does not shift when one side is louder.
class EnvelopeFollower
{
public:
    /// The times are the time constants of the one-pole: a step is 63 % covered after one.
    void setTimes(float attackSeconds, float releaseSeconds, float sampleRate)
    {
        attack_ = onePoleCoef(attackSeconds, sampleRate);
        release_ = onePoleCoef(releaseSeconds, sampleRate);
    }

    void reset() { level_ = 0.f; }

    /// Requires magnitude >= 0. Returns the envelope, which is also >= 0.
    float next(float magnitude)
    {
        level_ += (magnitude > level_ ? attack_ : release_) * (magnitude - level_);
        return level_;
    }

    float level() const { return level_; }

private:
    float attack_ = 1.f;
    float release_ = 1.f;
    float level_ = 0.f;
};

} // namespace lab::dsp
