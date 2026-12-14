// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#pragma once

#include "Math.h"

namespace lab::dsp {

/// An ADSR envelope with exponential segments, one value per sample.
///
/// Each segment is a one-pole that approaches a target, as a capacitor does in an analog
/// envelope. The attack aims above 1 and stops at 1, which gives the fast start and soft landing
/// of a charging curve without its endless tail. Decay and release are true exponentials, so a
/// level falls by the same number of decibels per second, which the ear hears as an even fade.
///
/// No segment jumps: a gate change continues from the current level.
class Adsr
{
public:
    /// One-pole coefficients per sample, and the sustain level as a gain.
    struct Coefs
    {
        float attack = 1.f;
        float decay = 1.f;
        float release = 1.f;
        float sustain = 1.f;
    };

    /// The coefficient of an attack that goes from 0 to 1 in `seconds`.
    static float attackCoef(float seconds, float sampleRate)
    {
        return onePoleCoef(seconds, sampleRate, std::log(kAttackTarget / (kAttackTarget - 1.f)));
    }

    /// The coefficient of a decay or release that falls by 60 dB in `seconds`.
    static float fallCoef(float seconds, float sampleRate)
    {
        return onePoleCoef(seconds, sampleRate, 6.9078f);   // ln(1000)
    }

    void reset()
    {
        stage_ = Stage::Idle;
        level_ = 0.f;
    }

    void gateOn() { stage_ = Stage::Attack; }

    void gateOff()
    {
        if (stage_ != Stage::Idle && stage_ != Stage::Fade)
            stage_ = Stage::Release;
    }

    /// Fades to idle with the given coefficient instead of the release coefficient. For a voice
    /// that must stop soon because another note needs it.
    void fadeOut(float coef)
    {
        if (stage_ != Stage::Idle) {
            stage_ = Stage::Fade;
            fadeCoef_ = coef;
        }
    }

    float next(const Coefs &c)
    {
        switch (stage_) {
        case Stage::Idle: break;
        case Stage::Attack:
            level_ += c.attack * (kAttackTarget - level_);
            if (level_ >= 1.f) {
                level_ = 1.f;
                stage_ = Stage::Decay;
            }
            break;
        case Stage::Decay: level_ += c.decay * (c.sustain - level_); break;
        case Stage::Release: fall(c.release); break;
        case Stage::Fade: fall(fadeCoef_); break;
        }
        return level_;
    }

    float level() const { return level_; }
    bool idle() const { return stage_ == Stage::Idle; }
    bool releasing() const { return stage_ == Stage::Release || stage_ == Stage::Fade; }

private:
    enum class Stage { Idle, Attack, Decay, Release, Fade };

    // An attack that aimed at 1 would never arrive. Aiming at 1.25 uses the first 80% of the
    // charging curve.
    static constexpr float kAttackTarget = 1.25f;
    // -80 dB. The envelope stops here: the step to zero is below what a 16-bit output resolves.
    static constexpr float kSilence = 1e-4f;

    void fall(float coef)
    {
        level_ -= coef * level_;
        if (level_ < kSilence) {
            level_ = 0.f;
            stage_ = Stage::Idle;
        }
    }

    Stage stage_ = Stage::Idle;
    float level_ = 0.f;
    float fadeCoef_ = 1.f;
};

} // namespace lab::dsp
