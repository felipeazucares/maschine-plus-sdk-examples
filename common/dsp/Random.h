// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include <cstdint>

namespace lab::dsp {

/// A xorshift32 generator. It is fast and allocation-free, and a fixed seed makes an offline
/// render repeatable, which the measurements in tools/ rely on. Not for cryptography.
class Random
{
public:
    explicit Random(uint32_t seed = 0x9E3779B9u) : state_(seed ? seed : 1u) {}

    uint32_t next()
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }

    /// Uniform in [0, 1).
    float unipolar() { return static_cast<float>(next() >> 8) * (1.f / 16777216.f); }

    /// Uniform in [-1, 1).
    float bipolar() { return 2.f * unipolar() - 1.f; }

private:
    uint32_t state_;
};

} // namespace lab::dsp
