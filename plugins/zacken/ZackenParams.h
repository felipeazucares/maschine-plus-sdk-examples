// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "vst/ParamTable.h"

#include "pluginterfaces/base/fstrdefs.h"

#include <array>

namespace zacken {

/// The VST3 parameter IDs, in the order of the eight knobs of a Maschine+ page. Saved states refer
/// to these numbers: append new parameters, never renumber.
enum Param : Steinberg::Vst::ParamID {
    kSpread,
    kCutoff,
    kResonance,
    kPunch,
    kAttack,
    kDecay,
    kSustain,
    kRelease,
    kNumParams
};

using lab::vst::Display;
using lab::vst::Scale;

// The defaults are a warm poly with a moderate Spread: a patch that is useful on load, before
// any preset exists.
inline const std::array<lab::vst::ParamSpec, kNumParams> kParams = {{
    {STR16("Spread"), STR16("Spread"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.45},
    {STR16("Cutoff"), STR16("Cutoff"), STR16(""), Scale::Exponential, Display::Frequency, 20.0, 20000.0, 1800.0},
    {STR16("Resonance"), STR16("Reso"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.15},
    {STR16("Punch"), STR16("Punch"), STR16("%"), Scale::Linear, Display::Percent, 0.0, 1.0, 0.40},
    {STR16("Attack"), STR16("Attack"), STR16(""), Scale::Exponential, Display::Time, 0.001, 5.0, 0.005},
    {STR16("Decay"), STR16("Decay"), STR16(""), Scale::Exponential, Display::Time, 0.005, 10.0, 1.2},
    {STR16("Sustain"), STR16("Sustain"), STR16("dB"), Scale::Squared, Display::Decibels, 0.0, 1.0, 0.5},
    {STR16("Release"), STR16("Release"), STR16(""), Scale::Exponential, Display::Time, 0.005, 10.0, 0.45},
}};

} // namespace zacken
