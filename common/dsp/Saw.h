// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

namespace lab::dsp {

/// A sawtooth oscillator with a four-point polynomial band-limited step (PolyBLEP).
///
/// A naive sawtooth jumps by 2 once per period. Sampling that jump folds every harmonic above
/// the Nyquist frequency back into the audio band, as tones that are not harmonics of the note.
/// PolyBLEP replaces the jump by the step response of a low-pass kernel, computed in closed form
/// around each jump: no tables, no oversampled kernel, and the cost does not depend on pitch.
///
/// The usual two-point PolyBLEP uses a triangular kernel, whose images fall by 12 dB per octave
/// (sinc^2). This one uses the cubic B-spline (sinc^4): it corrects four samples around each
/// jump and about halves the alias level in dB. See Valimaki, Pekonen and Nam, "Perceptually
/// informed synthesis of bandlimited classical waveforms using integrated polynomial
/// interpolation", JASA 131 (2012). The kernel also attenuates the top of the spectrum: -2.5 dB
/// at 0.21 of the sample rate. Run the oscillator at an oversampled rate if that matters.
///
/// The correction reaches two samples back in time, so the output is two samples late.
class Saw
{
public:
    /// `phase` in [0, 1). The first two outputs are 0.
    void reset(float phase)
    {
        phase_ = phase;
        late1_ = late2_ = carry_ = 0.f;
    }

    /// The next sample, in about [-1, 1]. `increment` is frequency / sample rate and must be in
    /// (0, 0.25]: the four corrected samples of one jump must not overlap those of the next.
    float next(float increment)
    {
        phase_ += increment;
        float current = carry_;
        carry_ = 0.f;
        if (phase_ >= 1.f) {
            phase_ -= 1.f;
            // d: how long ago the jump was, in samples, 0 <= d < 1. The four terms are the
            // B-spline step response minus the ideal step, at d - 2, d - 1, d and d + 1, times
            // the jump height of -2.
            const float d = phase_ / increment;
            const float d2 = d * d;
            const float e = 1.f - d;
            const float e2 = e * e;
            late2_ -= d2 * d2 * (1.f / 12.f);
            late1_ -= 1.f - (4.f / 3.f) * e + (2.f / 3.f) * e2 * e - 0.25f * e2 * e2;
            current += 1.f - (4.f / 3.f) * d + (2.f / 3.f) * d2 * d - 0.25f * d2 * d2;
            carry_ = e2 * e2 * (1.f / 12.f);
        }
        const float out = late2_;
        late2_ = late1_;
        late1_ = 2.f * phase_ - 1.f + current;
        return out;
    }

private:
    float phase_ = 0.f;
    float late1_ = 0.f;   // the previous sample, still open to correction
    float late2_ = 0.f;   // the sample before it
    float carry_ = 0.f;   // the correction for the next sample
};

} // namespace lab::dsp
