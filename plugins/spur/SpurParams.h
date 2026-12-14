// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "vst/ParamTable.h"

#include "pluginterfaces/base/fstrdefs.h"
#include <array>

namespace spur {

/// The VST3 parameter IDs, in the order of the eight knobs of a Maschine+ page. Saved states refer
/// to these numbers: append new parameters, never renumber.
enum Param : Steinberg::Vst::ParamID {
    kTime,
    kFeedback,
    kDiffusion,
    kWidth,
    kDrift,
    kTone,
    kDuck,
    kMix,
    kNumParams
};

using lab::vst::Display;
using lab::vst::Scale;

// Time is in milliseconds at any size, where Zacken's times change to seconds: a delay time is
// compared with a tempo, and 1500 ms reads against a beat more directly than 1.50 s.
// Feedback ends at 96 %, so the loop always decays.
inline const std::array<lab::vst::ParamSpec, kNumParams> kParams = {{
    {STR16("Time"), STR16("Time"), STR16("ms"), Scale::Exponential, Display::Milliseconds, 20.0, 2000.0, 320.0},
    {STR16("Feedback"), STR16("Feedback"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 0.96, 0.42},
    {STR16("Diffusion"), STR16("Diffuse"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.35},
    {STR16("Width"), STR16("Width"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.65},
    {STR16("Drift"), STR16("Drift"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.15},
    {STR16("Tone"), STR16("Tone"), STR16(""), Scale::Exponential, Display::Frequency, 500.0, 18000.0, 5500.0},
    {STR16("Duck"), STR16("Duck"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.20},
    {STR16("Mix"), STR16("Mix"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.28},
}};

} // namespace spur
