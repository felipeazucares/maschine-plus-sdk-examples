// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#include "ParamTable.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace lab::vst {

double toPlain(const ParamSpec &spec, double normalized)
{
    const double v = std::clamp(normalized, 0.0, 1.0);
    switch (spec.scale) {
    case Scale::Exponential: return spec.min * std::pow(spec.max / spec.min, v);
    case Scale::Squared: return spec.min + v * v * (spec.max - spec.min);
    case Scale::Linear: break;
    }
    return spec.min + v * (spec.max - spec.min);
}

double toNormalized(const ParamSpec &spec, double plain)
{
    const double p = std::clamp(plain, spec.min, spec.max);
    switch (spec.scale) {
    case Scale::Exponential: return std::log(p / spec.min) / std::log(spec.max / spec.min);
    case Scale::Squared: return std::sqrt((p - spec.min) / (spec.max - spec.min));
    case Scale::Linear: break;
    }
    return (p - spec.min) / (spec.max - spec.min);
}

void formatValue(const ParamSpec &spec, double normalized, char *text, size_t size)
{
    const double plain = toPlain(spec, normalized);
    switch (spec.display) {
    case Display::Percent: snprintf(text, size, "%.0f %%", plain * 100.0); break;
    case Display::Frequency:
        // Round first, so that 999.6 Hz reads "1.0 kHz" and not "1000 Hz".
        if (std::round(plain) < 1000.0)
            snprintf(text, size, "%.0f Hz", plain);
        else
            snprintf(text, size, "%.1f kHz", plain / 1000.0);
        break;
    case Display::Time: {
        const double ms = plain * 1000.0;
        if (ms < 9.95)
            snprintf(text, size, "%.1f ms", ms);
        else if (std::round(ms) < 1000.0)
            snprintf(text, size, "%.0f ms", ms);
        else
            snprintf(text, size, "%.2f s", plain);
        break;
    }
    case Display::Milliseconds: snprintf(text, size, "%.0f ms", plain); break;
    case Display::Decibels:
        if (plain < 1e-5)
            snprintf(text, size, "-inf dB");
        else
            snprintf(text, size, "%.1f dB", 20.0 * std::log10(plain));
        break;
    }
}

bool parseValue(const ParamSpec &spec, const char *text, double &normalized)
{
    while (*text == ' ')
        ++text;
    double plain = 0.0;
    const char *unit = text;
    if (spec.display == Display::Decibels && strncmp(text, "-inf", 4) == 0) {
        normalized = toNormalized(spec, 0.0);
        return true;
    }
    char *end = nullptr;
    const double number = strtod(text, &end);
    if (end == text || !std::isfinite(number))
        return false;
    unit = end;
    while (*unit == ' ')
        ++unit;

    switch (spec.display) {
    case Display::Percent: plain = number / 100.0; break;
    case Display::Frequency: plain = (*unit == 'k' || *unit == 'K') ? number * 1000.0 : number; break;
    case Display::Time: plain = (*unit == 's' || *unit == 'S') ? number : number / 1000.0; break;
    case Display::Milliseconds: plain = (*unit == 's' || *unit == 'S') ? number * 1000.0 : number; break;
    case Display::Decibels: plain = std::pow(10.0, number / 20.0); break;
    }
    normalized = toNormalized(spec, plain);
    return true;
}

} // namespace lab::vst
