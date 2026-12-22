// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Pac-Midi's parameters and the MIDI messages that a note turns into. No ALSA and no VST3 SDK
// here, so that the tests can run on any host.

#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace pacmidi {

// The IDs are saved in projects: new parameters go at the end. kLast is output only, and
// kVersion only shows the build.
enum : unsigned { kChannel = 0, kBank, kBankLsb, kOutput, kLast, kMinGap, kChangeOnly, kVersion,
                  kPerBank, kNumbering, kUnused, kFirstPatch, kParamCount };

// Number of choices per parameter. Bank and Bank LSB start with "Off". Version has two choices
// that read the same, the build's version (#13). Patches per bank is 1..128: the choice index
// plus 1. Last PC is "-" and then 0..16384 (see lastShown()). Numbering is Program or Global.
// kUnused was Name Edit: no knob now, but its place in saved state stays. First Patch is 0 or 1: the number of the synth's first patch.
constexpr int kChoices[kParamCount] = {16, 129, 129, 2, 16386, 8, 2, 2, 128, 2, 2, 2};

// The choice index of each parameter after a reset: channel 1, bank 1, LSB off, DIN, 100 ms
// between program changes, repeats of the same program not sent, the first Version choice,
// 128 patches per bank, Program numbering, the unused choice 0,
// patches counted from 0.
constexpr int kDefaults[kParamCount] = {0, 1, 0, 0, 0, 4, 1, 0, 127, 0, 0, 0};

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

// The number that Last PC shows for what was sent (#11): the program itself or, with `global`,
// the patches counted from 0 through the banks, `perBank` to each. Bank Off counts as the first
// bank. Bank LSB is not counted.
inline int patchNumber(const Target &t, int perBank, bool global)
{
    if (!global) return t.program;
    return (t.bank > 0 ? t.bank - 1 : 0) * perBank + t.program;
}

// Last PC's choice index: 0 ("-") while `perBank` is 0, before any note has been sent. The number
// after that is patchNumber() counted from `first`, 0 or 1.
inline int lastShown(const Target &t, int perBank, bool global, int first)
{
    return perBank ? patchNumber(t, perBank, global) + first + 1 : 0;
}

// The number of the patch that a note selects, as the synth shows it, for the pad in Keyboard
// mode. Empty if the note sends nothing (see targetFor()).
inline std::string padLabel(int note, int bank, int perBank, bool global, int first)
{
    Target t;
    if (!targetFor(note, bank, perBank, t)) return "";
    return std::to_string(patchNumber(t, perBank, global) + first);
}

// The file that the Keyboard-mode overlay reads: a line for each note, 0..127, with its label.
// False if it could not all be written.
inline bool writePadLabels(FILE *f, int bank, int perBank, bool global, int first)
{
    for (int note = 0; note < 128; ++note)
        fprintf(f, "%s\n", padLabel(note, bank, perBank, global, first).c_str());
    return fflush(f) == 0 && !ferror(f);
}

// The longest device name that is kept. Not yet checked against the width of the display.
constexpr size_t kMaxDeviceName = 16;

// One line of the device names file (#1), "channel = name" with the channel 1..16. Sets
// `channel` (0..15) and `name` (printable ASCII only, cut to kMaxDeviceName). False for any
// other line, and then neither is changed.
inline bool parseDeviceLine(std::string_view line, int &channel, std::string &name)
{
    if (line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);  // a UTF-8 byte order mark
    const auto equals = line.find('=');
    if (equals == std::string_view::npos) return false;
    int number = 0;
    bool digits = false, ended = false;
    for (char c : line.substr(0, equals)) {
        if (c == ' ' || c == '\t') {
            ended = digits;
        } else if (c >= '0' && c <= '9' && !ended) {
            digits = true;
            number = number * 10 + (c - '0');
            if (number > 16) return false;
        } else {
            return false;
        }
    }
    if (number < 1) return false;
    std::string text;
    for (char c : line.substr(equals + 1)) {
        if (c == '\t') c = ' ';
        if (c >= ' ' && c <= '~' && !(text.empty() && c == ' ')) text += c;
    }
    if (text.size() > kMaxDeviceName) text.resize(kMaxDeviceName);
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text.empty()) return false;
    channel = number - 1;
    name = text;
    return true;
}

// What is saved for a channel's device. All but the name are the knobs' choice indices, or -1
// if not saved.
struct Device
{
    std::string name;
    int lsb = -1;
    int perBank = -1;
    int numbering = -1;
    int firstPatch = -1;
};

// The knobs that are saved with a channel's device, and where in Device each one goes.
constexpr int kDeviceSettings = 4;
constexpr unsigned kDeviceParams[kDeviceSettings] = {kBankLsb, kPerBank, kNumbering, kFirstPatch};
constexpr int Device::*kDeviceFields[kDeviceSettings] = {&Device::lsb, &Device::perBank,
                                                         &Device::numbering, &Device::firstPatch};

// A setting line of the file: "channel.lsb=off|0..127", "channel.perbank=1..128",
// "channel.numbering=program|global" or "channel.first=0|1". False for any other line, and then
// `devices` is not changed.
inline bool parseSettingLine(std::string_view line, Device (&devices)[16])
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
        line.remove_suffix(1);
    // A number of up to three digits, or -1.
    const auto number = [](std::string_view s) {
        if (s.empty() || s.size() > 3) return -1;
        int n = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return -1;
            n = n * 10 + (c - '0');
        }
        return n;
    };
    const auto dot = line.find('.'), equals = line.find('=');
    if (dot == std::string_view::npos || equals == std::string_view::npos || equals < dot) return false;
    const int channel = number(line.substr(0, dot));
    if (channel < 1 || channel > 16) return false;
    const std::string_view key = line.substr(dot + 1, equals - dot - 1), text = line.substr(equals + 1);
    const int v = number(text);
    if (key == "lsb" && (text == "off" || (v >= 0 && v <= 127))) {
        devices[channel - 1].lsb = text == "off" ? 0 : v + 1;
    } else if (key == "perbank" && v >= 1 && v <= 128) {
        devices[channel - 1].perBank = v - 1;
    } else if (key == "numbering" && (text == "program" || text == "global")) {
        devices[channel - 1].numbering = text == "global";
    } else if (key == "first" && (v == 0 || v == 1)) {
        devices[channel - 1].firstPatch = v;
    } else {
        return false;
    }
    return true;
}

// Reads the device names file into `devices`, one per channel. A later line wins, and of a
// line too long for the buffer only the start is used. Returns how many lines were understood:
// 0 for a file that is empty or not ours (see loadDevicesFile()).
inline int readDevices(FILE *f, Device (&devices)[16])
{
    char line[128];
    bool start = true;  // `line` begins a line of the file
    int understood = 0;
    while (fgets(line, sizeof line, f)) {
        int channel;
        std::string name;
        if (start) {
            if (parseSettingLine(line, devices)) {
                ++understood;
            } else if (parseDeviceLine(line, channel, name)) {
                devices[channel].name = name;
                ++understood;
            }
        }
        start = strchr(line, '\n') != nullptr;
    }
    return understood;
}

// The device knobs' choice indices for a channel: what is saved for it, which beats what the
// project has. For a setting that is not saved, the default if `orDefault`, else `current`
// (the knob as it is).
inline void knobsFor(const Device &d, bool orDefault, const int (&current)[kDeviceSettings],
                     int (&out)[kDeviceSettings])
{
    for (int k = 0; k < kDeviceSettings; ++k) {
        const int saved = d.*kDeviceFields[k];
        out[k] = saved >= 0 ? saved : orDefault ? kDefaults[kDeviceParams[k]] : current[k];
    }
}

// Turning one knob: that setting only. True if it changed.
inline bool recordSetting(Device &d, int k, int v)
{
    if (d.*kDeviceFields[k] == v) return false;
    d.*kDeviceFields[k] = v;
    return true;
}

inline bool recordName(Device &d, const std::string &name)
{
    if (d.name == name) return false;
    d.name = name;
    return true;
}

// A host may send a project's knob values back after the state was loaded: for a while after
// that, knob turns are not taken for the user's (the file beats the project).
inline bool settled(long long nowMs, long long untilMs) { return nowMs >= untilMs; }

// Writing the devices file waits until the knob has rested, so that turning one through a long
// list is not a write per step. Each turn starts the wait again.
class Debounce
{
public:
    void touch(long long nowMs) { last_ = nowMs; pending_ = true; }
    bool due(long long nowMs, long long quietMs) const { return pending_ && nowMs - last_ >= quietMs; }
    void clear() { pending_ = false; }

private:
    long long last_ = 0;
    bool pending_ = false;
};

// What was edited of a channel: a bit per setting (its index in kDeviceParams) and one for the name.
constexpr unsigned kNameField = 1u << kDeviceSettings;

// The fields of `mine` that were edited (`fields`, per channel) go into `all`; everything else
// stays as it is there.
inline void mergePending(Device (&all)[16], const Device (&mine)[16], const unsigned (&fields)[16])
{
    for (int c = 0; c < 16; ++c) {
        if (fields[c] & kNameField) all[c].name = mine[c].name;
        for (int k = 0; k < kDeviceSettings; ++k)
            if (fields[c] & (1u << k)) all[c].*kDeviceFields[k] = mine[c].*kDeviceFields[k];
    }
}

// What is still to write after a write of the channels `written`, which were taken when each
// channel's edit count was `then`: a channel that was edited again since (`now` differs) is.
inline unsigned stillPending(unsigned dirty, unsigned written, const unsigned long long (&then)[16],
                             const unsigned long long (&now)[16])
{
    for (int c = 0; c < 16; ++c)
        if ((written & (1u << c)) && then[c] == now[c]) dirty &= ~(1u << c);
    return dirty;
}

// The names are spelled on the device, one knob to a letter. The knobs are not saved in projects
// (the names have their own file), so their IDs stay clear of the ones above.
constexpr unsigned kLetterFirst = 100;
constexpr int kNameLetters = 8;
// Blank knobs after the second page's Last PC, Numbering and First Patch, so that the
// letters start a page. They are
// not saved, and their IDs are apart from the others.
constexpr int kSecondPageKnobs = 3;
constexpr int kNameSpacers = 8 - kSecondPageKnobs;
constexpr unsigned kSpacerFirst = 200;
constexpr char kAlphabet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
constexpr int kAlphabetSize = sizeof kAlphabet - 1;

// The knob positions that show `name`: capitals, blank for what is not in kAlphabet, and only
// the first kNameLetters characters.
inline void lettersOf(std::string_view name, int (&letters)[kNameLetters])
{
    for (int i = 0; i < kNameLetters; ++i) {
        char c = i < static_cast<int>(name.size()) ? name[i] : ' ';
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        const char *at = c ? strchr(kAlphabet, c) : nullptr;
        letters[i] = at ? static_cast<int>(at - kAlphabet) : 0;
    }
}

// The name that the knob positions spell, without leading and trailing blanks.
inline std::string spellName(const int (&letters)[kNameLetters])
{
    std::string name;
    for (int i : letters)
        if (i > 0 || !name.empty()) name += kAlphabet[i];
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}

// Writes the device names file. False if it could not all be written.
inline bool writeDevices(FILE *f, const Device (&devices)[16])
{
    for (int i = 0; i < 16; ++i) {
        const Device &d = devices[i];
        if (!d.name.empty()) fprintf(f, "%d=%s\n", i + 1, d.name.c_str());
        if (d.lsb == 0) fprintf(f, "%d.lsb=off\n", i + 1);
        if (d.lsb > 0) fprintf(f, "%d.lsb=%d\n", i + 1, d.lsb - 1);
        if (d.perBank >= 0) fprintf(f, "%d.perbank=%d\n", i + 1, d.perBank + 1);
        if (d.numbering >= 0) fprintf(f, "%d.numbering=%s\n", i + 1, d.numbering ? "global" : "program");
        if (d.firstPatch >= 0) fprintf(f, "%d.first=%d\n", i + 1, d.firstPatch);
    }
    return fflush(f) == 0 && !ferror(f);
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
