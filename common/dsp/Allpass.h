// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "DelayLine.h"

namespace lab::dsp {

/// A Schroeder all-pass filter: a delay of `delaySamples` inside a feedback and a feedforward
/// path with the gains g and -g. Its transfer function is
///
///     H(z) = (z^-M - g) / (1 - g z^-M)
///
/// It passes every frequency at the same level and changes only the phase. An impulse comes out
/// as -g at once, then 1 - g^2 after M samples, then a train of echoes M samples apart that each
/// have g times the level of the one before. The energy of the input is spread over time and
/// none is added or lost, so a chain of these in a feedback loop does not change how long the
/// loop rings. With g = 0 the filter is a plain delay of M samples.
class Allpass
{
public:
    /// Allocates. process() then accepts delays in [1, maxDelaySamples].
    void prepare(size_t maxDelaySamples) { line_.prepare(maxDelaySamples); }

    void clear() { line_.clear(); }

    /// Requires -1 < g < 1.
    float process(float x, float g, size_t delaySamples) { return finish(x, g, line_.at(delaySamples - 1)); }

    /// For a change of the delay without a click: reads at both delays and takes the share `mixB`
    /// (0 to 1) from `delayB`. At a share between 0 and 1 the filter is not all-pass: it passes
    /// some frequencies at a lower level, and none at a higher one.
    float process(float x, float g, size_t delayA, size_t delayB, float mixB)
    {
        float delayed = line_.at(delayA - 1);
        if (delayB != delayA)
            delayed += mixB * (line_.at(delayB - 1) - delayed);
        return finish(x, g, delayed);
    }

private:
    float finish(float x, float g, float delayed)
    {
        const float v = x + g * delayed;
        line_.write(v);
        return delayed - g * v;
    }

    DelayLine line_;
};

} // namespace lab::dsp
