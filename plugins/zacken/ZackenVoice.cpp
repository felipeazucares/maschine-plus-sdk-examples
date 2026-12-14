// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#include "ZackenVoice.h"

#include "dsp/Math.h"

#include <algorithm>
#include <cmath>

namespace zacken {

using lab::dsp::Float4;

namespace {

// How Spread opens across the keyboard. Below the low note a voice gets no panning and the
// minimum of detune. From the high note up it gets all of both. In between the amount follows a
// smoothstep, so neither end of the range has an audible edge.
//
// The reason is how detune and width behave at low pitch. Two saws 20 cents apart beat about
// five times per second at A4 but only once per 1.6 s at A1, and each beat removes the
// fundamental for a moment, so a detuned bass note loses its weight at intervals. Low
// frequencies that differ between left and right also cancel when a system sums them to mono.
// A bass in the left hand therefore stays one solid, centered tone, while a chord in the right
// hand in the same patch gets the full effect.
constexpr float kTaperLowNote = 36.f;    // C2, 65 Hz
constexpr float kTaperHighNote = 72.f;   // C5, 523 Hz
// The share of detune and drift that the lowest notes keep. A little movement stops a bass note
// from sounding like a static waveform.
constexpr float kDetuneFloor = 0.15f;

// How far below the first oscillator the second one is on the lowest notes. Two equal saws
// cancel their fundamental completely when their phases are opposite, and with the slow beat
// of a low note that hole lasts seconds. At 0.4 the fundamental never falls more than 7.4 dB
// below its level at Spread 0. From the high note of the taper up, the oscillators are equal.
constexpr float kSecondLevelLow = 0.4f;

// The cutoff follows the keyboard by 2/3 of an octave per octave. With no tracking, high notes
// lose their harmonics to a filter that sits below them. With full tracking, low notes become
// dull, because a cutoff that suits a chord is far too low five octaves down.
constexpr float kKeyTrack = 2.f / 3.f;
constexpr float kKeyTrackCenter = 60.f;

// Full poly pressure opens the filter by this much. Maschine+ sends the pressure of each pad.
constexpr float kPressureOctaves = 1.5f;

// The time constant of the Punch sweep. Fixed and short: about 85% of the sweep is over after
// 200 ms, which reads as an accent of the attack, not as a filter envelope.
constexpr float kPunchSeconds = 0.11f;

// The level of the oscillator mix at the filter input. The ladder's tanh is nearly linear at
// this level for one saw's body and bends its peaks by about 10%: the "little saturation".
// The resonance compresses against the same curve.
constexpr float kDrive = 0.7f;

// How much of the ladder's passband loss, 1 / (1 + k), the output gain restores. Full
// compensation makes the resonance peak jump out as the knob rises. None thins out the bass.
constexpr float kResonanceMakeup = 0.5f;

// With this level a four-note chord at full velocity peaks near the output limiter's threshold
// of -6 dBFS, so the limiter works only on denser or resonant material.
constexpr float kVoiceGain = 0.32f;

constexpr float kCentsToRatio = 0.000577622650f;   // ln(2) / 1200

float keyboardTaper(float pitch)
{
    return lab::dsp::smoothstep((pitch - kTaperLowNote) / (kTaperHighNote - kTaperLowNote));
}

} // namespace

void Voice::prepare(float sampleRate, uint32_t seed)
{
    sampleRate_ = sampleRate;
    const float controlRate = sampleRate / kControlSamples;
    punchDecay_ = std::exp(-1.f / (kPunchSeconds * controlRate));
    pressureCoef_ = lab::dsp::onePoleCoef(0.02f, controlRate);
    // A fade of 1 ms time constant reaches the envelope's -80 dB floor after 9 ms.
    fadeCoef_ = lab::dsp::onePoleCoef(0.001f, sampleRate);
    random_ = lab::dsp::Random(seed);
    // Two rates that are not multiples of each other: the two oscillators must never drift in
    // step, or the drift would be a common pitch change instead of a change in the beating.
    drift_[0].prepare(0.31f, controlRate, random_.next());
    drift_[1].prepare(0.43f, controlRate, random_.next());
    reset();
}

void Voice::reset()
{
    envelope_.reset();
    clearFilter_ = true;
    note_ = Note{};
    held_ = waiting_ = false;
}

void Voice::start(const Note &note, uint64_t serial, const VoiceControl &control)
{
    note_ = note;
    serial_ = serial;
    held_ = true;
    if (envelope_.idle()) {
        begin(control);
    } else {
        waiting_ = true;
        envelope_.fadeOut(fadeCoef_);
    }
}

void Voice::release()
{
    held_ = false;
    if (!waiting_)
        envelope_.gateOff();
}

void Voice::begin(const VoiceControl &control)
{
    waiting_ = false;
    const float pitch = static_cast<float>(note_.pitch);
    const float taper = keyboardTaper(pitch);
    detuneScale_ = kDetuneFloor + (1.f - kDetuneFloor) * taper;
    widthScale_ = taper;
    secondLevel_ = kSecondLevelLow + (1.f - kSecondLevelLow) * taper;
    // Successive notes put the lower-tuned oscillator on alternate sides, so a chord does not
    // lean flat on the left and sharp on the right.
    side_ = (serial_ & 1) ? 1.f : -1.f;
    baseIncrement_ = std::min(lab::dsp::noteToHz(pitch) / sampleRate_, 0.24f);
    keyOctaves_ = kKeyTrack * (pitch - kKeyTrackCenter) / 12.f;

    // Loudness follows velocity by about its square, a range of 24 dB down to velocity 0.
    const float v = 0.25f + 0.75f * note_.velocity;
    velocityGain_ = v * v;
    punch_ = note_.velocity;
    pressure_ = pressureSmoothed_ = 0.f;

    // Each note starts at a random phase: notes that start together would otherwise add up to
    // the same peak every time, and a repeated note would sound identical each time. The offset
    // between the two oscillators of one voice is a different matter. If it were random as well,
    // a nearly undetuned bass note would start with its fundamental anywhere between doubled and
    // canceled, and stay there. The offset is therefore zero where the taper and Spread are
    // zero, and grows with them.
    const float phase = random_.unipolar();
    float second = phase + 0.5f * random_.bipolar() * control.phaseSpread * taper;
    second -= std::floor(second);
    saw_[0].reset(phase);
    saw_[1].reset(std::min(second, 0.999999f));
    clearFilter_ = true;

    apply(targets(control));
    coefsStep_ = lab::dsp::LadderCoefs{0.f, 0.f, 0.f};
    envelope_.reset();
    envelope_.gateOn();
    if (!held_)
        envelope_.gateOff();
}

Voice::Targets Voice::targets(const VoiceControl &control)
{
    Targets t;
    const float detune = control.detuneCents * detuneScale_;
    const float drift = control.driftCents * detuneScale_;
    // 1 + cents * ln(2) / 1200 is the first-order term of 2^(cents / 1200). For the 20 cents
    // that occur here the error is below 0.1 cent.
    t.increment[0] = baseIncrement_ * (1.f + kCentsToRatio * (-detune + drift * drift_[0].next()));
    t.increment[1] = baseIncrement_ * (1.f + kCentsToRatio * (detune + drift * drift_[1].next()));

    // Each oscillator goes to both sides, and what it sends to the two together does not depend
    // on the panning, so neither does the mono sum of a voice.
    const float pan = control.pan * widthScale_ * side_;
    const float level[2] = {kDrive / (1.f + secondLevel_), kDrive * secondLevel_ / (1.f + secondLevel_)};
    t.toLeft[0] = level[0] * (1.f + pan);
    t.toRight[0] = level[0] * (1.f - pan);
    t.toLeft[1] = level[1] * (1.f - pan);
    t.toRight[1] = level[1] * (1.f + pan);

    const float octaves = control.cutoffOctaves + keyOctaves_ + control.punchOctaves * punch_
                          + kPressureOctaves * pressureSmoothed_;
    // The upper limit keeps the cutoff inside the range of LadderCoefs::make.
    const float hz = std::clamp(std::exp2(octaves), 16.f, std::min(20000.f, 0.24f * sampleRate_));
    t.filter = lab::dsp::LadderCoefs::make(hz, sampleRate_, control.feedback);
    t.gain = velocityGain_ * kVoiceGain * (1.f + kResonanceMakeup * control.feedback) / kDrive;
    return t;
}

void Voice::apply(const Targets &t)
{
    coefs_ = t.filter;
    increment_[0] = t.increment[0];
    increment_[1] = t.increment[1];
    for (int i = 0; i < 2; ++i) {
        toLeft_[i] = t.toLeft[i];
        toRight_[i] = t.toRight[i];
    }
    gain_ = t.gain;
}

void Voice::control(const VoiceControl &control)
{
    if (envelope_.idle())
        return;
    punch_ *= punchDecay_;
    pressureSmoothed_ += pressureCoef_ * (pressure_ - pressureSmoothed_);

    const lab::dsp::LadderCoefs from = coefs_;
    const Targets t = targets(control);
    apply(t);
    // Only the filter is interpolated: Punch moves the cutoff by octaves within milliseconds, and
    // steps in it are audible. Pitch, panning and gain move slowly enough to change in steps.
    coefs_ = from;
    constexpr float kStep = 1.f / kControlSamples;
    coefsStep_.g = (t.filter.g - from.g) * kStep;
    coefsStep_.k = (t.filter.k - from.k) * kStep;
    coefsStep_.solve = (t.filter.solve - from.solve) * kStep;
}

void Voice::renderPair(Voice &first, Voice &second, PairFilter &filter, float *left, float *right, float *send,
                       int samples, const VoiceControl &control)
{
    Voice *const voices[2] = {&first, &second};

    Float4 keep = {1.f, 1.f, 1.f, 1.f};
    Float4 g, gStep, k, kStep, solve, solveStep;
    Float4 fromFirst, fromSecond;   // per lane: the level of the voice's two oscillators
    float sendLevel[2];
    for (int v = 0; v < 2; ++v) {
        Voice &voice = *voices[v];
        const int leftLane = 2 * v, rightLane = 2 * v + 1;
        // An idle voice keeps its lanes at zero: its oscillators still run, into nothing. Its
        // coefficients must stand still as well. control() skips an idle voice, so the steps of
        // the voice's last control period would otherwise move its coefficients on while the
        // other voice of `filter` sounds, out of the range in which the ladder is stable.
        const bool idle = voice.envelope_.idle();
        if (idle)
            voice.coefsStep_ = lab::dsp::LadderCoefs{0.f, 0.f, 0.f};
        if (voice.clearFilter_ || idle) {
            voice.clearFilter_ = false;
            keep[leftLane] = keep[rightLane] = 0.f;
        }
        for (int lane = leftLane; lane <= rightLane; ++lane) {
            g[lane] = voice.coefs_.g;
            gStep[lane] = voice.coefsStep_.g;
            k[lane] = voice.coefs_.k;
            kStep[lane] = voice.coefsStep_.k;
            solve[lane] = voice.coefs_.solve;
            solveStep[lane] = voice.coefsStep_.solve;
        }
        const float on = idle ? 0.f : 1.f;
        fromFirst[leftLane] = on * voice.toLeft_[0];
        fromFirst[rightLane] = on * voice.toRight_[0];
        fromSecond[leftLane] = on * voice.toLeft_[1];
        fromSecond[rightLane] = on * voice.toRight_[1];
        // The chorus gets a voice by the same keyboard taper as the panning: none of a bass note.
        sendLevel[v] = 0.5f * voice.widthScale_;
    }
    filter.ladder.maskState(keep);
    Float4 previous = filter.previousInput * keep;

    for (int i = 0; i < samples; ++i) {
        const float a0 = first.saw_[0].next(first.increment_[0]);
        const float a1 = first.saw_[1].next(first.increment_[1]);
        const float b0 = second.saw_[0].next(second.increment_[0]);
        const float b1 = second.saw_[1].next(second.increment_[1]);
        const Float4 input = Float4{a0, a0, b0, b0} * fromFirst + Float4{a1, a1, b1, b1} * fromSecond;
        // The mean of two consecutive samples is a low-pass with its zero at the Nyquist
        // frequency. The saturation in the filter makes sum and difference tones of the saw's
        // harmonics, and those of the top octave of the oversampled range fold back into the
        // audio band. Taking that octave down first lowers the measured alias level by about
        // 25 dB. The cost is 0.5 dB at 10 kHz and 2 dB at 20 kHz.
        const Float4 smoothed = (input + previous) * 0.5f;
        previous = input;

        g += gStep;
        k += kStep;
        solve += solveStep;
        const Float4 out = filter.ladder.process(smoothed, g, k, solve);
        const float levelA = first.envelope_.next(control.envelope) * first.gain_;
        const float levelB = second.envelope_.next(control.envelope) * second.gain_;
        const float leftA = out[0] * levelA, rightA = out[1] * levelA;
        const float leftB = out[2] * levelB, rightB = out[3] * levelB;
        left[i] += leftA + leftB;
        right[i] += rightA + rightB;
        send[i] += (leftA + rightA) * sendLevel[0] + (leftB + rightB) * sendLevel[1];
    }
    filter.previousInput = previous;

    for (int v = 0; v < 2; ++v) {
        Voice &voice = *voices[v];
        voice.coefs_.g = g[2 * v];
        voice.coefs_.k = k[2 * v];
        voice.coefs_.solve = solve[2 * v];
        if (voice.waiting_ && voice.envelope_.idle())
            voice.begin(control);
    }
}

} // namespace zacken
