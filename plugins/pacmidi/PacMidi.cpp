// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Pac-Midi: each incoming note sends Bank Select + Program Change to external gear.
// Note number = program. The Bank knob sets the bank; velocity is ignored. With Patches/Bank
// below 128, the notes run on through the banks instead (see targetFor()). Channels can be given
// device names in pacmidi-devices.txt on the SD card.
#include "PacMidiMap.h"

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
#include <cstdio>
#include <cstring>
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

// Optional, written by the user: a line "channel=name" for each device (#1).
constexpr const char *kDevicesPath = "/run/media/mmcblk0p1/pacmidi-devices.txt";

// Last PC: "-", then a number up to 16383. It makes its text when asked, rather than holding a
// list of 16385 strings.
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

class Plugin : public SingleComponentEffect {
public:
    static FUnknown *createInstance(void *) { return static_cast<IAudioProcessor *>(new Plugin); }

    tresult PLUGIN_API initialize(FUnknown *context) override {
        tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
        addEventInput(STR16("Notes"), 16);
        addParameter(channels());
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
        // The second page of knobs (#11). Last PC only shows what was sent, but is not marked
        // read-only, or Maschine+ would leave it off; process() puts it back if it is turned.
        parameters.addParameter(new NumberReadout(STR16("Last PC"), kLast));
        auto *numbering = new StringListParameter(STR16("Numbering"), kNumbering);
        appendText(numbering, "Program");
        appendText(numbering, "Global");
        addParameter(numbering);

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

    // Not on the audio thread: look the outputs up again, e.g. after a device was plugged in.
    tresult PLUGIN_API setActive(TBool state) override {
        if (state && seq) resolveAll();
        pacer.forget();  // the synth may have changed patch since: send the next one
        return SingleComponentEffect::setActive(state);
    }

    tresult PLUGIN_API terminate() override {
        if (seq) {
            if (queue >= 0) snd_seq_free_queue(seq, queue);
            snd_seq_close(seq);
        }
        seq = nullptr;
        port = -1;
        queue = -1;
        for (bool &ok : destOk) ok = false;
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
            setParamNormalized(id, normal(value[id].load(std::memory_order_relaxed), kChoices[id]));
        }
        refreshLast.store(true, std::memory_order_release);  // Numbering may have changed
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
                if ((id == kLast || id == kNumbering) &&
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

    // Puts the last note's number, as Numbering has it, into Last PC and tells the host.
    void showLast(ProcessData &data, int32 offset) {
        const bool global = value[kNumbering].load(std::memory_order_relaxed) == 1;
        value[kLast].store(lastShown(lastSent, lastPerBank, global), std::memory_order_relaxed);
        report(data, offset);
    }

    // The Channel knob: 1..16, each with its device's name if the file on the SD card has one.
    // Read once, when the plug-in is loaded, and never on the audio thread.
    static StringListParameter *channels() {
        std::string names[16];
        if (FILE *f = fopen(kDevicesPath, "r")) {
            readDeviceNames(f, names);
            fclose(f);
        }
        auto *p = new StringListParameter(STR16("Channel"), kChannel);
        for (int i = 0; i < 16; ++i) {
            const std::string number = std::to_string(i + 1);
            appendText(p, (names[i].empty() ? number : number + " " + names[i]).c_str());
        }
        return p;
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
    void dumpClient(snd_seq_client_info_t *client, int id) {
        FILE *f = fopen("/run/media/mmcblk0p1/pacmidi.log", "a");
        if (!f) return;
        snd_seq_port_info_t *info;
        snd_seq_port_info_alloca(&info);
        fprintf(f, "client %d \"%s\" type %d\n", id, snd_seq_client_info_get_name(client),
                snd_seq_client_info_get_type(client));
        snd_seq_port_info_set_client(info, id);
        snd_seq_port_info_set_port(info, -1);
        while (snd_seq_query_next_port(seq, info) >= 0)
            fprintf(f, "  port %d \"%s\" cap 0x%x\n", snd_seq_port_info_get_port(info),
                    snd_seq_port_info_get_name(info), snd_seq_port_info_get_capability(info));
        fclose(f);
    }

    void logSend(const Message &m, const snd_seq_addr_t &to, int result) {
        FILE *f = fopen("/run/media/mmcblk0p1/pacmidi.log", "a");
        if (!f) return;
        if (m.kind == Message::Controller)
            fprintf(f, "send CC#%d = %d ch %d to %d:%d -> %d\n", m.number, m.value, m.channel + 1,
                    to.client, to.port, result);
        else
            fprintf(f, "send PC %d ch %d to %d:%d -> %d\n", m.value, m.channel + 1, to.client,
                    to.port, result);
        fclose(f);
    }
#else
    void dumpClient(snd_seq_client_info_t *, int) {}
    void logSend(const Message &, const snd_seq_addr_t &, int) {}
#endif

    snd_seq_t *seq = nullptr;
    int port = -1;
    int queue = -1;
    // Choice index per parameter. Written by the host thread (setState) and the audio thread
    // (process), hence atomic.
    std::atomic<int> value[kParamCount] = {kDefaults[0], kDefaults[1], kDefaults[2], kDefaults[3],
                                           kDefaults[4], kDefaults[5], kDefaults[6], kDefaults[7],
                                           kDefaults[8], kDefaults[9]};
    std::atomic<bool> refreshLast {false};  // set by setState, taken by process
    Target lastSent {};  // what Last PC shows; audio thread only
    int lastPerBank = 0;  // 0 until a note has been sent
    Pacer pacer;  // audio thread only (and setActive, which the host does not overlap with it)
    // Cached ALSA destinations for DIN (0) and USB (1), found outside the audio path.
    snd_seq_addr_t dest[2] {};
    bool destOk[2] = {false, false};
    long retryIn[2] = {0, 0};  // samples until a missing output is searched for again
};

} // namespace pacmidi

BEGIN_FACTORY_DEF(pacmidi::kVendor, "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(pacmidi::kClassId), PClassInfo::kManyInstances,
           kVstAudioEffectClass, pacmidi::kName, 0, PlugType::kInstrument, LAB_PLUGIN_VERSION,
           kVstVersionString, pacmidi::Plugin::createInstance)
END_FACTORY
