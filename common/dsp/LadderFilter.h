// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"
#include "Saturation.h"

namespace lab::dsp {

/// The coefficients of LadderFilter for one cutoff and resonance. All three are smooth in the
/// cutoff, so a caller may compute them at a control rate and interpolate them linearly.
struct LadderCoefs
{
    float g = 0.f;      // the gain of one stage's integrator path, G = g / (1 + g)
    float k = 0.f;      // the feedback gain
    float solve = 1.f;  // 1 / (1 + k G^4), which resolves the feedback loop

    /// `resonance` is the feedback gain k: 0 is none, and from 4 the filter oscillates without
    /// an input. Requires cutoffHz <= 0.25 * sampleRate (the range of tanPade).
    static LadderCoefs make(float cutoffHz, float sampleRate, float resonance)
    {
        const float warped = tanPade(kPi * cutoffHz / sampleRate);
        LadderCoefs c;
        c.g = warped / (1.f + warped);
        c.k = resonance;
        const float g2 = c.g * c.g;
        c.solve = 1.f / (1.f + resonance * g2 * g2);
        return c;
    }
};

/// A four-pole (24 dB/octave) resonant low-pass ladder with a saturating input stage.
///
/// The structure is the zero-delay-feedback ladder of Zavalishin, "The Art of VA Filter Design",
/// ch. 5: four trapezoidal one-pole stages, and a feedback loop that is solved for the current
/// sample instead of being delayed by one. With a delayed loop the resonance frequency and
/// amount drift as the cutoff rises, and the filter becomes unstable near the top. With the
/// solved loop the tuning holds up to the limit of the cutoff range.
///
/// The saturation sits where the input and the feedback meet, as in a transistor ladder. The
/// loop is solved as if it were linear and the result goes through tanh: the "cheap" nonlinear
/// form of the same book (ch. 6), with no iteration, and exact for small signals. Because the
/// signal that enters the stages is limited to +-1, no setting can make the filter diverge, and
/// a hot input compresses the resonance instead of clipping.
///
/// The passband gain is 1 / (1 + k). The caller makes up for the loss as needed.
///
/// T is float or Float4. With Float4 the four lanes are independent filters. The coefficient
/// type C is then float, if the lanes share their coefficients, or Float4, if each lane has its
/// own. On a small CPU core the time of this filter is the length of its chain of dependent
/// operations, not their number, so four lanes cost about as much as one.
template <typename T>
class LadderFilter
{
public:
    void reset() { s1_ = s2_ = s3_ = s4_ = T{}; }

    /// Multiplies the state of each lane by `keep`: 0 clears a lane, 1 leaves it as it is.
    void maskState(T keep)
    {
        s1_ *= keep;
        s2_ *= keep;
        s3_ *= keep;
        s4_ *= keep;
    }

    T process(T x, const LadderCoefs &c) { return process(x, c.g, c.k, c.solve); }

    /// `g`, `k` and `solve` are the fields of LadderCoefs.
    template <typename C>
    T process(T x, C g, C k, C solve)
    {
        const C g2 = g * g;
        const C rest = 1.f - g;
        // What the four states contribute to the output before the input does. The powers of g
        // come first so that the four products do not wait for each other.
        const T feedback = (s1_ * (g2 * g) + s2_ * g2 + s3_ * g + s4_) * rest;
        T y = tanhPade((x - feedback * k) * solve);
        y = stage(y, s1_, g, rest);
        y = stage(y, s2_, g, rest);
        y = stage(y, s3_, g, rest);
        return stage(y, s4_, g, rest);
    }

private:
    // A trapezoidal one-pole low-pass: y = g x + (1 - g) s, and then s = 2 y - s.
    template <typename C>
    static T stage(T x, T &state, C g, C rest)
    {
        const T y = x * g + state * rest;
        state = (y + y) - state;
        return y;
    }

    T s1_{}, s2_{}, s3_{}, s4_{};
};

} // namespace lab::dsp
