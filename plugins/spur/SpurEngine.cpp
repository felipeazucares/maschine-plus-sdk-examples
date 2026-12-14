// SPDX-License-Identifier: MIT
// Copyright (c) 2026 inMusic NI GmbH

#include "SpurEngine.h"

#include "dsp/Saturation.h"

#include <algorithm>
#include <cmath>

namespace spur {

using lab::dsp::kPi;

namespace {

// The all-pass lengths, in seconds. No length is a multiple of another, so the echoes of the
// three stages do not fall on each other, and no left length equals a right one.
constexpr float kAllpassSeconds[2][3] = {{0.005f, 0.011f, 0.017f}, {0.007f, 0.013f, 0.019f}};

// The all-pass coefficient at Diffusion 100 %. The coefficient is kMaxAllpassGain times the square
// root of Diffusion. An all-pass with the coefficient g moves the share 1 - (1 - g^2)^2 of the
// energy out of the main echo, about 2 g^2, so that share grows in proportion to the setting.
// The default of 35 % gives 0.355.
constexpr float kMaxAllpassGain = 0.6f;

// The shortest Time at which the all-passes have their full lengths. The longer chain is 39 ms,
// and the loop reads the delay line that much before the Time tap.
constexpr float kFullDiffusionSeconds = 0.05f;

constexpr float kFadeSeconds = 0.03f;
constexpr float kMaxDriftSeconds = 0.002f;

// Removes what a repeat has below about 70 Hz on each trip, so a bass note does not build up
// into a rumble at a high Feedback.
constexpr float kHighpassHz = 70.f;

// The input level at which the reduction of the wet signal starts, the level at which it is
// complete, and the reduction at Duck 100 %.
constexpr float kDuckStartDb = -30.f;
constexpr float kDuckFullDb = -6.f;
constexpr float kMaxDuckDb = 18.f;

// The loop gain is at most 0.96, and the all-passes, the filters and the interpolation add no
// level, so the loop decays without help. The clip guarantees the decay for any input. It also
// limits how far repeats add up when the input keeps coming at a high Feedback: the signal
// going back to the delay line never exceeds kLoopCeiling, so the wet signal stays below the
// input's peak plus kLoopCeiling. Below the threshold, -6 dBFS, the clip changes nothing.
constexpr float kLoopClipThreshold = 0.5f;
constexpr float kLoopCeiling = 1.f;

constexpr float kControlRate = 1500.f;
constexpr float kSmoothingSeconds = 0.02f;

// A smoothed setting closer than this to its target becomes the target. -100 dB as a gain step.
constexpr float kSnapDistance = 1e-5f;

} // namespace

void Engine::prepare(double sampleRate)
{
    rate_ = static_cast<float>(sampleRate);
    controlFrames_ = std::max(1, static_cast<int>(std::lround(rate_ / kControlRate)));
    const float controlRate = rate_ / static_cast<float>(controlFrames_);

    driftRange_ = static_cast<int>(std::ceil(kMaxDriftSeconds * rate_));
    for (int c = 0; c < 2; ++c) {
        line_[c].prepare(static_cast<size_t>(std::lround(kMaxTimeSeconds * rate_)) + driftRange_ + 2);
        for (int s = 0; s < 3; ++s)
            allpass_[c][s].prepare(static_cast<size_t>(std::lround(kAllpassSeconds[c][s] * rate_)) + 1);
        highpass_[c].setCutoff(kHighpassHz, rate_);
    }
    follower_.setTimes(0.01f, 0.25f, rate_);
    fadeStep_ = 1.f / (kFadeSeconds * rate_);

    for (lab::dsp::Smoother *smoother : {&feedbackSmoother_, &diffusionSmoother_, &widthSmoother_, &driftSmoother_,
                                         &toneSmoother_, &duckSmoother_, &mixSmoother_})
        smoother->setTime(kSmoothingSeconds, controlRate);
    reset();
}

void Engine::reset()
{
    const float controlRate = rate_ / static_cast<float>(controlFrames_);
    for (int c = 0; c < 2; ++c) {
        line_[c].clear();
        for (lab::dsp::Allpass &allpass : allpass_[c])
            allpass.clear();
        highpass_[c].reset();
        lowpass_[c].reset();
    }
    // Two rates that are not multiples of each other, and fixed seeds: the two sides must not
    // move together, and an offline render must be repeatable.
    driftSource_[0].prepare(0.3f, controlRate, 0x51ED270Bu);
    driftSource_[1].prepare(0.41f, controlRate, 0x2545F491u);
    follower_.reset();
    fading_ = false;
    framesToControl_ = 0;
    snap_ = true;
}

Engine::TapSet Engine::tapSetFor(float seconds) const
{
    seconds = std::clamp(seconds, kMinTimeSeconds, kMaxTimeSeconds);
    const float scale = std::min(1.f, seconds / kFullDiffusionSeconds);
    TapSet taps;
    taps.delay = static_cast<int>(std::lround(seconds * rate_));
    for (int c = 0; c < 2; ++c) {
        taps.lead[c] = 0;
        for (int s = 0; s < 3; ++s) {
            taps.allpass[c][s] = std::max(1, static_cast<int>(std::lround(kAllpassSeconds[c][s] * scale * rate_)));
            taps.lead[c] += taps.allpass[c][s];
        }
    }
    return taps;
}

float Engine::smooth(lab::dsp::Smoother &smoother, float target) const
{
    if (snap_ || std::fabs(target - smoother.next(target)) < kSnapDistance)
        smoother.reset(target);
    return smoother.value();
}

void Engine::updateControl()
{
    const float perFrame = 1.f / static_cast<float>(controlFrames_);

    const TapSet wanted = tapSetFor(settings_.timeSeconds);
    if (snap_) {
        taps_ = wanted;
        fading_ = false;
    } else if (!fading_ && wanted.delay != taps_.delay) {
        nextTaps_ = wanted;
        fading_ = true;
        fadePhase_ = 0.f;
    }

    feedback_.aim(smooth(feedbackSmoother_, settings_.feedback), perFrame, snap_);
    allpassGain_.aim(kMaxAllpassGain * std::sqrt(smooth(diffusionSmoother_, settings_.diffusion)), perFrame, snap_);
    width_.aim(smooth(widthSmoother_, settings_.width), perFrame, snap_);

    const float drift = smooth(driftSmoother_, settings_.drift) * kMaxDriftSeconds * rate_;
    for (int c = 0; c < 2; ++c)
        driftOffset_[c].aim(drift * driftSource_[c].next(), perFrame, snap_);

    // Smoothed in octaves: a sweep of the knob then moves the cutoff by the same interval per
    // unit of time over the whole range.
    const float toneHz = std::exp2(smooth(toneSmoother_, std::log2(settings_.toneHz)));
    for (lab::dsp::OnePole &lowpass : lowpass_)
        lowpass.setCutoff(toneHz, rate_);

    // The gain computer of the ducker, in decibels. smoothstep() rounds both ends of the range,
    // so the reduction neither starts nor stops with a corner.
    const float levelDb = 20.f * std::log10(follower_.level() + 1e-9f);
    const float amount = lab::dsp::smoothstep((levelDb - kDuckStartDb) / (kDuckFullDb - kDuckStartDb));
    const float reductionDb = kMaxDuckDb * smooth(duckSmoother_, settings_.duck) * amount;
    const float duckGain = std::exp(-0.11512925f * reductionDb);   // 10^(-dB / 20)

    // An equal-power crossfade. The two ends are set by hand, because the sine and cosine of a
    // float are not exactly 0 there, and the dry signal must pass unchanged at Mix 0.
    const float mix = smooth(mixSmoother_, settings_.mix);
    const float dryGain = mix <= 0.f ? 1.f : (mix >= 1.f ? 0.f : std::cos(0.5f * kPi * mix));
    const float wetGain = mix <= 0.f ? 0.f : (mix >= 1.f ? 1.f : std::sin(0.5f * kPi * mix));
    dryGain_.aim(dryGain, perFrame, snap_);
    wetGain_.aim(wetGain * duckGain, perFrame, snap_);

    snap_ = false;
}

void Engine::process(const float *inLeft, const float *inRight, float *outLeft, float *outRight, int frames)
{
    int done = 0;
    while (done < frames) {
        // The control periods count samples, not blocks, so the output does not depend on the
        // block size of the host.
        if (framesToControl_ == 0) {
            updateControl();
            framesToControl_ = controlFrames_;
        }
        const int count = std::min(frames - done, framesToControl_);

        for (int i = done; i < done + count; ++i) {
            const float dry[2] = {inLeft[i], inRight[i]};
            // One detector for both channels: the same gain on each side keeps the image still.
            follower_.next(std::max(std::fabs(dry[0]), std::fabs(dry[1])));

            float fade = 0.f;
            if (fading_) {
                fadePhase_ += fadeStep_;
                if (fadePhase_ >= 1.f) {
                    taps_ = nextTaps_;
                    fading_ = false;
                } else {
                    fade = lab::dsp::smoothstep(fadePhase_);
                }
            }
            const TapSet &from = taps_;
            const TapSet &to = fading_ ? nextTaps_ : taps_;

            const float feedback = feedback_.next();
            const float allpassGain = allpassGain_.next();
            float wet[2];
            for (int c = 0; c < 2; ++c) {
                // The drift in samples, shifted to a positive number so that the cast rounds
                // down. Without drift the fraction is exactly 0, and the tap returns the stored
                // sample.
                const float position = driftOffset_[c].next() + static_cast<float>(driftRange_);
                const int whole = static_cast<int>(position);
                const float fraction = position - static_cast<float>(whole);
                // -1: this sample is not written yet, so the newest sample is one sample old.
                const int offset = whole - driftRange_ - 1;

                wet[c] = line_[c].read(static_cast<size_t>(from.delay + offset), fraction);
                float loop = line_[c].read(static_cast<size_t>(from.delay - from.lead[c] + offset), fraction);
                if (fading_) {
                    wet[c] += fade * (line_[c].read(static_cast<size_t>(to.delay + offset), fraction) - wet[c]);
                    loop += fade
                            * (line_[c].read(static_cast<size_t>(to.delay - to.lead[c] + offset), fraction) - loop);
                }
                for (int s = 0; s < 3; ++s)
                    loop = allpass_[c][s].process(loop, allpassGain, static_cast<size_t>(from.allpass[c][s]),
                                                  static_cast<size_t>(to.allpass[c][s]), fade);
                loop = lowpass_[c].lowpass(highpass_[c].highpass(loop));
                line_[c].write(dry[c] + lab::dsp::softClip(feedback * loop, kLoopClipThreshold, kLoopCeiling));
            }

            const float mid = 0.5f * (wet[0] + wet[1]);
            const float side = 0.5f * (wet[0] - wet[1]) * width_.next();
            const float dryGain = dryGain_.next();
            const float wetGain = wetGain_.next();
            outLeft[i] = dryGain * dry[0] + wetGain * (mid + side);
            outRight[i] = dryGain * dry[1] + wetGain * (mid - side);
        }
        done += count;
        framesToControl_ -= count;
    }
}

} // namespace spur
