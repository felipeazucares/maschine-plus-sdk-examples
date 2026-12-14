// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// vst3render: renders a chain of VST3 plug-ins offline into a WAV file. For measurements and CPU
// benchmarks, on the build machine or on the device.
//
//   vst3render --out out.wav [--rate 48000] [--seconds 4] [--block 256] [--in input.wav]
//              [--mono-in] [--note-ids] [--bench] [--show-params]
//              --plugin A.vst3 [--preset file] [--params "id=value[@time],..."]
//                              [--notes "pitch:start:length:velocity,..."]
//                              [--pressure "pitch:time:value,..."] [--state-out file]
//              [--plugin B.vst3 ...]
//
// Each --plugin starts a stage, and the options after it apply to that stage. The first stage
// takes --in, or silence. Each later stage takes the output of the stage before it.
//
//   --preset     loads a preset before the first block: a .vstpreset file, or a file that holds
//                only the component state. --params of the same stage apply after it.
//   --params     normalized parameter values. Without @time a value is set before the first
//                block. With @time it changes at that time, in seconds.
//   --notes      times in seconds, velocity 0 to 1.
//   --pressure   polyphonic pressure, 0 to 1, for a note that sounds at that time.
//   --state-out  saves the plug-in's component state after the render: the bytes that a preset
//                of it holds.
//   --mono-in    gives the first plug-in a mono input bus, fed with the left channel of the
//                input. The plug-in must accept mono in, stereo out.
//   --note-ids   sends each note with its own VST3 note ID. Without it the ID is -1, and the
//                plug-in must match a note-off by pitch.
//   --show-params  prints each parameter of each stage as the plug-in displays it, after --preset
//                and before --params. Shows what a preset sets.
//   --bench      prints the CPU time spent in process(), as a share of the rendered duration.
//
// Stereo, 32-bit float in and out. The exit status is 2 if the output has a NaN or infinity.

#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/hosting/processdata.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

struct Note
{
    int16 pitch;
    double start, length;
    float velocity;
    int32 id;
};

struct Pressure
{
    int16 pitch;
    double time;
    float value;
};

struct ParamPoint
{
    ParamID id;
    double value;
    double time;   // negative: before the first block
};

struct Stage
{
    std::string path, stateOut, preset;
    std::vector<ParamPoint> params;
    std::vector<Note> notes;
    std::vector<Pressure> pressures;

    VST3::Hosting::Module::Ptr module;
    IPtr<PlugProvider> provider;
    IPtr<IComponent> component;
    IPtr<IAudioProcessor> processor;
    IPtr<IEditController> controller;
    int32 numInputs = 0;
    int32 inputChannels = 2;
};

[[noreturn]] void fail(const std::string &message)
{
    fprintf(stderr, "vst3render: %s\n", message.c_str());
    exit(1);
}

std::vector<std::string> split(const std::string &text, char separator)
{
    std::vector<std::string> parts;
    std::stringstream stream(text);
    for (std::string part; std::getline(stream, part, separator);)
        if (!part.empty())
            parts.push_back(part);
    return parts;
}

// Interleaved stereo frames from a WAV file: 16-bit PCM or 32-bit float, mono or stereo.
std::vector<float> readWav(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.size() < 12 || memcmp(data.data(), "RIFF", 4) || memcmp(data.data() + 8, "WAVE", 4))
        fail(path + ": not a WAV file");
    uint16_t format = 0, channels = 0, bits = 0;
    std::vector<float> frames;
    for (size_t i = 12; i + 8 <= data.size();) {
        uint32_t size;
        memcpy(&size, data.data() + i + 4, 4);
        const char *body = data.data() + i + 8;
        if (!memcmp(data.data() + i, "fmt ", 4)) {
            memcpy(&format, body, 2);
            memcpy(&channels, body + 2, 2);
            memcpy(&bits, body + 14, 2);
            if (format == 0xFFFE)   // WAVE_FORMAT_EXTENSIBLE: the format is in the sub-format field
                memcpy(&format, body + 24, 2);
        } else if (!memcmp(data.data() + i, "data", 4)) {
            const bool isFloat = format == 3 && bits == 32;
            if (channels == 0 || !(isFloat || (format == 1 && bits == 16)))
                fail(path + ": only 16-bit PCM and 32-bit float WAV files");
            size = std::min<uint32_t>(size, static_cast<uint32_t>(data.size() - i - 8));
            const size_t bytes = bits / 8, count = size / bytes / channels;
            for (size_t f = 0; f < count; ++f)
                for (int c = 0; c < 2; ++c) {
                    const char *sample = body + (f * channels + std::min<int>(c, channels - 1)) * bytes;
                    if (isFloat) {
                        float v;
                        memcpy(&v, sample, 4);
                        frames.push_back(v);
                    } else {
                        int16_t v;
                        memcpy(&v, sample, 2);
                        frames.push_back(v / 32768.f);
                    }
                }
        }
        i += 8 + size + (size & 1);
    }
    return frames;
}

void writeWav(const std::string &path, const std::vector<float> &frames, int rate)
{
    std::ofstream file(path, std::ios::binary);
    if (!file)
        fail(path + ": cannot write");
    auto put = [&](uint32_t value, int bytes) { file.write(reinterpret_cast<const char *>(&value), bytes); };
    const uint32_t size = static_cast<uint32_t>(frames.size() * 4);
    file.write("RIFF", 4), put(36 + size, 4), file.write("WAVEfmt ", 8), put(16, 4);
    put(3, 2), put(2, 2), put(rate, 4), put(rate * 8, 4), put(8, 2), put(32, 2);
    file.write("data", 4), put(size, 4);
    file.write(reinterpret_cast<const char *>(frames.data()), size);
}

template <typename T>
T readField(const std::vector<char> &data, size_t offset, const std::string &path)
{
    T value;
    if (offset + sizeof(T) > data.size())
        fail(path + ": the file ends early");
    memcpy(&value, data.data() + offset, sizeof(T));
    return value;
}

// Returns the component state in a preset file. A .vstpreset file holds the class ID of its
// plug-in and, as the chunk 'Comp', the component state. The content of any other file counts as
// the component state. `classId` is the class ID of the plug-in for the state, as
// 32 hex digits: a preset of another plug-in is an error.
std::vector<char> presetState(const std::string &path, const std::string &classId)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        fail(path + ": cannot read");
    std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    if (data.size() >= 4 && !memcmp(data.data(), "VST3", 4)) {
        constexpr size_t kClassIdOffset = 8, kClassIdSize = 32, kListOffset = 40;
        if (data.size() < kListOffset + 8)
            fail(path + ": the file ends early");
        std::string id(data.data() + kClassIdOffset, kClassIdSize);
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return std::toupper(c); });
        if (id != classId)
            fail(path + ": a preset of the plug-in " + id + ", not of " + classId);
        const size_t list = static_cast<size_t>(readField<int64_t>(data, kListOffset, path));
        if (list + 8 > data.size() || memcmp(data.data() + list, "List", 4))
            fail(path + ": no chunk list");
        const int32_t count = readField<int32_t>(data, list + 4, path);
        for (int32_t c = 0; c < count; ++c) {
            const size_t entry = list + 8 + static_cast<size_t>(c) * 20;
            const int64_t offset = readField<int64_t>(data, entry + 4, path);
            const int64_t size = readField<int64_t>(data, entry + 12, path);
            if (memcmp(data.data() + entry, "Comp", 4))
                continue;
            if (offset < 0 || size < 0 || static_cast<uint64_t>(offset) + static_cast<uint64_t>(size) > data.size())
                fail(path + ": the component state is outside the file");
            return std::vector<char>(data.begin() + offset, data.begin() + offset + size);
        }
        fail(path + ": no component state");
    }
    return data;
}

void showParams(const Stage &stage)
{
    if (!stage.controller)
        return;
    printf("%s\n", stage.path.c_str());
    auto ascii = [](const TChar *text) {
        std::string result;
        for (; *text; ++text)
            result += *text < 128 ? static_cast<char>(*text) : '?';
        return result;
    };
    for (int32 i = 0; i < stage.controller->getParameterCount(); ++i) {
        ParameterInfo info{};
        if (stage.controller->getParameterInfo(i, info) != kResultOk)
            continue;
        const ParamValue value = stage.controller->getParamNormalized(info.id);
        String128 display{};
        stage.controller->getParamStringByValue(info.id, value, display);
        printf("  %u %s = %s (%.6f)\n", static_cast<unsigned>(info.id), ascii(info.title).c_str(),
               ascii(display).c_str(), value);
    }
}

void load(Stage &stage, double rate, int32 block)
{
    std::string error;
    stage.module = VST3::Hosting::Module::create(stage.path, error);
    if (!stage.module)
        fail(stage.path + ": " + error);
    auto factory = stage.module->getFactory();
    std::string classId;
    for (auto &info : factory.classInfos())
        if (info.category() == kVstAudioEffectClass) {
            stage.provider = owned(new PlugProvider(factory, info, true));
            classId = info.ID().toString();
            break;
        }
    if (!stage.provider || !stage.provider->initialize())
        fail(stage.path + ": no audio module class");
    stage.component = stage.provider->getComponentPtr();
    stage.controller = stage.provider->getControllerPtr();
    stage.processor = FUnknownPtr<IAudioProcessor>(stage.component);
    if (!stage.processor)
        fail(stage.path + ": not an audio processor");

    if (!stage.preset.empty()) {
        std::vector<char> state = presetState(stage.preset, classId);
        MemoryStream stream(state.data(), static_cast<TSize>(state.size()));
        if (stage.component->setState(&stream) != kResultOk)
            fail(stage.preset + ": the plug-in refuses the state");
        // A controller in a separate object gets the component state from the host.
        int64 start = 0;
        stream.seek(0, IBStream::kIBSeekSet, &start);
        if (stage.controller)
            stage.controller->setComponentState(&stream);
    }

    stage.numInputs = stage.component->getBusCount(kAudio, kInput);
    SpeakerArrangement stereo = SpeakerArr::kStereo, outputs[1] = {stereo};
    SpeakerArrangement inputs[1] = {stage.inputChannels == 1 ? SpeakerArr::kMono : stereo};
    const tresult arranged = stage.processor->setBusArrangements(inputs, std::min(stage.numInputs, 1), outputs, 1);
    if (stage.inputChannels == 1 && (stage.numInputs < 1 || arranged != kResultTrue))
        fail(stage.path + ": does not accept a mono input with a stereo output");
    for (int32 b = 0; b < stage.component->getBusCount(kAudio, kOutput); ++b)
        stage.component->activateBus(kAudio, kOutput, b, b == 0);
    for (int32 b = 0; b < stage.numInputs; ++b)
        stage.component->activateBus(kAudio, kInput, b, b == 0);
    for (int32 b = 0; b < stage.component->getBusCount(kEvent, kInput); ++b)
        stage.component->activateBus(kEvent, kInput, b, true);

    ProcessSetup setup{kOffline, kSample32, block, rate};
    if (stage.processor->setupProcessing(setup) != kResultOk)
        fail(stage.path + ": setupProcessing failed");
    if (stage.component->setActive(true) != kResultOk)
        fail(stage.path + ": setActive failed");
    stage.processor->setProcessing(true);
}

// CPU time of this thread. Unlike the wall clock it leaves out the time during which the
// scheduler ran something else, which on a device that also runs its own software is most of
// the noise.
double threadSeconds()
{
    timespec time{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
    return static_cast<double>(time.tv_sec) + 1e-9 * static_cast<double>(time.tv_nsec);
}

} // namespace

int main(int argc, char **argv)
{
    std::string out, in;
    double rate = 48000, seconds = 4;
    int32 block = 256;
    bool noteIds = false, bench = false, monoIn = false, show = false;
    std::vector<Stage> stages;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--note-ids") {
            noteIds = true;
            continue;
        }
        if (option == "--mono-in") {
            monoIn = true;
            continue;
        }
        if (option == "--bench") {
            bench = true;
            continue;
        }
        if (option == "--show-params") {
            show = true;
            continue;
        }
        if (i + 1 >= argc)
            fail("missing value for " + option);
        const std::string value = argv[++i];
        if (option == "--out")
            out = value;
        else if (option == "--in")
            in = value;
        else if (option == "--rate")
            rate = std::stod(value);
        else if (option == "--seconds")
            seconds = std::stod(value);
        else if (option == "--block")
            block = std::stoi(value);
        else if (option == "--plugin")
            stages.push_back(Stage{value});
        else if (stages.empty())
            fail(option + " before --plugin");
        else if (option == "--preset")
            stages.back().preset = value;
        else if (option == "--params")
            for (auto &entry : split(value, ',')) {
                const auto timed = split(entry, '@');
                const auto parts = split(timed[0], '=');
                if (parts.size() != 2 || timed.size() > 2)
                    fail("--params: id=value[@time] expected, got " + entry);
                stages.back().params.push_back({static_cast<ParamID>(std::stoul(parts[0])), std::stod(parts[1]),
                                                timed.size() == 2 ? std::stod(timed[1]) : -1.0});
            }
        else if (option == "--notes")
            for (auto &note : split(value, ',')) {
                const auto parts = split(note, ':');
                if (parts.size() != 4)
                    fail("--notes: pitch:start:length:velocity expected, got " + note);
                stages.back().notes.push_back({static_cast<int16>(std::stoi(parts[0])), std::stod(parts[1]),
                                               std::stod(parts[2]), std::stof(parts[3]),
                                               static_cast<int32>(stages.back().notes.size()) + 1});
            }
        else if (option == "--pressure")
            for (auto &entry : split(value, ',')) {
                const auto parts = split(entry, ':');
                if (parts.size() != 3)
                    fail("--pressure: pitch:time:value expected, got " + entry);
                stages.back().pressures.push_back(
                    {static_cast<int16>(std::stoi(parts[0])), std::stod(parts[1]), std::stof(parts[2])});
            }
        else if (option == "--state-out")
            stages.back().stateOut = value;
        else
            fail("unknown option " + option);
    }
    if (out.empty() || stages.empty() || block < 1 || rate <= 0)
        fail("usage: vst3render --out out.wav [--rate R] [--seconds S] [--block N] [--in in.wav] [--mono-in] "
             "[--note-ids] [--bench] [--show-params] --plugin A.vst3 [--preset file] [--params ...] [--notes ...] "
             "[--pressure ...] [--state-out file] "
             "[--plugin B.vst3 ...]");

    HostApplication host;
    PluginContextFactory::instance().setPluginContext(&host);
    if (monoIn)
        stages.front().inputChannels = 1;
    for (Stage &stage : stages) {
        load(stage, rate, block);
        if (show)
            showParams(stage);
    }

    const int64_t total = static_cast<int64_t>(seconds * rate);
    const std::vector<float> input = in.empty() ? std::vector<float>() : readWav(in);
    std::vector<float> output;
    output.reserve(static_cast<size_t>(total) * 2);
    std::vector<float> inLeft(block), inRight(block), outLeft(block), outRight(block);
    double processSeconds = 0, worstBlockSeconds = 0;

    for (int64_t position = 0; position < total; position += block) {
        const int32 frames = static_cast<int32>(std::min<int64_t>(block, total - position));
        for (int32 f = 0; f < frames; ++f) {
            const size_t i = static_cast<size_t>(position + f) * 2;
            inLeft[f] = i + 1 < input.size() ? input[i] : 0.f;
            inRight[f] = i + 1 < input.size() ? input[i + 1] : 0.f;
        }
        // An event's offset in this block, or -1 if its time is in another block.
        auto offsetOf = [&](double time) {
            const int64_t offset = static_cast<int64_t>(time * rate) - position;
            return offset >= 0 && offset < frames ? static_cast<int32>(offset) : -1;
        };

        for (Stage &stage : stages) {
            std::fill(outLeft.begin(), outLeft.end(), 0.f);
            std::fill(outRight.begin(), outRight.end(), 0.f);
            float *inChannels[2] = {inLeft.data(), inRight.data()};
            float *outChannels[2] = {outLeft.data(), outRight.data()};
            AudioBusBuffers inBus, outBus;
            inBus.numChannels = stage.inputChannels, inBus.channelBuffers32 = inChannels;
            outBus.numChannels = 2, outBus.channelBuffers32 = outChannels;

            ParameterChanges changes;
            for (const ParamPoint &point : stage.params) {
                const int32 offset = point.time < 0 ? (position == 0 ? 0 : -1) : offsetOf(point.time);
                if (offset < 0)
                    continue;
                int32 index;
                if (IParamValueQueue *queue = changes.addParameterData(point.id, index))
                    queue->addPoint(offset, point.value, index);
                if (stage.controller)
                    stage.controller->setParamNormalized(point.id, point.value);
            }

            // A plug-in expects the events of a block in the order of their offsets.
            std::vector<Event> blockEvents;
            for (const Note &note : stage.notes) {
                Event event{};
                const int32 id = noteIds ? note.id : -1;
                if (const int32 on = offsetOf(note.start); on >= 0) {
                    event.type = Event::kNoteOnEvent;
                    event.sampleOffset = on;
                    event.noteOn = {0, note.pitch, 0.f, note.velocity, 0, id};
                    blockEvents.push_back(event);
                }
                if (const int32 off = offsetOf(note.start + note.length); off >= 0) {
                    event.type = Event::kNoteOffEvent;
                    event.sampleOffset = off;
                    event.noteOff = {0, note.pitch, 0.f, id, 0.f};
                    blockEvents.push_back(event);
                }
            }
            for (const Pressure &pressure : stage.pressures)
                if (const int32 at = offsetOf(pressure.time); at >= 0) {
                    Event event{};
                    event.type = Event::kPolyPressureEvent;
                    event.sampleOffset = at;
                    event.polyPressure = {0, pressure.pitch, pressure.value, -1};
                    blockEvents.push_back(event);
                }
            std::stable_sort(blockEvents.begin(), blockEvents.end(),
                             [](const Event &a, const Event &b) { return a.sampleOffset < b.sampleOffset; });
            EventList events(static_cast<int32>(blockEvents.size()) + 1);
            for (Event &event : blockEvents)
                events.addEvent(event);

            ProcessData data;
            data.processMode = kOffline;
            data.symbolicSampleSize = kSample32;
            data.numSamples = frames;
            data.numInputs = stage.numInputs > 0 ? 1 : 0;
            data.inputs = stage.numInputs > 0 ? &inBus : nullptr;
            data.numOutputs = 1;
            data.outputs = &outBus;
            data.inputParameterChanges = &changes;
            data.inputEvents = &events;
            const double before = threadSeconds();
            if (stage.processor->process(data) != kResultOk)
                fail(stage.path + ": process failed");
            const double elapsed = threadSeconds() - before;
            processSeconds += elapsed;
            worstBlockSeconds = std::max(worstBlockSeconds, elapsed);
            std::copy(outLeft.begin(), outLeft.begin() + frames, inLeft.begin());
            std::copy(outRight.begin(), outRight.begin() + frames, inRight.begin());
        }
        for (int32 f = 0; f < frames; ++f) {
            output.push_back(inLeft[f]);
            output.push_back(inRight[f]);
        }
    }

    for (Stage &stage : stages) {
        if (!stage.stateOut.empty()) {
            MemoryStream stream;
            if (stage.component->getState(&stream) != kResultOk)
                fail(stage.path + ": getState failed");
            std::ofstream(stage.stateOut, std::ios::binary).write(stream.getData(), stream.getSize());
        }
        stage.processor->setProcessing(false);
        stage.component->setActive(false);
    }

    float peak = 0;
    bool finite = true;
    for (float sample : output) {
        peak = std::max(peak, std::fabs(sample));
        finite = finite && std::isfinite(sample);
    }
    writeWav(out, output, static_cast<int>(rate));
    const double duration = static_cast<double>(total) / rate;
    printf("%s: %.2f s, peak %.1f dBFS%s\n", out.c_str(), duration, 20 * std::log10(peak + 1e-12),
           finite ? "" : ", NOT FINITE");
    if (bench)
        printf("process(): %.3f s of CPU time for %.2f s of audio = %.2f %% of one core; the slowest block of "
               "%d frames took %.0f us of its %.0f us\n",
               processSeconds, duration, 100 * processSeconds / duration, block, 1e6 * worstBlockSeconds,
               1e6 * block / rate);
    return finite ? 0 : 2;
}
