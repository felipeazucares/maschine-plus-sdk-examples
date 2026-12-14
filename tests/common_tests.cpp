// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

// Tests of the common code. No test framework: each CHECK that fails prints its line, and the
// exit status is the number of failures.

#include "dsp/Allpass.h"
#include "dsp/DelayLine.h"
#include "dsp/Envelope.h"
#include "dsp/EnvelopeFollower.h"
#include "dsp/Halfband.h"
#include "dsp/LadderFilter.h"
#include "dsp/Random.h"
#include "dsp/Saw.h"
#include "dsp/SlowRandom.h"
#include "vst/ParamTable.h"
#include "vst/State.h"

#include "pluginterfaces/base/fstrdefs.h"
#include "public.sdk/source/common/memorystream.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int failures = 0;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (false)

using namespace lab;

std::string format(const vst::ParamSpec &spec, double plain)
{
    char text[32];
    vst::formatValue(spec, vst::toNormalized(spec, plain), text, sizeof(text));
    return text;
}

void testParamTable()
{
    using vst::Display;
    using vst::Scale;
    const vst::ParamSpec percent = {STR16("P"), STR16("P"), STR16("%"), Scale::Linear, Display::Percent, 0, 1, 0.5};
    const vst::ParamSpec hertz = {STR16("F"), STR16("F"), STR16(""), Scale::Exponential, Display::Frequency,
                                  20, 20000, 1000};
    const vst::ParamSpec time = {STR16("T"), STR16("T"), STR16(""), Scale::Exponential, Display::Time, 0.001, 5, 0.1};
    const vst::ParamSpec gain = {STR16("G"), STR16("G"), STR16("dB"), Scale::Squared, Display::Decibels, 0, 1, 0.5};

    CHECK(format(percent, 0.35) == "35 %");
    CHECK(format(hertz, 250) == "250 Hz");
    CHECK(format(hertz, 1200) == "1.2 kHz");
    // The boundary between the two units must not print "1000 Hz".
    CHECK(format(hertz, 999.7) == "1.0 kHz");
    const vst::ParamSpec millis = {STR16("M"), STR16("M"), STR16("ms"), Scale::Exponential, Display::Milliseconds,
                                   20, 2000, 320};
    CHECK(format(millis, 320) == "320 ms");
    CHECK(format(millis, 2000) == "2000 ms");
    CHECK(format(time, 0.0012) == "1.2 ms");
    CHECK(format(time, 0.012) == "12 ms");
    CHECK(format(time, 0.9996) == "1.00 s");
    CHECK(format(time, 1.2) == "1.20 s");
    CHECK(format(gain, 0.5) == "-6.0 dB");
    CHECK(format(gain, 0.0) == "-inf dB");

    // Each scale must invert exactly, or a state would change a little on each save.
    for (const vst::ParamSpec *spec : {&percent, &hertz, &time, &gain})
        for (double v = 0.0; v <= 1.0; v += 0.125)
            CHECK(std::fabs(vst::toNormalized(*spec, vst::toPlain(*spec, v)) - v) < 1e-12);

    double v = 0;
    CHECK(vst::parseValue(hertz, "1.2 kHz", v) && std::fabs(vst::toPlain(hertz, v) - 1200) < 1e-6);
    CHECK(vst::parseValue(hertz, "350", v) && std::fabs(vst::toPlain(hertz, v) - 350) < 1e-6);
    CHECK(vst::parseValue(time, "12ms", v) && std::fabs(vst::toPlain(time, v) - 0.012) < 1e-9);
    CHECK(vst::parseValue(time, "1.5 s", v) && std::fabs(vst::toPlain(time, v) - 1.5) < 1e-9);
    CHECK(vst::parseValue(gain, "-inf dB", v) && v == 0.0);
    CHECK(vst::parseValue(percent, "35 %", v) && std::fabs(v - 0.35) < 1e-12);
    CHECK(!vst::parseValue(percent, "loud", v));
}

void testState()
{
    using Steinberg::MemoryStream;
    constexpr uint32_t magic = vst::stateMagic('T', 'E', 'S', 'T');
    const double written[3] = {0.25, 0.5, 1.0};

    MemoryStream stream;
    CHECK(vst::writeState(&stream, magic, 3, written));
    CHECK(stream.getSize() == 12 + 3 * 12);
    CHECK(memcmp(stream.getData(), "TEST", 4) == 0);

    uint32_t version = 0;
    double values[3] = {};
    stream.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
    CHECK(vst::readState(&stream, magic, version, values));
    CHECK(version == 3 && values[0] == 0.25 && values[1] == 0.5 && values[2] == 1.0);

    // A reader with fewer parameters skips the IDs it does not know. A reader with more keeps
    // its defaults for the IDs that the state does not have.
    double fewer[2] = {};
    stream.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
    CHECK(vst::readState(&stream, magic, version, fewer) && fewer[1] == 0.5);
    double more[4] = {0.1, 0.1, 0.1, 0.1};
    stream.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
    CHECK(vst::readState(&stream, magic, version, more) && more[2] == 1.0 && more[3] == 0.1);

    stream.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
    CHECK(!vst::readState(&stream, vst::stateMagic('O', 'T', 'H', 'R'), version, values));

    MemoryStream truncated(stream.getData(), 30);
    CHECK(!vst::readState(&truncated, magic, version, values));
    MemoryStream empty;
    CHECK(!vst::readState(&empty, magic, version, values));
}

void testSaw()
{
    dsp::Saw saw;
    saw.reset(0.f);
    double sum = 0, peak = 0;
    const int count = 96000;
    for (int i = 0; i < count; ++i) {
        const float y = saw.next(1000.37f / 96000.f);
        sum += y;
        peak = std::max(peak, static_cast<double>(std::fabs(y)));
    }
    CHECK(std::fabs(sum / count) < 1e-3);
    CHECK(peak > 0.9 && peak < 1.1);
}

void testLadder()
{
    // The worst case for stability: the highest cutoff, the feedback past self-oscillation, and
    // an input far above the level a plug-in sends.
    dsp::LadderFilter<float> filter;
    dsp::Random random;
    const dsp::LadderCoefs harsh = dsp::LadderCoefs::make(20000.f, 88200.f, 4.5f);
    float peak = 0;
    for (int i = 0; i < 200000; ++i)
        peak = std::max(peak, std::fabs(filter.process(10.f * random.bipolar(), harsh)));
    CHECK(std::isfinite(peak) && peak < 2.f);

    // The passband gain is 1 / (1 + k), for a signal small enough to stay linear.
    filter.reset();
    const dsp::LadderCoefs coefs = dsp::LadderCoefs::make(1000.f, 96000.f, 2.f);
    float y = 0;
    for (int i = 0; i < 96000; ++i)
        y = filter.process(0.01f, coefs);
    CHECK(std::fabs(y - 0.01f / 3.f) < 1e-5f);

    // The Float4 filter is four float filters.
    dsp::LadderFilter<dsp::Float4> wide;
    filter.reset();
    random = dsp::Random();
    bool same = true;
    for (int i = 0; i < 1000; ++i) {
        const float x = random.bipolar();
        const dsp::Float4 out = wide.process(dsp::Float4{x, -x, 0.f, 0.f}, coefs);
        const float expected = filter.process(x, coefs);
        same = same && std::fabs(out[0] - expected) < 1e-6f && std::fabs(out[1] + expected) < 1e-6f && out[2] == 0.f;
    }
    CHECK(same);
}

void testAdsr()
{
    const float rate = 48000.f;
    dsp::Adsr::Coefs coefs;
    coefs.attack = dsp::Adsr::attackCoef(0.1f, rate);
    coefs.decay = dsp::Adsr::fallCoef(0.2f, rate);
    coefs.release = dsp::Adsr::fallCoef(0.5f, rate);
    coefs.sustain = 0.5f;

    dsp::Adsr envelope;
    CHECK(envelope.idle());
    envelope.gateOn();
    int attackSamples = 0;
    while (envelope.next(coefs) < 1.f && attackSamples < 100000)
        ++attackSamples;
    CHECK(std::fabs(attackSamples / rate - 0.1f) < 0.002f);

    for (int i = 0; i < 48000; ++i)
        envelope.next(coefs);
    CHECK(std::fabs(envelope.level() - 0.5f) < 1e-3f);

    envelope.gateOff();
    for (int i = 0; i < 24000; ++i)
        envelope.next(coefs);
    CHECK(std::fabs(20.f * std::log10(envelope.level() / 0.5f) + 60.f) < 0.5f);
    for (int i = 0; i < 24000; ++i)
        envelope.next(coefs);
    CHECK(envelope.idle() && envelope.level() == 0.f);
}

// The gain of the decimator for a sine at `frequency`, a fraction of the input rate.
double decimatorGain(double frequency)
{
    dsp::HalfbandDecimator decimator;
    double peak = 0;
    for (int i = 0; i < 4000; ++i) {
        const float a = static_cast<float>(std::sin(2 * M_PI * frequency * (2 * i)));
        const float b = static_cast<float>(std::sin(2 * M_PI * frequency * (2 * i + 1)));
        const float y = decimator.process(a, b);
        if (i > 200)
            peak = std::max(peak, static_cast<double>(std::fabs(y)));
    }
    return peak;
}

void testHalfband()
{
    CHECK(std::fabs(decimatorGain(0.0513) - 1.0) < 1e-3);
    CHECK(std::fabs(decimatorGain(0.2017) - 1.0) < 1e-3);
    CHECK(decimatorGain(0.3) < 1e-4);
    CHECK(decimatorGain(0.45) < 1e-4);
}

void testDelayLine()
{
    dsp::DelayLine line;
    line.prepare(100);
    // A slow sine, read at a fractional delay, must match the sine at that delay.
    double worst = 0;
    for (int i = 0; i < 2000; ++i) {
        line.write(static_cast<float>(std::sin(0.05 * i)));
        if (i > 200) {
            worst = std::max(worst, std::fabs(line.read(1.f) - std::sin(0.05 * (i - 1))));
            worst = std::max(worst, std::fabs(line.read(37.25f) - std::sin(0.05 * (i - 37.25))));
            worst = std::max(worst, std::fabs(line.read(100.f) - std::sin(0.05 * (i - 100))));
        }
    }
    CHECK(worst < 1e-4);

    // A whole delay returns the stored sample itself, so a delay effect can repeat its input
    // exactly.
    CHECK(line.read(37.f) == line.at(37));
    CHECK(line.read(37, 0.25f) == line.read(37.25f));
}

void testAllpass()
{
    // The energy of the impulse response is the energy of the impulse, and the response starts
    // with -g and has 1 - g^2 at the delay.
    dsp::Allpass allpass;
    allpass.prepare(64);
    const float g = 0.5f;
    double energy = 0;
    for (int i = 0; i < 4000; ++i) {
        const float y = allpass.process(i == 0 ? 1.f : 0.f, g, 50);
        energy += static_cast<double>(y) * y;
        if (i == 0)
            CHECK(y == -g);
        if (i == 50)
            CHECK(std::fabs(y - (1.f - g * g)) < 1e-6f);
    }
    CHECK(std::fabs(energy - 1.0) < 1e-6);

    // With g = 0 it is a delay.
    allpass.clear();
    for (int i = 0; i < 100; ++i)
        CHECK(allpass.process(i == 3 ? 1.f : 0.f, 0.f, 20) == (i == 23 ? 1.f : 0.f));

    // Halfway between two delays, it gives half of each.
    allpass.clear();
    for (int i = 0; i < 100; ++i) {
        const float expected = i == 20 || i == 30 ? 0.5f : 0.f;
        CHECK(allpass.process(i == 0 ? 1.f : 0.f, 0.f, 20, 30, 0.5f) == expected);
    }
}

void testEnvelopeFollower()
{
    dsp::EnvelopeFollower follower;
    follower.setTimes(0.01f, 0.25f, 48000.f);
    float level = 0;
    for (int i = 0; i < 480; ++i)
        level = follower.next(1.f);
    CHECK(std::fabs(level - (1.f - std::exp(-1.f))) < 1e-3f);   // one attack time constant
    for (int i = 0; i < 48000; ++i)
        level = follower.next(1.f);
    for (int i = 0; i < 12000; ++i)
        level = follower.next(0.f);
    CHECK(std::fabs(level - std::exp(-1.f)) < 1e-3f);           // one release time constant
}

void testSlowRandom()
{
    dsp::SlowRandom drift;
    drift.prepare(0.3f, 6000.f, 42);
    float peak = 0, step = 0, previous = drift.next();
    for (int i = 0; i < 6000 * 600; ++i) {
        const float y = drift.next();
        peak = std::max(peak, std::fabs(y));
        step = std::max(step, std::fabs(y - previous));
        previous = y;
    }
    CHECK(peak <= 1.f && peak > 0.3f);
    CHECK(step < 1e-3f);
}

} // namespace

int main()
{
    testParamTable();
    testState();
    testSaw();
    testLadder();
    testAdsr();
    testHalfband();
    testDelayLine();
    testAllpass();
    testEnvelopeFollower();
    testSlowRandom();
    printf(failures ? "%d CHECK(s) failed\n" : "all tests passed\n", failures);
    return failures;
}
