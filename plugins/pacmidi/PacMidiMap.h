// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Pac-Midi's parameters and the MIDI messages that a note turns into. No ALSA and no VST3 SDK
// here, so that the tests can run on any host.

#pragma once

#include <cstdint>

namespace pacmidi {

enum : unsigned { kChannel = 0, kBank, kBankLsb, kOutput, kLast, kParamCount };

// Number of choices per parameter. Bank and Bank LSB start with "Off".
constexpr int kChoices[kParamCount] = {16, 129, 129, 2, 129};

// The choice index of each parameter after a reset: channel 1, bank 1, LSB off, DIN.
constexpr int kDefaults[kParamCount] = {0, 1, 0, 0, 0};

// The choice index for a normalized value, the same rounding down as the SDK's StringList.
inline int step(double normalized, int count)
{
    const int i = static_cast<int>(normalized * count);
    return i < 0 ? 0 : (i >= count ? count - 1 : i);
}

inline double normal(int index, int count) { return static_cast<double>(index) / (count - 1); }

struct Message
{
    enum Kind { Controller, ProgramChange } kind;
    int channel;   // 0..15
    int number;    // controller number; unused for a program change
    int value;     // controller value, or the program
};

// The messages for one note, in the order they must be sent: Bank Select MSB (CC#0) if `bank`
// is not Off, then Bank Select LSB (CC#32) if `lsb` is not Off, then the Program Change.
// `bank` and `lsb` are choice indices, where 0 is Off and n sends n - 1. Returns the count.
inline int messagesFor(int channel, int bank, int lsb, int program, Message (&out)[3])
{
    int n = 0;
    if (bank > 0) out[n++] = {Message::Controller, channel, 0, bank - 1};
    if (lsb > 0) out[n++] = {Message::Controller, channel, 32, lsb - 1};
    out[n++] = {Message::ProgramChange, channel, 0, program};
    return n;
}

} // namespace pacmidi
