// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Pac-Midi: each incoming note sends Bank Select + Program Change to external gear.
// Note number = program. The Bank knob sets the bank; velocity is ignored. With Patches/Bank
// below 128, the notes run on through the banks instead (see targetFor()). Each channel can be
// given a device name, spelled on the third page of knobs which is saved with that channel's Bank
// LSB, Patches/Bank, Numbering and First Patch. The patch number of every note is also written
// to a file, for the Keyboard-mode overlay in custom-resources/ to show on the pads.
#include "DeviceStore.h"
#include "PacMidiMap.h"
#include "Poller.h"
#ifdef PACMIDI_DEBUG_LOG
#include "DebugLog.h"
#endif

#include "public.sdk/source/vst/vstsinglecomponenteffect.h"  // must come first
#include "vst/State.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstparameters.h"

#include <alsa/asoundlib.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace pacmidi {

const FUID kClassId(0x7A1C4E90, 0x3B2D4F18, 0x9C55A0D2, 0x61E8B7F4);
constexpr const char *kVendor = "Maschine Plus Lab";
constexpr const char *kName = "Pac-Midi";

constexpr uint32_t kStateMagic = lab::vst::stateMagic('P', 'M', 'I', 'D');
constexpr uint32_t kStateVersion = 1;

#ifdef PACMIDI_DEBUG_LOG
constexpr const char *kVersionText = LAB_PLUGIN_VERSION " DBG";
#else
constexpr const char *kVersionText = LAB_PLUGIN_VERSION;
#endif

// Gap between the messages of one note. Some synths drop a Program Change that arrives in the
// same instant as the Bank Select. Not yet tested on a MiniFreak: tune it there.
constexpr long kMessageGapNs = 2'000'000;
// After a project is loaded, the host may send its knob values back: for this long, knob turns
// are not saved.
constexpr long long kSettleMs = 1000;
// The devices file is written once the knobs have rested for this long (see flushIfDue()).
constexpr long long kSaveQuietMs = 500;

// The device of each channel: its name (#1) and settings. Shared by every project and instance.
constexpr const char *kCardDir = "/run/media/mmcblk0p1";
constexpr const char *kDevicesPath = "/run/media/mmcblk0p1/pacmidi-devices.txt";
// Instances lock this against each other while they change the file. Not on the card, which would
// keep a file for it.
constexpr const char *kDevicesLockPath = "/tmp/pacmidi-devices.lock";
// The pad labels, read by custom-resources/.../PadModeHelper.lua. One file: the instance that
// last changed or was switched on wins.
constexpr const char *kPadsPath = "/run/media/mmcblk0p1/pacmidi-pads.txt";

// Last PC: "-", then a number up to 16384. It makes its text when asked, rather than holding a
// list of 16386 strings.
class NumberReadout : public Parameter {
public:
    NumberReadout(const TChar *title, ParamID id)
        : Parameter(title, id, nullptr, 0, kChoices[kLast] - 1, ParameterInfo::kCanAutomate) {}

    void toString(ParamValue normalized, String128 string) const override {
        const int i = step(normalized, kChoices[kLast]);
        UString(string, 128).fromAscii(i == 0 ? "-" : std::to_string(i - 1).c_str());
    }

    // A readout: typed text sets nothing.
    bool fromString(const TChar *, ParamValue &) const override { return false; }
};

// Channel 1..16, each with its device's name, if it has one.
class ChannelParameter : public Parameter {
public:
    explicit ChannelParameter(const Device (&devices)[16])
        : Parameter(STR16("Channel"), kChannel, nullptr, 0, kChoices[kChannel] - 1,
                    ParameterInfo::kCanAutomate),
          devices(devices) {}

    void toString(ParamValue normalized, String128 string) const override {
        const int i = step(normalized, kChoices[kChannel]);
        std::string text = std::to_string(i + 1);
        if (!devices[i].name.empty()) text += " " + devices[i].name;
        UString(string, 128).fromAscii(text.c_str());
    }

    bool fromString(const TChar *, ParamValue &) const override { return false; }

private:
    const Device (&devices)[16];
};

class Plugin : public SingleComponentEffect {
public:
    Plugin() {
        for (auto &channel : saved)
            for (auto &s : channel) s.store(-1, std::memory_order_relaxed);
    }

    // Whatever was turned last goes to the file even if the host never calls terminate().
    ~Plugin() override {
        padWriter.stop();
        flushNow();
    }

    static FUnknown *createInstance(void *) { return static_cast<IAudioProcessor *>(new Plugin); }

    tresult PLUGIN_API initialize(FUnknown *context) override {
        tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
        addEventInput(STR16("Notes"), 16);
        loadDevices();
#ifdef PACMIDI_DEBUG_LOG
        debugLog.start();
#endif
        parameters.addParameter(new ChannelParameter(devices));
        addParameter(numbers(STR16("Bank"), kBank, "Off", 1, 128));
        addParameter(numbers(STR16("Bank LSB"), kBankLsb, "Off", 0, 127));
        auto *out = new StringListParameter(STR16("Output"), kOutput);
        out->appendString(STR16("DIN"));
        out->appendString(STR16("USB"));
        addParameter(out);
        auto *gap = new StringListParameter(STR16("Min Gap"), kMinGap);
        for (int ms : kMinGapMs) {
            char text[16];
            if (ms == 0) snprintf(text, sizeof text, "Off");
            else snprintf(text, sizeof text, "%d ms", ms);
            appendText(gap, text);
        }
        addParameter(gap);
        auto *once = new StringListParameter(STR16("Change Only"), kChangeOnly);
        appendText(once, "Off");
        appendText(once, "On");
        addParameter(once);
        addParameter(numbers(STR16("Patches/Bank"), kPerBank, nullptr, 1, 128));
        // #13: shows which build is installed. Maschine+ leaves read-only parameters off its
        // displays, so this is an ordinary knob whose choices all read the same: turning it
        // changes nothing. Registered so that it lands on the 8th knob.
        auto *ver = new StringListParameter(STR16("Version"), kVersion);
        for (int i = 0; i < kChoices[kVersion]; ++i) appendText(ver, kVersionText);
        addParameter(ver);
        // The second page (#11). Last PC only shows what was sent, but is not marked
        // read-only, or Maschine+ would leave it off; process() puts it back if it is turned.
        parameters.addParameter(new NumberReadout(STR16("Last PC"), kLast));
        auto *numbering = new StringListParameter(STR16("Numbering"), kNumbering);
        appendText(numbering, "Program");
        appendText(numbering, "Global");
        addParameter(numbering);
        auto *first = new StringListParameter(STR16("First Patch"), kFirstPatch);
        appendText(first, "0");
        appendText(first, "1");
        addParameter(first);
        // The third page: the selected channel's name, a letter to a knob (#1).
        for (int i = 0; i < kNameSpacers; ++i) {
            auto *spacer = new StringListParameter(STR16("-"), kSpacerFirst + i);
            appendText(spacer, " ");
            appendText(spacer, " ");
            parameters.addParameter(spacer);
        }
        for (int i = 0; i < kNameLetters; ++i) {
            char title[16];
            snprintf(title, sizeof title, "Name %d", i + 1);
            String128 wide;
            UString(wide, 128).fromAscii(title);
            auto *letter = new StringListParameter(wide, kLetterFirst + i);
            appendText(letter, "_");  // blank
            for (int a = 1; a < kAlphabetSize; ++a) {
                const char text[2] = {kAlphabet[a], 0};
                appendText(letter, text);
            }
            parameters.addParameter(letter);
        }

        // Now that the knobs exist: what is saved for the first channel. There is one set of
        // knobs for all channels, so only the shown channel's settings can go on them; another
        // channel's follow when it is switched to (setParamNormalized, followChannel).
        applyDevice(shownChannel(), false);
        showName();
        // Nothing is written until something changes or the plug-in is switched on, so that a
        // host that only loads it to look leaves the file alone.
        padsWritten = padsNow();
        padWriter.start([this] {
            writePads();
            flushIfDue();
        });

        if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0) {
            seq = nullptr;
        } else {
            snd_seq_set_client_name(seq, "Pac-Midi");
            port = snd_seq_create_simple_port(seq, "out", SND_SEQ_PORT_CAP_READ,
                                              SND_SEQ_PORT_TYPE_APPLICATION);
            // A queue to space out the messages of one note. Without one they go out at once.
            queue = snd_seq_alloc_queue(seq);
            if (queue >= 0) {
                snd_seq_start_queue(seq, queue, nullptr);
                snd_seq_drain_output(seq);
            }
            resolveAll();
        }
        return kResultOk;
    }

    // The host's knob turns, not on the audio thread: the channel's device follows them.
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) override {
        const int channel = shownChannel();
        const tresult r = SingleComponentEffect::setParamNormalized(id, v);
        if (r != kResultOk) return r;
        if (id == kChannel && shownChannel() != channel) {
            value[kChannel].store(shownChannel(), std::memory_order_relaxed);  // see saveDevice()
            loadDevices();
            applyDevice(shownChannel(), true);
            showName();
            refreshLast.store(true, std::memory_order_release);  // the numbering may have changed
        } else if (id == kBankLsb || id == kPerBank || id == kNumbering || id == kFirstPatch ||
                   (id >= kLetterFirst && id < kLetterFirst + kNameLetters)) {
            saveDevice(id);
        }
        return r;
    }

    // Not on the audio thread: look the outputs up again, e.g. after a device was plugged in.
    tresult PLUGIN_API setActive(TBool state) override {
        if (state && seq) resolveAll();
        if (state) padsWritten.store(-1, std::memory_order_relaxed);  // write the file again
        if (state) retryDevices();
        else flushNow();  // switched off: what was turned last is written now
        pacer.forget();  // the synth may have changed patch since: send the next one
        return SingleComponentEffect::setActive(state);
    }

    tresult PLUGIN_API terminate() override {
        padWriter.stop();
        flushNow();  // what was turned last
        if (seq) {
            if (queue >= 0) snd_seq_free_queue(seq, queue);
            snd_seq_close(seq);
        }
        seq = nullptr;
        port = -1;
        queue = -1;
        for (bool &ok : destOk) ok = false;
#ifdef PACMIDI_DEBUG_LOG
        debugLog.stop();
#endif
        return SingleComponentEffect::terminate();
    }

    // Knob settings are saved with the Maschine project, in the repository's state format.
    // Last PC is output only and Version has nothing to set: both are written below like every
    // other parameter (the format has no per-parameter exception), but never restored.
    tresult PLUGIN_API setState(IBStream *stream) override {
        std::array<double, kParamCount> values;
        for (unsigned id = 0; id < kParamCount; ++id) values[id] = normal(kDefaults[id], kChoices[id]);
        uint32_t version = 0;
        if (!lab::vst::readState(stream, kStateMagic, version, values) || version != kStateVersion)
            return kResultFalse;
        // Only a state that read completely is applied.
        for (unsigned id = 0; id < kParamCount; ++id) {
            if (id == kLast || id == kVersion) continue;
            value[id].store(step(values[id], kChoices[id]), std::memory_order_relaxed);
            SingleComponentEffect::setParamNormalized(
                id, normal(value[id].load(std::memory_order_relaxed), kChoices[id]));
        }
        // What is saved for the channel's device goes before what the project has.
        loadDevices();
        applyDevice(shownChannel(), false);
        showName();
        // A host may now send the project's knob values back one by one: not the user's edits.
        settleUntilMs.store(nowMs() + kSettleMs, std::memory_order_relaxed);
        refreshLast.store(true, std::memory_order_release);  // the numbering may have changed
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream *stream) override {
        std::array<double, kParamCount> values;
        for (unsigned id = 0; id < kParamCount; ++id)
            values[id] = normal(value[id].load(std::memory_order_relaxed), kChoices[id]);
        return lab::vst::writeState(stream, kStateMagic, kStateVersion, values) ? kResultOk
                                                                               : kResultFalse;
    }

    tresult PLUGIN_API process(ProcessData &data) override {
        for (long &t : retryIn) t = std::max(0L, t - data.numSamples);
        pacer.advance(data.numSamples);

        // Last PC needs reporting again
        bool refresh = refreshLast.exchange(false, std::memory_order_acquire);

        // A new channel brings its device's settings, before the block's own knob changes.
        if (IParameterChanges *changes = data.inputParameterChanges)
            if (followChannel(*changes, data)) refresh = true;

        // Only the last point of each parameter in the block counts, and it applies before the
        // block's notes, whatever its sample offset: a Bank change and a note in the same block
        // use the new bank.
        if (IParameterChanges *changes = data.inputParameterChanges) {
            for (int32 i = 0; i < changes->getParameterCount(); ++i) {
                IParamValueQueue *q = changes->getParameterData(i);
                if (!q || q->getPointCount() == 0) continue;
                int32 offset; ParamValue v;
                if (q->getPoint(q->getPointCount() - 1, offset, v) != kResultTrue) continue;
                const ParamID id = q->getParameterId();
                // Only a value that differs, so that a host that sends a report back does not
                // start a loop.
                if ((id == kLast || id == kNumbering || id == kFirstPatch) &&
                    step(v, kChoices[id]) != value[id].load(std::memory_order_relaxed))
                    refresh = true;
                if (id < kParamCount && id != kLast && id != kVersion)
                    value[id].store(step(v, kChoices[id]), std::memory_order_relaxed);
            }
        }

        if (refresh) showLast(data, 0);

        // A note that was held back for Min Gap goes first, once its time has come.
        int held;
        if (pacer.takeDue(gapSamples(), held)) deliver(held, data, 0);

        if (IEventList *events = data.inputEvents) {
            for (int32 i = 0; i < events->getEventCount(); ++i) {
                Event e {};
                if (events->getEvent(i, e) != kResultOk) continue;
                if (e.type != Event::kNoteOnEvent || e.noteOn.velocity <= 0.f) continue;
                if (e.noteOn.pitch < 0 || e.noteOn.pitch > 127) continue;
                // A note past the last bank is ignored here, so that it does not replace a
                // note that Min Gap is holding.
                Target unused {};
                if (!target(e.noteOn.pitch, unused)) continue;
                if (pacer.onNote(e.noteOn.pitch, gapSamples()))
                    deliver(e.noteOn.pitch, data, e.sampleOffset);
            }
        }

        for (int32 b = 0; b < data.numOutputs; ++b) {
            AudioBusBuffers &out = data.outputs[b];
            for (int32 c = 0; c < out.numChannels; ++c)
                if (data.symbolicSampleSize == kSample32 && out.channelBuffers32[c])
                    memset(out.channelBuffers32[c], 0, data.numSamples * sizeof(float));
            out.silenceFlags = (uint64(1) << out.numChannels) - 1;
        }
        return kResultOk;
    }

private:
    // Adds the parameter and makes its current value its default, so that a reset in the host
    // goes to the default and not to the first entry.
    void addParameter(StringListParameter *p) {
        const ParamID id = p->getInfo().id;
        if (id < kParamCount) {
            const int index = kDefaults[id];
            p->getInfo().defaultNormalizedValue = normal(index, kChoices[id]);
            p->setNormalized(normal(index, kChoices[id]));
        }
        parameters.addParameter(p);
    }

    static void appendText(StringListParameter *p, const char *text) {
        String128 w;
        UString(w, 128).fromAscii(text);
        p->appendString(w);
    }

    long gapSamples() const {
        const int ms = kMinGapMs[value[kMinGap].load(std::memory_order_relaxed)];
        const double rate = processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0;
        return static_cast<long>(ms * rate / 1000.0);
    }

    bool target(int note, Target &out) const {
        return targetFor(note, value[kBank].load(std::memory_order_relaxed),
                         value[kPerBank].load(std::memory_order_relaxed) + 1, out);
    }

    // Sends a note's messages, unless Change Only says the synth already has this program.
    void deliver(int note, ProcessData &data, int32 offset) {
        Target to;
        if (!target(note, to)) return;  // the knobs moved while Min Gap held the note
        const Key key {value[kOutput].load(std::memory_order_relaxed),
                       value[kChannel].load(std::memory_order_relaxed),
                       to.bank,
                       value[kBankLsb].load(std::memory_order_relaxed), to.program};
        if (pacer.isRepeat(key, value[kChangeOnly].load(std::memory_order_relaxed) == 1)) return;
        if (!send(to)) {
            pacer.failed();
            return;
        }
        pacer.sent(key);
        lastSent = to;
        lastPerBank = value[kPerBank].load(std::memory_order_relaxed) + 1;
        showLast(data, offset);
    }

    // Puts the last note's number, as Numbering and First Patch have it, into Last PC and tells the host.
    void showLast(ProcessData &data, int32 offset) {
        const bool global = value[kNumbering].load(std::memory_order_relaxed) == 1;
        const int first = value[kFirstPatch].load(std::memory_order_relaxed);
        value[kLast].store(lastShown(lastSent, lastPerBank, global, first), std::memory_order_relaxed);
        report(data, offset);
    }

    // Reads the file again, as another instance may have written it. Never on the audio thread,
    // like all of the file handling here. A file that is missing, empty or unreadable changes
    // nothing that is known (see loadDevicesFile()). True if the file was read. The host's
    // control thread only, which is the only one that changes `devices`.
    bool loadDevices() {
        // Edits that are not written yet go first, or reading would replace them.
        flushNow();
        {
            std::lock_guard<std::mutex> lock(editMutex);
            if (dirty) return false;
        }
        Device read[16];
        copyDevices(read, devices);
        const Load r = loadDevicesFile(kDevicesPath, read);
        // Not read: perhaps the card is not mounted yet. Look again when the plug-in is switched
        // on, and write nothing meanwhile (flushNow()).
        loadPending = r != Load::Ok;
#ifdef PACMIDI_DEBUG_LOG
        if (r != Load::Ok) debugLog.line("devices file not read: %s", r == Load::Missing ? "missing" : "empty");
#endif
        if (r == Load::Ok) {
            std::lock_guard<std::mutex> lock(editMutex);
            copyDevices(devices, read);
        }
        publish();
        return r == Load::Ok;
    }

    static void copyDevices(Device (&to)[16], const Device (&from)[16]) {
        for (int c = 0; c < 16; ++c) to[c] = from[c];
    }

    // When the plug-in is switched on: write what could not be written, and read what could not
    // be read, with what the file has beating what the project had.
    void retryDevices() {
        flushNow();
        if (!loadPending) return;
        if (loadDevices()) {
            applyDevice(shownChannel(), false);
            showName();
            refreshLast.store(true, std::memory_order_release);
        }
    }

    // The writer thread, every 100 ms: writes the edits once the knobs have rested.
    void flushIfDue() {
        {
            std::lock_guard<std::mutex> lock(editMutex);
            if (!saveWait.due(nowMs(), kSaveQuietMs)) return;
        }
        flushNow();
    }

    // Writes the edited channels to the file, on top of the file as it is now, so that neither
    // another instance's change nor a good file is lost. Nothing is written to a card that is not
    // mounted. What does not get written stays marked, and is tried again after the next rest.
    // Not the audio thread. One write at a time; edits made meanwhile are kept for the next one.
    void flushNow() {
        std::lock_guard<std::mutex> writing(writeMutex);
        Device mine[16];
        unsigned mask;
        unsigned fields[16];
        unsigned long long then[16];
        {
            std::lock_guard<std::mutex> lock(editMutex);
            mask = dirty;
            if (!mask) {
                saveWait.clear();
                return;
            }
            copyDevices(mine, devices);
            for (int c = 0; c < 16; ++c) {
                then[c] = editCount[c];
                fields[c] = editedFields[c];
            }
        }
        Device work[16];
        copyDevices(work, mine);
        SaveResult r;
        if (!isMountPoint(kCardDir)) {
            r = {false, "mount", ENODEV};
        } else {
            r = updateDevices(kDevicesPath, kDevicesLockPath, this, work, [&](Device (&all)[16]) {
                mergePending(all, mine, fields);
                return true;
            });
        }
        std::lock_guard<std::mutex> lock(editMutex);
        if (r.ok) {
            const unsigned before = dirty;
            dirty = stillPending(dirty, mask, then, editCount);
            for (int c = 0; c < 16; ++c)
                if ((before & ~dirty) & (1u << c)) editedFields[c] = 0;
        }
        if (dirty) saveWait.touch(nowMs());  // not written, or edited again meanwhile
        else saveWait.clear();
#ifdef PACMIDI_DEBUG_LOG
        // Once for each way of failing, not at every retry.
        const int failure = r.ok ? 0 : (static_cast<int>(r.step[0]) << 16) + r.err;
        if (failure != lastFailure) {
            lastFailure = failure;
            if (!r.ok) debugLog.line("devices file not written: %s failed, errno %d", r.step, r.err);
        }
#endif
    }

    static long long nowMs() {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }

    // Copies the settings to where the audio thread may read them.
    void publish() {
        for (int c = 0; c < 16; ++c)
            for (int k = 0; k < kDeviceSettings; ++k)
                saved[c][k].store(devices[c].*kDeviceFields[k], std::memory_order_relaxed);
    }

    // What the knob kDeviceParams[k] is for a channel: what is saved, or else the default.
    int setting(int k, int channel) const {
        const int s = saved[channel][k].load(std::memory_order_relaxed);
        return s >= 0 ? s : kDefaults[kDeviceParams[k]];
    }

    // Turns the device's knobs to the channel's settings. Without `orDefault`, a setting that is
    // not saved stays as it is.
    void applyDevice(int channel, bool orDefault) {
        Device d;
        int current[kDeviceSettings], out[kDeviceSettings];
        for (int k = 0; k < kDeviceSettings; ++k) {
            d.*kDeviceFields[k] = saved[channel][k].load(std::memory_order_relaxed);
            current[k] = value[kDeviceParams[k]].load(std::memory_order_relaxed);
        }
        knobsFor(d, orDefault, current, out);
        for (int k = 0; k < kDeviceSettings; ++k) {
            const unsigned id = kDeviceParams[k];
            value[id].store(out[k], std::memory_order_relaxed);
            SingleComponentEffect::setParamNormalized(id, normal(out[k], kChoices[id]));
        }
    }

    // The same on the audio thread, for a channel that changes there. True if it did.
    bool followChannel(IParameterChanges &changes, ProcessData &data) {
        bool followed = false;
        for (int32 i = 0; i < changes.getParameterCount(); ++i) {
            IParamValueQueue *q = changes.getParameterData(i);
            if (!q || q->getParameterId() != kChannel || q->getPointCount() == 0) continue;
            int32 offset; ParamValue v;
            if (q->getPoint(q->getPointCount() - 1, offset, v) != kResultTrue) continue;
            const int channel = step(v, kChoices[kChannel]);
            if (channel == value[kChannel].load(std::memory_order_relaxed)) continue;
            followed = true;
            for (int k = 0; k < kDeviceSettings; ++k) {
                const unsigned id = kDeviceParams[k];
                const int s = setting(k, channel);
                value[id].store(s, std::memory_order_relaxed);
                int32 index = 0, point = 0;
                if (data.outputParameterChanges)
                    if (auto *out = data.outputParameterChanges->addParameterData(id, index))
                        out->addPoint(0, normal(s, kChoices[id]), point);
            }
        }
        return followed;
    }

    // What the pad labels depend on, in one number.
    int padsNow() const {
        const auto at = [this](unsigned id) { return value[id].load(std::memory_order_relaxed); };
        return ((at(kBank) * kChoices[kPerBank] + at(kPerBank)) * 2 + at(kNumbering)) * 2 +
               at(kFirstPatch);
    }

    // Writes the number of every note's patch, for the pads in Keyboard mode, if that has changed
    // since it was last written. padWriter's thread only, which sees changes made on the audio
    // thread as well as the host's.
    void writePads() {
        const int now = padsNow();
        if (padsWritten.exchange(now, std::memory_order_relaxed) == now) return;
        const int first = now % 2, global = now / 2 % 2, rest = now / 4;
        bool done = false;  // a write that fails is tried again
        // A temporary file of this instance's own, as others may be writing theirs.
        char temp[96];
        snprintf(temp, sizeof temp, "%s.%p", kPadsPath, static_cast<void *>(this));
        if (FILE *f = fopen(temp, "w")) {
            const bool written = writePadLabels(f, rest / kChoices[kPerBank],
                                                rest % kChoices[kPerBank] + 1, global == 1, first);
            done = fclose(f) == 0 && written && rename(temp, kPadsPath) == 0;
            if (!done) remove(temp);
        }
        if (!done) padsWritten.store(-1, std::memory_order_relaxed);
    }

    int shownChannel() { return step(getParamNormalized(kChannel), kChoices[kChannel]); }

    // Turns the letter knobs to the selected channel's name.
    void showName() {
        int letters[kNameLetters];
        lettersOf(devices[shownChannel()].name, letters);
        for (int i = 0; i < kNameLetters; ++i)
            if (Parameter *p = parameters.getParameter(kLetterFirst + i))
                p->setNormalized(normal(letters[i], kAlphabetSize));
        if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
    }

    // A letter or one of the device's setting knobs, `id`, was turned: saves that for the channel
    // and nothing else, on top of the file as it is now (another instance may have changed it).
    void saveDevice(ParamID id) {
        const int channel = shownChannel();
        // While the audio thread is on another channel than the knobs, they may be showing either
        // one's settings, as when a host sends back what followChannel() reported: save nothing.
        if (channel != value[kChannel].load(std::memory_order_relaxed)) return;
        // Just after a project was loaded, knob values coming back are the project's, not edits.
        // The file beats the project: the knobs go back to what the file has.
        if (!settled(nowMs(), settleUntilMs.load(std::memory_order_relaxed))) {
            applyDevice(channel, false);
            if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
            return;
        }
        int k = -1;
        for (int i = 0; i < kDeviceSettings; ++i)
            if (kDeviceParams[i] == id) k = i;
        int letters[kNameLetters];
        for (int i = 0; i < kNameLetters; ++i)
            letters[i] = step(getParamNormalized(kLetterFirst + i), kAlphabetSize);
        const int turned = k >= 0 ? step(getParamNormalized(id), kChoices[id]) : 0;
        const bool changedNow = updateAndNote(channel, k, turned, letters);
        if (!changedNow) return;
        publish();
        if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
    }

    // The change, in memory now and in the file once the knobs have rested (flushIfDue()). A host
    // that only repeats what is known changes nothing, and so writes nothing. Unchanged letters
    // leave a name that they cannot show in full, from a hand-written file.
    bool updateAndNote(int channel, int k, int turned, const int (&letters)[kNameLetters]) {
        std::lock_guard<std::mutex> lock(editMutex);
        Device &d = devices[channel];
        bool changed;
        if (k >= 0) {
            changed = recordSetting(d, k, turned);
        } else {
            int before[kNameLetters];
            lettersOf(d.name, before);
            changed = spellName(letters) != spellName(before) && recordName(d, spellName(letters));
        }
        if (changed) {
            dirty |= 1u << channel;
            editedFields[channel] |= k >= 0 ? 1u << k : kNameField;
            ++editCount[channel];
            saveWait.touch(nowMs());
        }
        return changed;
    }

    static StringListParameter *numbers(const TChar *title, ParamID id, const char *off,
                                        int first, int last,
                                        int32 flags = ParameterInfo::kCanAutomate |
                                                      ParameterInfo::kIsList) {
        auto *p = new StringListParameter(title, id, nullptr, flags);
        auto add = [p](const char *text) {
            String128 w;
            UString(w, 128).fromAscii(text);
            p->appendString(w);
        };
        if (off) add(off);
        for (int i = first; i <= last; ++i) {
            char a[8];
            snprintf(a, sizeof a, "%d", i);
            add(a);
        }
        return p;
    }

    void report(ProcessData &data, int32 offset) {
        if (!data.outputParameterChanges) return;
        int32 index = 0, point = 0;
        if (auto *q = data.outputParameterChanges->addParameterData(kLast, index))
            q->addPoint(offset, normal(value[kLast].load(std::memory_order_relaxed),
                                       kChoices[kLast]), point);
    }

    // DIN is Maschine+'s own port. USB is the first USB MIDI device on the Maschine's host port,
    // or, with none connected, "USB MAS+": the Maschine's own link to a computer.
    // Looked up by name because client numbers can change.
    bool findOutput(bool usb, snd_seq_addr_t &addr) {
        bool haveFallback = false;
        snd_seq_addr_t fallback {};
        snd_seq_client_info_t *client;
        snd_seq_port_info_t *info;
        snd_seq_client_info_alloca(&client);
        snd_seq_port_info_alloca(&info);
        snd_seq_client_info_set_client(client, -1);
        while (snd_seq_query_next_client(seq, client) >= 0) {
            const int id = snd_seq_client_info_get_client(client);
            const char *name = snd_seq_client_info_get_name(client);
            const bool din = strcmp(name, "Maschine Plus") == 0;
            dumpClient(client, id);
            if (usb) {
                if (snd_seq_client_info_get_type(client) != SND_SEQ_KERNEL_CLIENT || id == 0 ||
                    din || strcmp(name, "Midi Through") == 0)
                    continue;
            } else if (!din) {
                continue;
            }
            const bool computerLink = usb && strcmp(name, "USB MAS+") == 0;
            snd_seq_port_info_set_client(info, id);
            snd_seq_port_info_set_port(info, -1);
            while (snd_seq_query_next_port(seq, info) >= 0) {
                if (!(snd_seq_port_info_get_capability(info) & SND_SEQ_PORT_CAP_WRITE))
                    continue;
                snd_seq_addr_t found;
                found.client = id;
                found.port = snd_seq_port_info_get_port(info);
                if (computerLink) {  // keep looking: a device on the host port comes first
                    if (!haveFallback) { fallback = found; haveFallback = true; }
                    break;
                }
                addr = found;
                return true;
            }
        }
        if (haveFallback) addr = fallback;
        return haveFallback;
    }

    void resolveAll() {
        for (int o = 0; o < 2; ++o) destOk[o] = findOutput(o == 1, dest[o]);
    }

    // Every message of a note goes through the queue, the first one at once and each later one
    // `delayNs` after the queue's now. Equal times keep their order, so the messages of two
    // notes close together do not interleave. Without a queue they go out directly.
    int emit(snd_seq_event_t &ev, const snd_seq_addr_t &dest, long delayNs) {
        snd_seq_ev_set_source(&ev, port);
        snd_seq_ev_set_dest(&ev, dest.client, dest.port);
        if (queue >= 0) {
            snd_seq_real_time_t t {0, static_cast<unsigned>(delayNs)};
            snd_seq_ev_schedule_real(&ev, queue, 1, &t);
            const int r = snd_seq_event_output(seq, &ev);
            return r < 0 ? r : snd_seq_drain_output(seq);
        }
        snd_seq_ev_set_direct(&ev);
        return snd_seq_event_output_direct(seq, &ev);
    }

    bool send(const Target &to) {
        if (!seq || port < 0) return false;
        const int o = value[kOutput].load(std::memory_order_relaxed) == 1 ? 1 : 0;
        // Cached lookup. A missing output is searched for again at most once a second, so that
        // an unplugged USB device does not cost a full ALSA walk for every note.
        if (!destOk[o] && retryIn[o] == 0) {
            destOk[o] = findOutput(o == 1, dest[o]);
            if (!destOk[o]) retryIn[o] = retryGap();
        }
        if (!destOk[o]) return false;

        Message messages[3];
        const int count = messagesFor(value[kChannel].load(std::memory_order_relaxed),
                                      to.bank,
                                      value[kBankLsb].load(std::memory_order_relaxed), to.program,
                                      messages);
        int result = 0;
        for (int i = 0; i < count && result >= 0; ++i) {
            snd_seq_event_t ev;
            snd_seq_ev_clear(&ev);
            if (messages[i].kind == Message::Controller)
                snd_seq_ev_set_controller(&ev, messages[i].channel, messages[i].number,
                                          messages[i].value);
            else
                snd_seq_ev_set_pgmchange(&ev, messages[i].channel, messages[i].value);
            result = emit(ev, dest[o], i * kMessageGapNs);
            logSend(messages[i], dest[o], result);
        }
        if (result == -EAGAIN) {
            // The output pool is full: drop this note's messages, so that none goes out late.
            snd_seq_drop_output(seq);
        } else if (result < 0) {  // device went away: look again, but not before the gap
            destOk[o] = false;
            retryIn[o] = retryGap();
        }
        return result >= 0;
    }

    long retryGap() const {
        return processSetup.sampleRate > 0 ? static_cast<long>(processSetup.sampleRate) : 48000;
    }

#ifdef PACMIDI_DEBUG_LOG
    // Debug builds only (-DPACMIDI_DEBUG_LOG): lists every ALSA client and port to the SD card
    // whenever the outputs are looked up, to confirm the DIN and USB port names on the device.
    // Both of these may run on the audio thread, so they only queue lines (see DebugLog).
    void dumpClient(snd_seq_client_info_t *client, int id) {
        snd_seq_port_info_t *info;
        snd_seq_port_info_alloca(&info);
        debugLog.line("client %d \"%s\" type %d", id, snd_seq_client_info_get_name(client),
                 snd_seq_client_info_get_type(client));
        snd_seq_port_info_set_client(info, id);
        snd_seq_port_info_set_port(info, -1);
        while (snd_seq_query_next_port(seq, info) >= 0)
            debugLog.line("  port %d \"%s\" cap 0x%x", snd_seq_port_info_get_port(info),
                     snd_seq_port_info_get_name(info), snd_seq_port_info_get_capability(info));
    }

    void logSend(const Message &m, const snd_seq_addr_t &to, int result) {
        if (m.kind == Message::Controller)
            debugLog.line("send CC#%d = %d ch %d to %d:%d -> %d", m.number, m.value, m.channel + 1,
                     to.client, to.port, result);
        else
            debugLog.line("send PC %d ch %d to %d:%d -> %d", m.value, m.channel + 1, to.client,
                     to.port, result);
    }
#else
    void dumpClient(snd_seq_client_info_t *, int) {}
    void logSend(const Message &, const snd_seq_addr_t &, int) {}
#endif

#ifdef PACMIDI_DEBUG_LOG
    DebugLog<512> debugLog {"/run/media/mmcblk0p1/pacmidi.log"};
#endif
    snd_seq_t *seq = nullptr;
    int port = -1;
    int queue = -1;
    // Choice index per parameter. Written by the host thread (setState) and the audio thread
    // (process), hence atomic.
    std::atomic<int> value[kParamCount] = {kDefaults[0], kDefaults[1], kDefaults[2], kDefaults[3],
                                           kDefaults[4], kDefaults[5], kDefaults[6], kDefaults[7],
                                           kDefaults[8], kDefaults[9], kDefaults[10],
                                           kDefaults[11]};
    // Per channel; never touched by the audio thread. Written by setParamNormalized, setState and
    // setActive and read by ChannelParameter::toString: all of them the host's one control
    // thread, so there is no lock. Other instances meet only through the file, which is locked.
    Device devices[16];
    bool loadPending = false;  // the file was not there when last looked for (card not mounted?)
    // Edits are made on the control thread and written by the writer thread (flushNow()). Under
    // editMutex: dirty (channels whose edits are not in the file yet), editCount (edits per
    // channel, to see if one came in during a write), saveWait, and every change of `devices`.
    std::mutex editMutex;
    std::mutex writeMutex;  // one write at a time
    unsigned dirty = 0;
    unsigned long long editCount[16] = {};
    unsigned editedFields[16] = {};  // per channel: what was edited since its last write
#ifdef PACMIDI_DEBUG_LOG
    int lastFailure = 0;  // under editMutex
#endif
    Debounce saveWait;
    std::atomic<long long> settleUntilMs {0};  // see setState()
    // Their settings again, for the audio thread, in the order of kDeviceParams; -1 if not saved.
    std::atomic<int> saved[16][kDeviceSettings];
    std::atomic<int> padsWritten {-1};  // padsNow() of the pad file
    std::atomic<bool> refreshLast {false};  // set by setState, taken by process
    Target lastSent {};  // what Last PC shows; audio thread only
    int lastPerBank = 0;  // 0 until a note has been sent
    Pacer pacer;  // audio thread only (and setActive, which the host does not overlap with it)
    // Cached ALSA destinations for DIN (0) and USB (1), found outside the audio path.
    snd_seq_addr_t dest[2] {};
    bool destOk[2] = {false, false};
    long retryIn[2] = {0, 0};  // samples until a missing output is searched for again
    Poller padWriter;  // last, so that it stops before what it reads goes
};

} // namespace pacmidi

BEGIN_FACTORY_DEF(pacmidi::kVendor, "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(pacmidi::kClassId), PClassInfo::kManyInstances,
           kVstAudioEffectClass, pacmidi::kName, 0, PlugType::kInstrument, LAB_PLUGIN_VERSION,
           kVstVersionString, pacmidi::Plugin::createInstance)
END_FACTORY
