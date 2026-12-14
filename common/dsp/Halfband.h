// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include <array>
#include <cstddef>

namespace lab::dsp {

/// Halves the sample rate: a 63-tap linear-phase half-band low-pass that computes only the
/// samples it keeps.
///
/// For a stage that runs at twice the output rate, so that the harmonics a nonlinearity or an
/// oscillator creates above the output's Nyquist frequency are removed instead of folded back.
/// The passband is flat (0.001 dB) to 0.42 of the output rate, 20 kHz at 48 kHz. The stopband
/// starts at 0.58 of it and is 85 dB down, so what still folds back lands above the passband.
/// A half-band filter has zeros at every second tap, which leaves 16 multiplications per output
/// sample. tools/design_halfband.py generates the coefficients.
///
/// The delay is 31 input samples, 15.5 output samples.
class HalfbandDecimator
{
public:
    void reset()
    {
        history_.fill(0.f);
        position_ = 0;
    }

    /// Takes two consecutive input samples, the earlier one first, and returns one output sample.
    float process(float first, float second)
    {
        push(first);
        push(second);
        // Each sample is stored twice, kLength apart, so the kLength samples that end at the
        // second copy of the newest one are contiguous.
        const float *newest = &history_[position_ + kLength];
        const float *center = newest - kCenter;
        float sum = 0.5f * center[0];
        for (size_t i = 0; i < kSide.size(); ++i) {
            const ptrdiff_t offset = static_cast<ptrdiff_t>(2 * i + 1);
            sum += kSide[i] * (center[offset] + center[-offset]);
        }
        return sum;
    }

private:
    static constexpr size_t kLength = 64;   // the 63 taps, rounded up to a power of two
    static constexpr ptrdiff_t kCenter = 31;

    // The taps at the odd offsets from the center. The center tap is 0.5.
    static constexpr std::array<float, 16> kSide = {
        3.171896241e-01f,  -1.027838777e-01f, 5.826452942e-02f,  -3.818952646e-02f,
        2.644843688e-02f,  -1.867251175e-02f, 1.318755549e-02f,  -9.205137899e-03f,
        6.291764109e-03f,  -4.175776562e-03f, 2.667318659e-03f,  -1.622188864e-03f,
        9.257143436e-04f,  -4.845900269e-04f, 2.234714485e-04f,  -8.976368613e-05f,
    };

    void push(float x)
    {
        position_ = (position_ + 1) & (kLength - 1);
        history_[position_] = x;
        history_[position_ + kLength] = x;
    }

    std::array<float, 2 * kLength> history_{};
    size_t position_ = 0;
};

} // namespace lab::dsp
