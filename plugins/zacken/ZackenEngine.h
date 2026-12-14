// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "ZackenChorus.h"
#include "ZackenVoice.h"

#include "dsp/Halfband.h"
#include "dsp/Smoother.h"

#include <array>

namespace zacken {

inline constexpr int kNumVoices = 8;

/// The eight parameters in the units the engine works in.
struct Settings
{
    float spread = 0.f;          // 0 to 1
    float cutoffHz = 1000.f;
    float resonance = 0.f;       // 0 to 1
    float punch = 0.f;           // 0 to 1
    float attackSeconds = 0.01f;
    float decaySeconds = 0.5f;
    float sustainGain = 0.5f;
    float releaseSeconds = 0.5f;
};

/// The synthesizer without the plug-in around it: notes and settings in, stereo audio out.
///
///     per voice (8):  saw 1 ─┐
///                            ├─ mix L/R ─ saturation + 4-pole ladder (L, R) ─ amp envelope ─┬─ sum ──────┐
///                     saw 2 ─┘                                                              └─ send ─┐   │
///                                                                                                    │   │
///     output:  sum + chorus(send) ─ limiter ─ half-band filter, 2:1 ─ out                    ◄───────┴───┘
///
/// The voices, the chorus and the output limiter run at twice the sample rate when that rate is
/// below 88.2 kHz, and one half-band filter brings the sum back down. Two parts need the higher
/// rate. The filter's saturation creates harmonics that would fold back at 44.1 or 48 kHz. And
/// the oscillators' alias components fall with the distance from the Nyquist frequency, which
/// moves an octave up. Because the voices are summed first, the cost of the rate conversion does
/// not depend on the number of voices.
///
/// Every method except prepare() is safe on the audio thread: none allocates, locks or blocks.
class Engine
{
public:
    /// Allocates. Call it when the sample rate is known, before any other method.
    void prepare(double sampleRate);

    /// Stops all voices at once and clears every delay and filter.
    void reset();

    /// The settings take effect smoothly, over about 20 ms. Call it once per block.
    void setSettings(const Settings &settings);

    /// `noteId` is the VST3 note ID, or -1 if the host sends none. `velocity` is 0 to 1.
    void noteOn(int pitch, int noteId, float velocity);

    /// Releases the note with this ID. If `noteId` is -1 or no held note has it, releases the
    /// oldest held note of this pitch.
    void noteOff(int pitch, int noteId);

    /// Polyphonic pressure, 0 to 1, for the notes that noteOff() would match.
    void pressure(int pitch, int noteId, float pressure);

    /// Writes `frames` samples to each buffer. Returns true if all of them are zero because
    /// nothing sounds.
    bool render(float *left, float *right, int frames);

private:
    void updateControl(bool snap);
    void wake();
    template <typename Function>
    bool forMatchingVoices(int pitch, int noteId, Function function);

    int oversampling_ = 2;
    float rate_ = 96000.f;            // the rate the voices run at
    int controlFrames_ = 8;           // one control period, in output frames
    int framesToControl_ = 0;
    int idleFrames_ = 0;
    int tailFrames_ = 0;
    bool sleeping_ = true;
    uint64_t serial_ = 0;

    Settings settings_;
    lab::dsp::Smoother spread_, cutoffOctaves_, resonance_, punch_;
    VoiceControl control_;
    std::array<Voice, kNumVoices> voices_;
    std::array<PairFilter, kNumVoices / 2> filters_;   // filters_[i] serves voices 2 i and 2 i + 1
    Chorus chorus_;
    lab::dsp::HalfbandDecimator decimator_[2];
};

} // namespace zacken
