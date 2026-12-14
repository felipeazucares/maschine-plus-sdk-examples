// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#include "ZackenEngine.h"

#include "dsp/Saturation.h"

#include <algorithm>
#include <cmath>

namespace zacken {

namespace {

// What Spread reaches at its maximum, for a note at the top of the keyboard taper.
//
// Detune: each oscillator 11 cents from the note, 22 cents apart. That is a wide but still
// in-tune ensemble. Beyond about 30 cents two saws read as two pitches.
constexpr float kMaxDetuneCents = 11.f;
// Drift: a few cents, so that the beat rate between the oscillators never settles into a
// regular pulse. More than this starts to sound out of tune on sustained chords.
constexpr float kMaxDriftCents = 3.f;
// Panning: each oscillator moves half the way to its side. Both sides keep both oscillators, so
// headphones do not get two separate tones, and the side signal stays 6 dB below the mid signal.
constexpr float kMaxPan = 0.5f;

// Resonance 100% is a feedback gain of 3.9. From 4 the ladder oscillates without an input.
// Below 4 the filter rings on each note but adds no pitch of its own to clash with the note.
constexpr float kMaxFeedback = 3.9f;

constexpr float kPunchOctaves = 4.5f;

// The limiter does nothing below -6 dBFS and never exceeds -0.9 dBFS. The ceiling is not 0 dBFS
// because the half-band filter comes after the limiter and overshoots on a limited waveform, by
// 0.4 dB in the measurements.
constexpr float kLimiterThreshold = 0.5f;
constexpr float kLimiterCeiling = 0.9f;

constexpr float kSmoothingSeconds = 0.02f;

} // namespace

void Engine::prepare(double sampleRate)
{
    oversampling_ = sampleRate < 88200.0 ? 2 : 1;
    rate_ = static_cast<float>(sampleRate * oversampling_);
    controlFrames_ = kControlSamples / oversampling_;
    // After the last voice ends, the chorus and the decimator still hold signal for this long.
    tailFrames_ = static_cast<int>((Chorus::kMaxDelaySeconds + 0.005) * sampleRate);

    const float controlRate = rate_ / kControlSamples;
    for (lab::dsp::Smoother *smoother : {&spread_, &cutoffOctaves_, &resonance_, &punch_})
        smoother->setTime(kSmoothingSeconds, controlRate);
    for (int i = 0; i < kNumVoices; ++i)
        voices_[i].prepare(rate_, 0x1234567u * static_cast<uint32_t>(i + 1));
    chorus_.prepare(rate_);
    control_.sampleRate = rate_;
    reset();
}

void Engine::reset()
{
    for (Voice &voice : voices_)
        voice.reset();
    for (PairFilter &filter : filters_)
        filter.reset();
    chorus_.reset();
    for (lab::dsp::HalfbandDecimator &decimator : decimator_)
        decimator.reset();
    sleeping_ = true;
    idleFrames_ = 0;
    framesToControl_ = 0;
}

void Engine::setSettings(const Settings &settings)
{
    settings_ = settings;
    control_.envelope.attack = lab::dsp::Adsr::attackCoef(settings.attackSeconds, rate_);
    control_.envelope.decay = lab::dsp::Adsr::fallCoef(settings.decaySeconds, rate_);
    control_.envelope.release = lab::dsp::Adsr::fallCoef(settings.releaseSeconds, rate_);
    control_.envelope.sustain = settings.sustainGain;
}

void Engine::updateControl(bool snap)
{
    const float cutoffTarget = std::log2(settings_.cutoffHz);
    if (snap) {
        spread_.reset(settings_.spread);
        cutoffOctaves_.reset(cutoffTarget);
        resonance_.reset(settings_.resonance);
        punch_.reset(settings_.punch);
    }
    const float spread = spread_.next(settings_.spread);
    // Detune rises faster than linearly, so the first third of the knob stays tight: 2 cents at
    // 30%, 4 at 50%.
    control_.detuneCents = kMaxDetuneCents * spread * std::sqrt(spread);
    control_.driftCents = kMaxDriftCents * spread;
    control_.pan = kMaxPan * spread;
    control_.phaseSpread = spread;
    control_.cutoffOctaves = cutoffOctaves_.next(cutoffTarget);
    control_.feedback = kMaxFeedback * resonance_.next(settings_.resonance);
    control_.punchOctaves = kPunchOctaves * punch_.next(settings_.punch);
    // The chorus belongs to the wide end of Spread: off at 0, so that the lowest setting is
    // one dry, centered tone, and most of the way in by the middle of the knob.
    chorus_.setWet(1.f - (1.f - spread) * (1.f - spread));
}

void Engine::wake()
{
    if (!sleeping_)
        return;
    sleeping_ = false;
    idleFrames_ = 0;
    framesToControl_ = 0;
    // The smoothers stood still while the engine slept: the settings may be far from them now.
    updateControl(true);
}

void Engine::noteOn(int pitch, int noteId, float velocity)
{
    wake();
    // In order of preference: a silent voice, then the quietest voice whose key is up, then the
    // voice whose note is the oldest.
    Voice *chosen = nullptr;
    for (Voice &voice : voices_) {
        if (!voice.active()) {
            chosen = &voice;
            break;
        }
        if (!chosen) {
            chosen = &voice;
        } else if (voice.held() != chosen->held()) {
            if (!voice.held())
                chosen = &voice;
        } else if (voice.held() ? voice.serial() < chosen->serial() : voice.level() < chosen->level()) {
            chosen = &voice;
        }
    }
    chosen->start(Note{pitch, noteId, std::clamp(velocity, 0.f, 1.f)}, ++serial_, control_);
}

template <typename Function>
bool Engine::forMatchingVoices(int pitch, int noteId, Function function)
{
    bool found = false;
    if (noteId != -1) {
        for (Voice &voice : voices_)
            if (voice.held() && voice.note().noteId == noteId) {
                function(voice);
                found = true;
            }
    }
    if (found)
        return true;
    // By pitch: the oldest held note only. Two held notes of the same pitch get two note-offs.
    Voice *oldest = nullptr;
    for (Voice &voice : voices_)
        if (voice.held() && voice.note().pitch == pitch && (!oldest || voice.serial() < oldest->serial()))
            oldest = &voice;
    if (oldest)
        function(*oldest);
    return oldest != nullptr;
}

void Engine::noteOff(int pitch, int noteId)
{
    forMatchingVoices(pitch, noteId, [](Voice &voice) { voice.release(); });
}

void Engine::pressure(int pitch, int noteId, float pressure)
{
    const float value = std::clamp(pressure, 0.f, 1.f);
    forMatchingVoices(pitch, noteId, [value](Voice &voice) { voice.setPressure(value); });
}

bool Engine::render(float *left, float *right, int frames)
{
    if (sleeping_) {
        std::fill(left, left + frames, 0.f);
        std::fill(right, right + frames, 0.f);
        return true;
    }

    while (frames > 0) {
        if (framesToControl_ == 0) {
            updateControl(false);
            for (Voice &voice : voices_)
                voice.control(control_);
            framesToControl_ = controlFrames_;
        }
        const int count = std::min(frames, framesToControl_);
        const int samples = count * oversampling_;

        float busLeft[kControlSamples] = {};
        float busRight[kControlSamples] = {};
        float chorusSend[kControlSamples] = {};
        bool sounding = false;
        for (int pair = 0; pair < kNumVoices / 2; ++pair) {
            Voice &first = voices_[2 * pair];
            Voice &second = voices_[2 * pair + 1];
            if (first.active() || second.active()) {
                Voice::renderPair(first, second, filters_[pair], busLeft, busRight, chorusSend, samples, control_);
                sounding = true;
            }
        }
        chorus_.process(busLeft, busRight, chorusSend, samples);
        for (int i = 0; i < samples; ++i) {
            busLeft[i] = lab::dsp::softClip(busLeft[i], kLimiterThreshold, kLimiterCeiling);
            busRight[i] = lab::dsp::softClip(busRight[i], kLimiterThreshold, kLimiterCeiling);
        }
        if (oversampling_ == 2) {
            for (int i = 0; i < count; ++i) {
                left[i] = decimator_[0].process(busLeft[2 * i], busLeft[2 * i + 1]);
                right[i] = decimator_[1].process(busRight[2 * i], busRight[2 * i + 1]);
            }
        } else {
            std::copy(busLeft, busLeft + count, left);
            std::copy(busRight, busRight + count, right);
        }

        idleFrames_ = sounding ? 0 : idleFrames_ + count;
        left += count;
        right += count;
        frames -= count;
        framesToControl_ -= count;
    }

    if (idleFrames_ > tailFrames_) {
        // Sleep until the next note: a plug-in that is loaded but not played then costs nothing.
        chorus_.reset();
        for (lab::dsp::HalfbandDecimator &decimator : decimator_)
            decimator.reset();
        sleeping_ = true;
    }
    return false;
}

} // namespace zacken
