// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Simd.h"

namespace lab::dsp {

/// tanh(x) as the Pade approximant x (27 + x^2) / (27 + 9 x^2), with the input limited to
/// +-3. At +-3 the approximant is exactly +-1 with slope 0, so the limit adds no corner. The
/// error is below 0.024 everywhere. The shape matters here, not the exact value: the curve is
/// odd, monotonic and smooth, and costs one division.
inline float tanhPade(float x)
{
    x = x < -3.f ? -3.f : (x > 3.f ? 3.f : x);
    const float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}

inline Float4 tanhPade(Float4 x)
{
    const Float4 limit = {3.f, 3.f, 3.f, 3.f};
    x = x < -limit ? -limit : (x > limit ? limit : x);
    const Float4 x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}

/// An output limiter that leaves the signal unchanged below `threshold` and approaches `ceiling`
/// above it. The two pieces meet with the same slope, so the knee adds only low-order harmonics.
/// Requires 0 < threshold < ceiling.
inline float softClip(float x, float threshold, float ceiling)
{
    const float magnitude = x < 0.f ? -x : x;
    if (magnitude <= threshold)
        return x;
    const float range = ceiling - threshold;
    const float y = threshold + range * tanhPade((magnitude - threshold) / range);
    return x < 0.f ? -y : y;
}

} // namespace lab::dsp
