// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include <cmath>

namespace lab::dsp {

inline constexpr float kPi = 3.14159265358979323846f;

inline float noteToHz(float note)
{
    return 440.f * std::exp2((note - 69.f) / 12.f);
}

/// tan(x) for 0 <= x <= 0.8, as a Pade approximant. The relative error is below 3e-4 in that
/// range, which detunes a filter cutoff by less than half a cent. Filters call this at control
/// rate for each voice, where std::tan costs several times more.
inline float tanPade(float x)
{
    const float x2 = x * x;
    return x * (15.f - x2) / (15.f - 6.f * x2);
}

/// The coefficient c of the one-pole y += c * (target - y) that covers the fraction
/// 1 - exp(-timeConstants) of a step in `seconds`, when it runs `rate` times per second.
inline float onePoleCoef(float seconds, float rate, float timeConstants = 1.f)
{
    return 1.f - std::exp(-timeConstants / (seconds * rate));
}

inline float smoothstep(float x)
{
    x = x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
    return x * x * (3.f - 2.f * x);
}

} // namespace lab::dsp
