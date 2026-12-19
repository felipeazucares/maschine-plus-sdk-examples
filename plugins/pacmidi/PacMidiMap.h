// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Pac-Midi's parameters and the MIDI messages that a note turns into. No ALSA and no VST3 SDK
// here, so that the tests can run on any host.

#pragma once

#include <cassert>
#include <cstdint>

namespace pacmidi {

// The IDs are saved in projects: new parameters go at the end. kLast and kVersion are output
// only.
enum : unsigned { kChannel = 0, kBank, kBankLsb, kOutput, kLast, kMinGap, kChangeOnly, kVersion,
                  kPerBank, kParamCount };

// Number of choices per parameter. Bank and Bank LSB start with "Off". Version has exactly two
// choices, the plug-in's version and the same text with " DBG" appended: PacMidi.cpp picks the
// second only in a PACMIDI_DEBUG_LOG build (#13 -- the device otherwise has no way to tell).
// Patches per bank is 1..128: the choice index plus 1.
constexpr int kChoices[kParamCount] = {16, 129, 129, 2, 129, 8, 2, 2, 128};

// The choice index of each parameter after a reset: channel 1, bank 1, LSB off, DIN, 100 ms
// between program changes, repeats of the same program not sent, the release version text
// (PacMidi.cpp overrides this one to 1 in a debug build), 128 patches per bank.
constexpr int kDefaults[kParamCount] = {0, 1, 0, 0, 0, 4, 1, 0, 127};

// Min Gap choices in milliseconds. The first one is Off.
constexpr int kMinGapMs[8] = {0, 10, 20, 50, 100, 200, 500, 1000};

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

// Where a note lands: the Bank choice index (0 is Off) and the program.
struct Target
{
    int bank, program;
};

// For a synth with fewer than 128 patches per bank (#12: the Zoom G11 has 4), the notes run on
// through the banks, starting at the Bank knob's bank, or at the first one if it is Off. With
// 128 per bank the note is the program and Bank is used as it is. False if the note lands past
// the last bank (CC#0 = 127): there is nothing to send, and `out` is not changed. `perBank` must be
// at least 1.
inline bool targetFor(int note, int bank, int perBank, Target &out)
{
    assert(perBank >= 1);
    if (perBank >= 128) {
        out = {bank, note};
        return true;
    }
    const int b = (bank > 0 ? bank : 1) + note / perBank;
    if (b >= kChoices[kBank]) return false;
    out = {b, note % perBank};
    return true;
}

// What a note sends, as far as the "same as last time" check goes.
struct Key
{
    int output, channel, bank, lsb, program;
    bool operator==(const Key &) const = default;
};

// Decides when a note's messages go out, so that a fast run of notes does not make a synth
// load patches faster than it can. The caller counts time in samples.
//  - Min gap: a note that comes sooner than `interval` after the last send is held. A newer
//    held note replaces an older one, so the last note of a run is what the synth ends on.
//  - Change only: a program identical to the last one sent (same output, channel, banks) is
//    not sent again.
class Pacer
{
public:
    void advance(long samples) { since_ = since_ + samples > kLong ? kLong : since_ + samples; }

    // A note comes in. True: send it now. False: it is held for takeDue().
    bool onNote(int note, long interval)
    {
        if (since_ >= interval && pending_ < 0) return true;
        pending_ = note;
        return false;
    }

    // The held note, once `interval` has passed since the last send.
    bool takeDue(long interval, int &note)
    {
        if (pending_ < 0 || since_ < interval) return false;
        note = pending_;
        pending_ = -1;
        return true;
    }

    bool isRepeat(const Key &k, bool changeOnly) const { return changeOnly && haveLast_ && k == last_; }
    void sent(const Key &k) { since_ = 0; last_ = k; haveLast_ = true; }
    void failed() { since_ = 0; haveLast_ = false; }   // the next note may try again
    void forget() { haveLast_ = false; pending_ = -1; }

private:
    static constexpr long kLong = 1L << 40;
    long since_ = kLong;
    int pending_ = -1;
    Key last_ {};
    bool haveLast_ = false;
};

} // namespace pacmidi
