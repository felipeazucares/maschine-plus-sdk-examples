// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include <cstddef>
#include <vector>

namespace lab::dsp {

/// A delay line with a fractional, modulated read position.
///
/// read() interpolates with a four-point cubic Hermite (Catmull-Rom) polynomial. Linear
/// interpolation low-passes the signal by an amount that depends on the fractional position, so
/// a modulated delay time modulates the treble too. The cubic keeps the response flat to a much
/// higher frequency for four multiplications more.
class DelayLine
{
public:
    /// Allocates. Call it when the sample rate is known, never from process().
    /// read() then accepts delays in [1, maxDelaySamples], and at() in [0, maxDelaySamples].
    void prepare(size_t maxDelaySamples)
    {
        size_t size = 8;
        while (size < maxDelaySamples + 4)   // room for the two extra points the cubic reads
            size *= 2;
        buffer_.assign(size, 0.f);
        mask_ = size - 1;
        writeIndex_ = 0;
    }

    void clear() { buffer_.assign(buffer_.size(), 0.f); }

    void write(float x)
    {
        writeIndex_ = (writeIndex_ + 1) & mask_;
        buffer_[writeIndex_] = x;
    }

    /// The sample that write() got `delaySamples` calls before its last call. 0 is the last one.
    float at(size_t delaySamples) const { return buffer_[(writeIndex_ - delaySamples) & mask_]; }

    /// The signal `delaySamples` before the last write().
    float read(float delaySamples) const
    {
        const size_t whole = static_cast<size_t>(delaySamples);
        return read(whole, delaySamples - static_cast<float>(whole));
    }

    /// The signal `wholeSamples + fraction` before the last write(), with 0 <= fraction < 1.
    /// A float has 24 bits for the whole delay and its fraction together. A delay of seconds,
    /// passed as one float, keeps too few bits of the fraction for a smooth modulation.
    float read(size_t wholeSamples, float fraction) const
    {
        const float t = fraction;
        const size_t i = writeIndex_ - wholeSamples;
        const float newer = buffer_[(i + 1) & mask_];
        const float a = buffer_[i & mask_];
        const float b = buffer_[(i - 1) & mask_];
        const float older = buffer_[(i - 2) & mask_];
        const float c1 = 0.5f * (b - newer);
        const float c2 = newer - 2.5f * a + 2.f * b - 0.5f * older;
        const float c3 = 0.5f * (older - newer) + 1.5f * (a - b);
        return ((c3 * t + c2) * t + c1) * t + a;
    }

private:
    std::vector<float> buffer_;
    size_t mask_ = 0;
    size_t writeIndex_ = 0;
};

} // namespace lab::dsp
