// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Tests of Pac-Midi's mapping. Same style as common_tests: a failed CHECK prints its line, and
// the exit status is the number of failures.

#include "DebugLog.h"
#include "DeviceStore.h"
#include "PacMidiMap.h"

#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <thread>

namespace {

int failures = 0;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (false)

using namespace pacmidi;

void testStep()
{
    // Every choice index survives the trip through its normalized value.
    for (unsigned id = 0; id < kParamCount; ++id)
        for (int i = 0; i < kChoices[id]; ++i)
            CHECK(step(normal(i, kChoices[id]), kChoices[id]) == i);
    // Out-of-range values from a host are limited.
    CHECK(step(-0.5, 16) == 0);
    CHECK(step(1.0, 16) == 15);
    CHECK(step(7.0, 16) == 15);
}

void testMessages()
{
    Message m[3];
    // Bank 1 (CC#0 = 0) on channel 1, LSB off: Bank Select, then the program.
    int n = messagesFor(0, 1, 0, 42, m);
    CHECK(n == 2);
    CHECK(m[0].kind == Message::Controller && m[0].number == 0 && m[0].value == 0 && m[0].channel == 0);
    CHECK(m[1].kind == Message::ProgramChange && m[1].value == 42 && m[1].channel == 0);

    // MiniFreak bank 4 is CC#0 = 3: choice index 4.
    n = messagesFor(9, 4, 0, 127, m);
    CHECK(n == 2 && m[0].value == 3 && m[0].channel == 9 && m[1].value == 127);

    // Both bank bytes: MSB first, then LSB, then the program.
    n = messagesFor(2, 6, 11, 5, m);
    CHECK(n == 3);
    CHECK(m[0].number == 0 && m[0].value == 5);
    CHECK(m[1].number == 32 && m[1].value == 10);
    CHECK(m[2].kind == Message::ProgramChange && m[2].value == 5);

    // Bank Off and LSB Off: the program alone.
    n = messagesFor(0, 0, 0, 0, m);
    CHECK(n == 1 && m[0].kind == Message::ProgramChange && m[0].value == 0);

    // LSB without a bank: only the LSB and the program.
    n = messagesFor(0, 0, 3, 1, m);
    CHECK(n == 2 && m[0].number == 32 && m[0].value == 2);
}

void testDefaults()
{
    // Min Gap starts at 100 ms and Change Only starts on.
    CHECK(kMinGapMs[kDefaults[kMinGap]] == 100);
    CHECK(kMinGapMs[0] == 0);
    CHECK(kDefaults[kChangeOnly] == 1);
    CHECK(kChoices[kMinGap] == 8 && kChoices[kChangeOnly] == 2);
    // The saved IDs did not move when the parameters were added.
    CHECK(kChannel == 0 && kBank == 1 && kBankLsb == 2 && kOutput == 3 && kLast == 4);
    // Version was added at the end (#13): two choices that read the same.
    CHECK(kVersion == 7);
    CHECK(kChoices[kVersion] == 2);
    CHECK(kDefaults[kVersion] == 0);
    // The place that Name Edit took in saved state stays, so that First Patch does not move.
    CHECK(kNumbering == 9 && kUnused == 10);
    CHECK(kChoices[kUnused] == 2 && kDefaults[kUnused] == 0);
    // Its spacers fill the rest of its page, so that the eight letters share the next one.
    CHECK(kSecondPageKnobs + kNameSpacers == 8 && kNameLetters == 8);
    // Each saved knob goes to its own field.
    CHECK(kDeviceParams[0] == kBankLsb && kDeviceFields[0] == &Device::lsb);
    CHECK(kDeviceParams[1] == kPerBank && kDeviceFields[1] == &Device::perBank);
    CHECK(kDeviceParams[2] == kNumbering && kDeviceFields[2] == &Device::numbering);
    CHECK(kDeviceParams[3] == kFirstPatch && kDeviceFields[3] == &Device::firstPatch);
    // First Patch was added after it: patches counted from 0 or from 1.
    CHECK(kFirstPatch == 11 && kChoices[kFirstPatch] == 2 && kDefaults[kFirstPatch] == 0);
    // Every parameter has a real choice count and a default inside it: a short aggregate
    // initializer zero-fills a forgotten entry, which testStep's loops would pass vacuously
    // rather than catch, so this is pinned down directly instead.
    for (unsigned id = 0; id < kParamCount; ++id)
        CHECK(kChoices[id] >= 2 && kDefaults[id] >= 0 && kDefaults[id] < kChoices[id]);
}

void testPatchesPerBank()
{
    // #12. Added after Version, so no saved ID moved. The default is 128 patches per bank.
    CHECK(kPerBank == 8);
    CHECK(kChoices[kPerBank] == 128 && kDefaults[kPerBank] + 1 == 128);

    // 128 per bank changes nothing: the note is the program, and Off stays Off.
    for (int bank : {0, 1, 128})
        for (int note : {0, 9, 127}) {
            Target t {-1, -1};
            CHECK(targetFor(note, bank, 128, t) && t.bank == bank && t.program == note);
        }

    // The G11's 4 per bank. Bank is a choice index: 1 sends CC#0 = 0.
    Target t {-1, -1};
    CHECK(targetFor(3, 1, 4, t) && t.bank == 1 && t.program == 3);
    CHECK(targetFor(4, 1, 4, t) && t.bank == 2 && t.program == 0);
    CHECK(targetFor(9, 1, 4, t) && t.bank == 3 && t.program == 1);
    // The Bank knob moves the window.
    CHECK(targetFor(9, 10, 4, t) && t.bank == 12 && t.program == 1);
    CHECK(targetFor(127, 1, 4, t) && t.bank == 32 && t.program == 3);
    // Bank Off counts from bank 1.
    CHECK(targetFor(9, 0, 4, t) && t.bank == 3 && t.program == 1);
    CHECK(targetFor(0, 0, 4, t) && t.bank == 1 && t.program == 0);
    // So Off and bank 1 send the same, and Change Only treats them as one program.
    Target off {}, first {};
    CHECK(targetFor(9, 0, 4, off) && targetFor(9, 1, 4, first));
    CHECK((Key {0, 0, off.bank, 0, off.program} == Key {0, 0, first.bank, 0, first.program}));
    // Just under 128 per bank already splits.
    CHECK(targetFor(127, 1, 127, t) && t.bank == 2 && t.program == 0);
    // 1 per bank: every note is its own bank.
    CHECK(targetFor(127, 1, 1, t) && t.bank == 128 && t.program == 0);

    // CC#0 stops at 127 (choice 128): a note past it has no target, and `t` is left alone.
    CHECK(targetFor(3, 128, 4, t) && t.bank == 128 && t.program == 3);
    t = {-1, -1};
    CHECK(!targetFor(4, 128, 4, t) && t.bank == -1 && t.program == -1);
    CHECK(!targetFor(127, 2, 1, t));
}

void testPatchNumber()
{
    // #11. Program numbering shows what was sent; Global counts on through the banks, from 0.
    CHECK(kNumbering == 9 && kParamCount == 12);
    CHECK(kChoices[kNumbering] == 2 && kDefaults[kNumbering] == 0);
    CHECK(patchNumber({1, 5}, 128, false) == 5);
    CHECK(patchNumber({2, 0}, 128, false) == 0);
    CHECK(patchNumber({1, 5}, 128, true) == 5);
    CHECK(patchNumber({2, 0}, 128, true) == 128);
    CHECK(patchNumber({3, 1}, 4, true) == 9);
    CHECK(patchNumber({0, 7}, 128, true) == 7);   // Bank Off counts as the first bank
    // The readout is "-" and then every number there can be.
    CHECK(patchNumber({128, 127}, 128, true) == 16383);
    CHECK(kChoices[kLast] == 1 + 16385);  // "-", then 0..16384, the last one counted from 1
}

void testDeviceLines()
{
    // #1. "channel = name", channels counted from 1 in the file and from 0 here.
    int channel = -1;
    std::string name;
    CHECK(parseDeviceLine("1=MiniFreak", channel, name) && channel == 0 && name == "MiniFreak");
    CHECK(parseDeviceLine("  16 =  Zoom G11 \r\n", channel, name) && channel == 15 && name == "Zoom G11");
    CHECK(parseDeviceLine("\xEF\xBB\xBF" "2=VE-500", channel, name) && channel == 1 && name == "VE-500");
    // A long name is cut to what the display holds; other than printable ASCII is dropped.
    CHECK(parseDeviceLine("3=ABCDEFGHIJKLMNOPQRSTUVWXYZ", channel, name) && name == "ABCDEFGHIJKLMNOP");
    CHECK(parseDeviceLine("3=Caf\xC3\xA9\tSynth", channel, name) && name == "Caf Synth");
    CHECK(parseDeviceLine("\t4\t=\tA=B", channel, name) && channel == 3 && name == "A=B");
    channel = -1;
    name = "kept";
    for (const char *bad : {"", "# 1=x", "MiniFreak", "0=x", "17=x", "1x=y", "=x", "1=", "1=   ",
                            "99999999999=x", "-1=x"})
        CHECK(!parseDeviceLine(bad, channel, name));
    CHECK(channel == -1 && name == "kept");
}

void testDeviceFile()
{
    // An over-long line counts as one line: its tail is not read as another. A later line for a
    // channel wins, and the last line needs no newline.
    FILE *f = tmpfile();
    CHECK(f);
    if (!f) return;
    fputs("1=Old\n", f);
    fputs("# ", f);
    for (int i = 0; i < 125; ++i) fputc('.', f);
    fputs("3=Ghost\n", f);
    fputs("2=ABCDEFGHIJKLMNOPQRSTUVWXYZ", f);
    for (int i = 0; i < 200; ++i) fputc('.', f);
    fputs("\n1=New\n16=Last", f);
    rewind(f);
    Device d[16];
    readDevices(f, d);
    fclose(f);
    CHECK(d[0].name == "New" && d[1].name == "ABCDEFGHIJKLMNOP" && d[2].name.empty() && d[15].name == "Last");
}

void testLastShown()
{
    // The choice index of Last PC: 0 is "-", shown until a note has been sent.
    CHECK(lastShown({0, 0}, 0, false, 1) == 0);
    CHECK(lastShown({0, 0}, 0, true, 0) == 0);
    CHECK(lastShown({2, 0}, 128, false, 0) == 1);
    CHECK(lastShown({2, 0}, 128, true, 0) == 129);
    CHECK(lastShown({2, 0}, 128, true, 1) == 130);  // counted from 1: patch 129
    CHECK(lastShown({128, 127}, 128, true, 1) == kChoices[kLast] - 1);
}

void testSpelling()
{
    // The name knobs: blank, A-Z, 0-9 and "-".
    CHECK(kAlphabetSize == 38 && kNameLetters == 8);
    int letters[kNameLetters];
    lettersOf("G11", letters);
    CHECK(spellName(letters) == "G11" && letters[3] == 0 && letters[7] == 0);
    // Lower case shows as capitals, what has no knob position as blank, and a ninth letter is left.
    lettersOf("MiniFreak", letters);
    CHECK(spellName(letters) == "MINIFREA");
    lettersOf("a.b-9", letters);
    CHECK(spellName(letters) == "A B-9");
    lettersOf("", letters);
    CHECK(spellName(letters).empty());
    // Leading and trailing blanks are not part of a name.
    const int spaced[kNameLetters] = {0, 1, 0, 2, 0, 0, 0, 0};
    CHECK(spellName(spaced) == "A B");
}

void testSavedDevices()
{
    // What is written reads back. A channel with nothing saved takes no line; lsb and perBank
    // are choice indices, written as the knobs read.
    Device d[16];
    d[0] = {"G11", 1, 3};        // LSB 0, 4 per bank
    d[1] = {"", 0, -1};          // LSB Off, no name
    d[15] = {"A B=C", -1, 127, 1, 1};
    d[2] = {"", -1, -1, 0, 0};
    FILE *f = tmpfile();
    CHECK(f);
    if (!f) return;
    CHECK(writeDevices(f, d));
    rewind(f);
    char text[128] = {};
    CHECK(fread(text, 1, sizeof text - 1, f) > 0);
    CHECK(std::string(text) == "1=G11\n1.lsb=0\n1.perbank=4\n2.lsb=off\n3.numbering=program\n3.first=0\n"
                               "16=A B=C\n16.perbank=128\n16.numbering=global\n16.first=1\n");
    rewind(f);
    Device back[16];
    readDevices(f, back);
    fclose(f);
    for (int i = 0; i < 16; ++i)
        CHECK(back[i].name == d[i].name && back[i].lsb == d[i].lsb && back[i].perBank == d[i].perBank &&
              back[i].numbering == d[i].numbering && back[i].firstPatch == d[i].firstPatch);
}

void testSettingLines()
{
    Device d[16];
    CHECK(parseSettingLine("3.lsb=127\r\n", d) && d[2].lsb == 128);
    CHECK(parseSettingLine("3.perbank=1", d) && d[2].perBank == 0);
    for (const char *bad : {"3.lsb=128", "3.lsb=-1", "3.lsb=", "3.lsb=4x", "3.perbank=0", "3.perbank=129",
                            "3.perbank=off", "17.lsb=1", "0.lsb=1", "3.bank=1", "3=x", "lsb=1"})
        CHECK(!parseSettingLine(bad, d));
    CHECK(d[2].lsb == 128 && d[2].perBank == 0 && d[2].name.empty());
    CHECK(parseSettingLine("4.numbering=global", d) && d[3].numbering == 1);
    CHECK(parseSettingLine("4.first=1\n", d) && d[3].firstPatch == 1);
    for (const char *bad : {"4.numbering=1", "4.numbering=", "4.first=2", "4.first=off"})
        CHECK(!parseSettingLine(bad, d));
    CHECK(d[3].numbering == 1 && d[3].firstPatch == 1);
}

// ---- Per-channel persistence (#21) ----

std::string freshDir(const char *name)
{
    const auto dir = std::filesystem::temp_directory_path() / (std::string("pacmidi-") + name + "-" + std::to_string(getpid()));
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir.string();
}

void putText(const std::string &path, const char *text)
{
    FILE *f = fopen(path.c_str(), "w");
    CHECK(f);
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

int entryCount(const std::string &dir)
{
    int n = 0;
    for (auto &e : std::filesystem::directory_iterator(dir)) { (void)e; ++n; }
    return n;
}

void testKnobsForChannel()
{
    // The shown channel's knobs are its own saved settings, whatever channel 16 or the knobs
    // themselves hold (a regression test for applying all 16 channels in turn).
    Device d[16];
    d[0] = {"A", 1, 3, 0, 1};
    d[15] = {"Z", 5, 7, 1, 0};
    const int current[kDeviceSettings] = {9, 9, 9, 9};
    int out[kDeviceSettings];
    knobsFor(d[0], true, current, out);
    CHECK(out[0] == 1 && out[1] == 3 && out[2] == 0 && out[3] == 1);
    knobsFor(d[0], false, current, out);  // what is saved beats what the project has
    CHECK(out[0] == 1 && out[1] == 3 && out[2] == 0 && out[3] == 1);
    // Nothing saved: the default if asked for, else the knob stays as it is.
    const Device none;
    knobsFor(none, true, current, out);
    for (int k = 0; k < kDeviceSettings; ++k) CHECK(out[k] == kDefaults[kDeviceParams[k]]);
    knobsFor(none, false, current, out);
    for (int k = 0; k < kDeviceSettings; ++k) CHECK(out[k] == 9);
}

void testRecordSetting()
{
    // Turning one knob changes that setting only.
    Device d {"X", 1, 3, 0, 1};
    CHECK(!recordSetting(d, 0, 1));
    CHECK(recordSetting(d, 1, 5));
    CHECK(d.name == "X" && d.lsb == 1 && d.perBank == 5 && d.numbering == 0 && d.firstPatch == 1);
    CHECK(recordSetting(d, 3, 0));
    CHECK(d.lsb == 1 && d.perBank == 5 && d.numbering == 0 && d.firstPatch == 0);
    CHECK(!recordName(d, "X") && recordName(d, "G11") && d.name == "G11");
}

void testSettleWindow()
{
    CHECK(!settled(1000, 1500));
    CHECK(settled(1500, 1500));
    CHECK(settled(2000, 1500));
}

void testLoadKeepsMemory()
{
    const std::string dir = freshDir("load"), path = dir + "/devices.txt";
    Device d[16];
    d[3] = {"KEEP", 2, -1, -1, -1};
    // No file, an empty file and a file of nothing readable all leave what is in memory.
    CHECK(loadDevicesFile(path, d) == Load::Missing && d[3].name == "KEEP");
    putText(path, "");
    CHECK(loadDevicesFile(path, d) == Load::Empty && d[3].name == "KEEP");
    putText(path, "hello\n# nothing\n");
    CHECK(loadDevicesFile(path, d) == Load::Empty && d[3].name == "KEEP");
    // A damaged file falls back to the backup.
    putText(path + ".bak", "5=BACKUP\n5.lsb=7\n");
    CHECK(loadDevicesFile(path, d) == Load::Ok && d[4].name == "BACKUP" && d[4].lsb == 8);
    CHECK(d[3].name.empty());  // a file that is read replaces the lot
    // A good file wins over the backup.
    putText(path, "1=MAIN\n");
    CHECK(loadDevicesFile(path, d) == Load::Ok && d[0].name == "MAIN" && d[4].name.empty());
    std::filesystem::remove_all(dir);
}

void testUpdateDevices()
{
    const std::string dir = freshDir("update"), path = dir + "/devices.txt";
    const std::string lockDir = freshDir("lock"), lock = lockDir + "/lock";
    int a = 0, b = 0;  // two "instances": their addresses make their temp files
    Device one[16], two[16];
    // The first write makes the file and leaves no temp file behind, nor a lock on the card.
    auto r = updateDevices(path, lock, &a, one, [](Device(&all)[16]) { return recordSetting(all[1], 0, 4); });
    CHECK(r.ok);
    Device back[16];
    CHECK(loadDevicesFile(path, back) == Load::Ok && back[1].lsb == 4);
    CHECK(entryCount(dir) == 1 && entryCount(lockDir) == 1);
    // Another instance, with nothing in memory, changes another channel: channel 2 is kept.
    r = updateDevices(path, lock, &b, two, [](Device(&all)[16]) { return recordSetting(all[4], 1, 9); });
    CHECK(r.ok);
    CHECK(loadDevicesFile(path, back) == Load::Ok && back[1].lsb == 4 && back[4].perBank == 9);
    // The previous file is kept as the backup, and still nothing else is left over.
    Device old[16];
    CHECK(loadDevicesFile(path + ".bak", old) == Load::Ok && old[1].lsb == 4 && old[4].perBank == -1);
    CHECK(entryCount(dir) == 2);
    // Nothing changed: nothing written.
    const auto before = std::filesystem::last_write_time(path);
    r = updateDevices(path, lock, &a, one, [](Device(&)[16]) { return false; });
    CHECK(r.ok && std::filesystem::last_write_time(path) == before);
    // An edit that was kept goes on top of the file as it is now, not over it: a change that
    // another instance made meanwhile is not lost.
    Device kept = {"", -1, -1, 1, -1};
    r = updateDevices(path, lock, &a, one, [&](Device(&all)[16]) { all[1] = kept; return true; });
    CHECK(r.ok);
    CHECK(loadDevicesFile(path, back) == Load::Ok && back[1].numbering == 1 && back[4].perBank == 9);
    std::filesystem::remove_all(dir);
    std::filesystem::remove_all(lockDir);
}

void testUpdateFailure()
{
    // A folder that is not there: the write fails and says so, and the change stays in memory.
    Device d[16];
    int a = 0;
    const auto r = updateDevices("/nonexistent-pacmidi-dir/devices.txt", "/nonexistent-pacmidi-dir/lock", &a, d,
                                 [](Device(&all)[16]) { return recordSetting(all[0], 0, 3); });
    CHECK(!r.ok && r.step && r.err != 0);
    CHECK(d[0].lsb == 3);
}

void testMountPoint()
{
    // Only a mounted folder takes a write that is not hidden later. An ordinary folder or one that
    // is not there is not one. (A real mount is not made here: that is checked on the device.)
    const std::string dir = freshDir("mount");
    CHECK(!isMountPoint(dir));
    CHECK(!isMountPoint(dir + "/nothing"));
    std::filesystem::remove_all(dir);
}

void testDebounce()
{
    // Writes wait for the knob to rest: each turn starts the wait again.
    Debounce d;
    CHECK(!d.due(1000, 500));          // nothing to write
    d.touch(1000);
    CHECK(!d.due(1000, 500) && !d.due(1499, 500) && d.due(1500, 500));
    d.touch(1400);                     // turned again: the wait starts over
    CHECK(!d.due(1500, 500) && !d.due(1899, 500) && d.due(1900, 500));
    d.clear();
    CHECK(!d.due(5000, 500));
}

void testMergePending()
{
    // Only the fields that were edited go over the file's; the rest is as the file has it
    // (another instance may have changed it, even on the same channel).
    Device file[16], mine[16];
    file[0] = {"FILE", 1, 1, 1, 1};
    file[3] = {"OTHER", 2, 2, 0, 0};
    mine[0] = {"STALE", 9, 9, 9, 9};
    mine[3] = {"MINE", 5, 5, 1, 1};
    unsigned fields[16] = {};
    fields[3] = kNameField | 1u << 1;  // the name and Patches/Bank were edited
    mergePending(file, mine, fields);
    CHECK(file[0].name == "FILE" && file[0].lsb == 1 && file[0].perBank == 1);
    CHECK(file[3].name == "MINE" && file[3].perBank == 5);
    CHECK(file[3].lsb == 2 && file[3].numbering == 0 && file[3].firstPatch == 0);
    // Every field.
    fields[0] = kNameField | (1u << kDeviceSettings) - 1;
    mergePending(file, mine, fields);
    CHECK(file[0].name == "STALE" && file[0].lsb == 9 && file[0].firstPatch == 9);
}

void testStillPending()
{
    // A write clears the channels it wrote, unless one was edited again while it was written.
    const unsigned long long then[16] = {1, 4, 0, 7};
    unsigned long long now[16] = {1, 4, 0, 7};
    CHECK(stillPending(0b1011, 0b1011, then, now) == 0);
    now[1] = 5;  // channel 2 turned again meanwhile
    CHECK(stillPending(0b1011, 0b1011, then, now) == 0b0010);
    // Edited after the snapshot, so not part of this write at all.
    CHECK(stillPending(0b1111, 0b1011, then, now) == 0b0110);
}

void testReadCount()
{
    FILE *f = tmpfile();
    CHECK(f);
    if (!f) return;
    fputs("junk\n1=A\n1.lsb=5\n", f);
    rewind(f);
    Device d[16];
    CHECK(readDevices(f, d) == 2);
    fclose(f);
}

void testPadLabels()
{
    // A MiniFreak counts from 1 through the banks: bank 1 starts at 1, bank 2 at 129.
    CHECK(padLabel(0, 1, 128, true, 1) == "1");
    CHECK(padLabel(0, 2, 128, true, 1) == "129");
    CHECK(padLabel(127, 4, 128, true, 1) == "512");
    CHECK(padLabel(5, 2, 128, false, 1) == "6");    // the program alone, from 1
    CHECK(padLabel(5, 2, 128, false, 0) == "5");    // the note number, as before
    CHECK(padLabel(5, 0, 4, false, 0) == "1");      // 4 to a bank (#12)
    CHECK(padLabel(5, 0, 4, true, 1) == "6");
    CHECK(padLabel(9, 0, 128, true, 1) == "10");   // Bank Off counts as the first bank
    CHECK(padLabel(127, 128, 4, true, 1).empty());  // past the last bank: nothing is sent

    FILE *f = tmpfile();
    CHECK(f);
    if (!f) return;
    CHECK(writePadLabels(f, 2, 128, true, 1));
    rewind(f);
    char line[16];
    int lines = 0;
    while (fgets(line, sizeof line, f)) {
        CHECK(std::string(line) == std::to_string(129 + lines) + "\n");
        ++lines;
    }
    fclose(f);
    CHECK(lines == 128);
}

void testPacerGap()
{
    const long gap = 4800;   // 100 ms at 48 kHz
    Pacer p;
    int held = -1;
    // The first note goes out at once.
    CHECK(p.onNote(60, gap));
    p.sent({0, 0, 1, 0, 60});
    // Notes that follow within the gap are held, and the newest one wins.
    p.advance(1000);
    CHECK(!p.onNote(61, gap));
    CHECK(!p.onNote(62, gap));
    CHECK(!p.takeDue(gap, held));
    p.advance(3000);
    CHECK(!p.takeDue(gap, held));
    // Once the gap has passed since the last send, the held note is due, once.
    p.advance(800);
    CHECK(p.takeDue(gap, held) && held == 62);
    CHECK(!p.takeDue(gap, held));
    // A note after a long pause goes out at once.
    p.sent({0, 0, 1, 0, 62});
    p.advance(gap);
    CHECK(p.onNote(70, gap));
}

void testPacerOff()
{
    // A gap of 0 holds nothing, even for notes in the same block.
    Pacer p;
    for (int n = 60; n < 64; ++n) {
        CHECK(p.onNote(n, 0));
        p.sent({0, 0, 1, 0, n});
    }
    int held = -1;
    CHECK(!p.takeDue(0, held));
}

void testPacerChangeOnly()
{
    Pacer p;
    const Key a {0, 0, 1, 0, 10};
    CHECK(!p.isRepeat(a, true));         // nothing sent yet
    p.sent(a);
    CHECK(p.isRepeat(a, true));          // same program again: skipped
    CHECK(!p.isRepeat(a, false));        // with the guard off, it is sent
    CHECK(!p.isRepeat({0, 0, 1, 0, 11}, true));   // another program
    CHECK(!p.isRepeat({1, 0, 1, 0, 10}, true));   // another output
    CHECK(!p.isRepeat({0, 1, 1, 0, 10}, true));   // another channel
    CHECK(!p.isRepeat({0, 0, 2, 0, 10}, true));   // another bank
    CHECK(!p.isRepeat({0, 0, 1, 5, 10}, true));   // another bank LSB
    // A failed send, or a new start, forgets what the synth has.
    p.failed();
    CHECK(!p.isRepeat(a, true));
    p.sent(a);
    p.forget();
    CHECK(!p.isRepeat(a, true));
}

// The whole of a file, or "" if there is none.
std::string contents(const char *path)
{
    std::string text;
    if (FILE *f = fopen(path, "r")) {
        for (int c; (c = fgetc(f)) != EOF;) text += static_cast<char>(c);
        fclose(f);
    }
    return text;
}

void testDebugLog()
{
    const std::string name = "/tmp/pacmidi_log_test." + std::to_string(getpid());
    const char *path = name.c_str();
    remove(path);
    {
        DebugLog<4> log(path);
        // Queueing a line does no file I/O.
        log.line("send PC %d", 1);
        log.line("send PC %d", 2);
        CHECK(contents(path).empty());
        log.flush();
        CHECK(contents(path) == "send PC 1\nsend PC 2\n");

        // A full queue drops the new lines, and says how many.
        for (int i = 3; i <= 8; ++i) log.line("send PC %d", i);
        log.flush();
        CHECK(contents(path) == "send PC 1\nsend PC 2\nsend PC 3\nsend PC 4\nsend PC 5\n"
                                "send PC 6\n2 lines dropped\n");

        // A line too long for its slot is cut short.
        remove(path);
        log.line("%s", std::string(500, 'x').c_str());
        log.flush();
        CHECK(contents(path) == std::string(kLogLine - 1, 'x') + "\n");
    }
    remove(path);
    // The thread writes what is queued, and stop() writes the rest.
    {
        DebugLog<64> log(path);
        log.start();
        log.line("a");
        for (int i = 0; i < 100 && contents(path).empty(); ++i) usleep(20000);
        CHECK(contents(path) == "a\n");
        log.line("b");
        log.stop();
        CHECK(contents(path) == "a\nb\n");
        log.start();  // and can start again
        log.line("c");
    }  // destroyed while running
    CHECK(contents(path) == "a\nb\nc\n");
    remove(path);
    // A queue filled from one thread while another writes keeps the lines whole and in order.
    {
        DebugLog<8> log(path);
        std::atomic<bool> done {false};
        std::thread producer([&log, &done] {
            for (int i = 0; i < 2000; ++i) {
                log.line("%d", i);
                if (i % 4 == 3) usleep(100);  // leaves the writer time to make room
            }
            done = true;
        });
        while (!done) log.flush();
        producer.join();
        log.flush();
        int last = -1, written = 0, dropped = 0;
        if (FILE *f = fopen(path, "r")) {
            char text[kLogLine + 1];
            while (fgets(text, sizeof text, f)) {
                int n = 0;
                if (strstr(text, "dropped")) {
                    CHECK(sscanf(text, "%d", &n) == 1);
                    dropped += n;
                } else {
                    CHECK(sscanf(text, "%d", &n) == 1 && n > last);
                    last = n;
                    ++written;
                }
            }
            fclose(f);
        }
        CHECK(written + dropped == 2000);
        CHECK(written > 100);  // far more than the queue holds: both threads ran together
    }
    remove(path);
}

} // namespace

int main()
{
    testStep();
    testMessages();
    testDefaults();
    testPatchesPerBank();
    testPatchNumber();
    testDeviceLines();
    testDeviceFile();
    testLastShown();
    testSpelling();
    testSavedDevices();
    testSettingLines();
    testPadLabels();
    testKnobsForChannel();
    testRecordSetting();
    testSettleWindow();
    testLoadKeepsMemory();
    testUpdateDevices();
    testUpdateFailure();
    testMountPoint();
    testDebounce();
    testMergePending();
    testStillPending();
    testReadCount();
    testPacerGap();
    testPacerOff();
    testPacerChangeOnly();
    testDebugLog();
    printf(failures ? "%d CHECK(s) failed\n" : "all tests passed\n", failures);
    return failures;
}
