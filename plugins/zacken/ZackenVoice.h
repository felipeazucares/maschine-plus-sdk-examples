// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "dsp/Envelope.h"
#include "dsp/LadderFilter.h"
#include "dsp/Random.h"
#include "dsp/Saw.h"
#include "dsp/Simd.h"
#include "dsp/SlowRandom.h"

#include <cstdint>

namespace zacken {

/// The voices update their pitch, panning and filter coefficients once per this many samples and
/// interpolate the filter coefficients in between. At 96 kHz that is 6000 updates per second.
inline constexpr int kControlSamples = 16;

/// What every voice needs from the engine for one control period. The engine derives it from
/// the smoothed parameters.
struct VoiceControl
{
    float sampleRate = 96000.f;     // the rate the voices run at
    float detuneCents = 0.f;        // of each oscillator from the note, at the top of the keyboard
    float driftCents = 0.f;         // the peak of the pitch drift, at the top of the keyboard
    float pan = 0.f;                // how far the oscillators sit from the center, 0 to 1, at the top
    float phaseSpread = 0.f;        // how far apart the oscillators may start, 0 to 1, at the top
    float cutoffOctaves = 10.f;     // log2 of the cutoff in Hz, for the note kKeyTrackCenter
    float feedback = 0.f;           // the ladder's k
    float punchOctaves = 0.f;       // the filter sweep of a note at full velocity
    lab::dsp::Adsr::Coefs envelope;
};

struct Note
{
    int pitch = -1;
    int noteId = -1;
    float velocity = 0.f;
};

/// The filter state of two voices that render together. Lanes 0 and 1 are the left and right
/// filter of the first voice, lanes 2 and 3 those of the second.
struct PairFilter
{
    lab::dsp::LadderFilter<lab::dsp::Float4> ladder;
    lab::dsp::Float4 previousInput{};

    void reset()
    {
        ladder.reset();
        previousInput = lab::dsp::Float4{};
    }
};

/// One voice: two sawtooth oscillators into a stereo pair of ladder filters, and an amplitude
/// envelope.
///
/// A voice does not own its filters. Two voices share one PairFilter and render together,
/// because the four filters of two voices take about as long as one: see LadderFilter.
class Voice
{
public:
    /// `seed` must differ between voices: it drives the drift and the start phases.
    void prepare(float sampleRate, uint32_t seed);

    void reset();

    /// Plays `note`. If the voice still sounds, it first fades out, which takes about 8 ms, and
    /// starts the note then: a jump from the old waveform to the new one would click. `serial`
    /// orders the notes by age.
    void start(const Note &note, uint64_t serial, const VoiceControl &control);

    void release();
    void setPressure(float pressure) { pressure_ = pressure; }

    /// Once per control period, before render().
    void control(const VoiceControl &control);

    /// Adds `samples` samples of both voices to the buffers, at most kControlSamples per call.
    /// `send` gets the mono signal for the chorus. `filter` must be the same object in every call
    /// for these two voices.
    static void renderPair(Voice &first, Voice &second, PairFilter &filter, float *left, float *right, float *send,
                           int samples, const VoiceControl &control);

    bool active() const { return waiting_ || !envelope_.idle(); }
    /// True while the key of the voice's note is down, even if the note has not started yet.
    bool held() const { return held_; }
    bool fadingForNextNote() const { return waiting_; }
    const Note &note() const { return note_; }
    uint64_t serial() const { return serial_; }
    float level() const { return envelope_.level(); }

private:
    struct Targets
    {
        lab::dsp::LadderCoefs filter;
        float increment[2];
        float toLeft[2], toRight[2];
        float gain;
    };

    void begin(const VoiceControl &control);
    Targets targets(const VoiceControl &control);
    void apply(const Targets &targets);

    float sampleRate_ = 96000.f;
    float punchDecay_ = 1.f;
    float pressureCoef_ = 1.f;
    float fadeCoef_ = 1.f;
    lab::dsp::Random random_;
    lab::dsp::SlowRandom drift_[2];

    Note note_;
    uint64_t serial_ = 0;
    bool held_ = false;
    bool waiting_ = false;       // note_ starts when the fade of the previous note ends
    bool clearFilter_ = false;   // a note began: renderPair() must clear this voice's lanes first

    float baseIncrement_ = 0.f;
    float keyOctaves_ = 0.f;     // the cutoff offset from keyboard tracking
    float detuneScale_ = 0.f;    // the keyboard taper for detune and drift
    float widthScale_ = 0.f;     // the keyboard taper for panning and for the chorus
    float secondLevel_ = 1.f;    // the level of the second oscillator relative to the first
    float side_ = 1.f;           // which oscillator is on the left: +1 or -1
    float velocityGain_ = 0.f;
    float punch_ = 0.f;          // the punch envelope: the velocity at note-on, decaying to 0
    float pressure_ = 0.f;
    float pressureSmoothed_ = 0.f;

    lab::dsp::Saw saw_[2];
    lab::dsp::Adsr envelope_;
    lab::dsp::LadderCoefs coefs_, coefsStep_;
    float increment_[2] = {0.f, 0.f};
    float toLeft_[2] = {0.f, 0.f};     // the level of each oscillator at the left filter's input
    float toRight_[2] = {0.f, 0.f};
    float gain_ = 0.f;
};

} // namespace zacken
