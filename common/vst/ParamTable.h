// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "pluginterfaces/vst/vsttypes.h"

#include <cstddef>

namespace lab::vst {

/// How a normalized value (0..1) maps to the plain value in the parameter's unit.
enum class Scale {
    Linear,       // min + v * (max - min)
    Exponential,  // min * (max / min)^v: equal knob travel per octave, for frequencies and times
    Squared,      // v^2: for a gain shown in decibels, so the knob is not crowded near silence
};

/// How the plain value reads on a display.
enum class Display {
    Percent,       // plain 0..1 as "35 %"
    Frequency,     // plain in Hz as "250 Hz" or "1.2 kHz"
    Time,          // plain in seconds as "12 ms" or "1.20 s"
    Milliseconds,  // plain in milliseconds as "320 ms", in that unit at any size
    Decibels,      // plain as a gain: "-6.0 dB", and "-inf dB" for 0
};

/// One row of a plug-in's parameter table. The index of the row in the table is its VST3
/// parameter ID, and the ID is what a saved state and a host's automation refer to: append rows, never
/// reorder or remove them.
struct ParamSpec
{
    const Steinberg::Vst::TChar *title;
    const Steinberg::Vst::TChar *shortTitle;
    const Steinberg::Vst::TChar *units;   // for ParameterInfo::units. Empty if the unit changes with the value
    Scale scale;
    Display display;
    double min;           // plain
    double max;           // plain
    double defaultPlain;
};

double toPlain(const ParamSpec &spec, double normalized);
double toNormalized(const ParamSpec &spec, double plain);

/// Writes the display text of a normalized value, unit included, as ASCII.
void formatValue(const ParamSpec &spec, double normalized, char *text, size_t size);

/// Reads a text such as "1.2 kHz", "350", "12ms" or "-inf dB" back into a normalized value.
/// A number without a unit counts in the unit that formatValue() uses for small values
/// (%, Hz, ms, dB). Returns false if the text does not start with a number.
bool parseValue(const ParamSpec &spec, const char *text, double &normalized);

} // namespace lab::vst
