#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

"""Renders Zacken in a set of test scenarios with vst3render and prints measurements of each.

    python3 tools/measure_zacken.py [--build build/maschine-plus] [--out /tmp/zacken-renders]
                                  [--launcher "<command>"]

--launcher goes in front of vst3render. A cross build needs the SDK's loader there:
    --launcher "$OECORE_TARGET_SYSROOT/lib/ld-linux-x86-64.so.2 --library-path
                $OECORE_TARGET_SYSROOT/lib:$OECORE_TARGET_SYSROOT/usr/lib"

The renders stay in the output folder. Needs numpy. The exit status is 1 if a check fails. The
checks catch defects (a click, an unstable filter, a stuck note, a lopsided bass): they do not
judge the sound.
"""
import argparse
import math
import os
import shlex
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wavstats as ws  # noqa: E402

SPREAD, CUTOFF, RESONANCE, PUNCH, ATTACK, DECAY, SUSTAIN, RELEASE = range(8)


def exponential(low, high):
    return lambda plain: math.log(plain / low) / math.log(high / low)


# Plain value to normalized value, as in plugins/zacken/ZackenParams.h.
NORMALIZE = {
    CUTOFF: exponential(20.0, 20000.0),
    ATTACK: exponential(0.001, 5.0),
    DECAY: exponential(0.005, 10.0),
    RELEASE: exponential(0.005, 10.0),
    SUSTAIN: math.sqrt,
}

failures = []


def check(condition, message):
    if not condition:
        failures.append(message)
        print(f"    FAILED: {message}")


class Renderer:
    def __init__(self, args):
        self.command = shlex.split(args.launcher) + [os.path.join(args.build, "bin/Release/vst3render")]
        self.plugin = os.path.join(args.build, "VST3/Release/Zacken.vst3")
        self.out = args.out
        os.makedirs(self.out, exist_ok=True)

    def render(self, name, notes, params=None, seconds=4.0, rate=48000, automation=(), extra=()):
        """notes: (pitch, start, length, velocity). params: {id: plain value}.
        automation: (id, plain value, time). Returns (rate, samples)."""
        path = os.path.join(self.out, name + ".wav")
        points = [f"{i}={NORMALIZE.get(i, float)(v):.6f}" for i, v in (params or {}).items()]
        points += [f"{i}={NORMALIZE.get(i, float)(v):.6f}@{t}" for i, v, t in automation]
        command = self.command + ["--out", path, "--rate", str(rate), "--seconds", str(seconds), "--block", "128",
                                  *extra, "--plugin", self.plugin]
        if points:
            command += ["--params", ",".join(points)]
        command += ["--notes", ",".join(f"{p}:{s}:{l}:{v}" for p, s, l, v in notes)]
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            check(False, f"{name}: vst3render exited with {result.returncode}: {result.stdout} {result.stderr}")
        return ws.read_wav(path)


def band(x, rate, low, high):
    """x with everything outside low..high Hz removed, by zeroing FFT bins. The Hann window keeps
    the cut ends of x from leaking into every band. Its level loss is made up for."""
    window = np.hanning(len(x)) / math.sqrt(0.375)
    spectrum = np.fft.rfft(x * window[:, None], axis=0)
    hz = np.fft.rfftfreq(len(x), 1.0 / rate)
    spectrum[(hz < low) | (hz > high)] = 0
    return np.fft.irfft(spectrum, n=len(x), axis=0)


def note_hz(pitch):
    return 440.0 * 2 ** ((pitch - 69) / 12)


def stereo_and_levels(r):
    print("\n== Levels and stereo image (48 kHz, default patch, velocity 1) ==")
    print("   side/mid: energy of (L-R)/2 relative to (L+R)/2.")
    print("   mono: level of the mono sum relative to the mean of the channels, overall and in the worst")
    print("   third-octave band. Independent left and right give -3 dB. A comb filter gives a deep band.")
    print(f"   {'scenario':<20}{'Spread':>7}{'peak dBFS':>11}{'RMS dBFS':>10}{'side/mid dB':>13}{'mono dB':>9}"
          f"{'worst band':>19}")
    scenarios = {
        "bass-a1": [(33, 0.1, 3.0, 1.0)],
        "bass-c2": [(36, 0.1, 3.0, 1.0)],
        "chord-c5": [(p, 0.1, 3.0, 1.0) for p in (72, 76, 79, 84)],
        "bass-and-chord": [(36, 0.1, 3.0, 1.0)] + [(p, 0.1, 3.0, 1.0) for p in (60, 64, 67, 72)],
    }

    def row(label, spread, x, rate, with_peak=True):
        peak, level = ws.levels(x)
        side, mono = ws.side_mid_db(x), ws.mono_loss_db(x)
        dip, at = ws.mono_band_dip_db(x, rate)
        peak_text = f"{peak:.1f}" if with_peak else ""
        print(f"   {label:<20}{spread:>7}{peak_text:>11}{level:>10.1f}{side:>13.1f}"
              f"{mono:>9.2f}{dip:>9.2f} at {at:>5.0f} Hz")
        return side, mono, dip

    for name, notes in scenarios.items():
        for spread in (0.0, 0.5, 1.0):
            rate, x = r.render(f"{name}-spread{int(spread * 100):03d}", notes, {SPREAD: spread})
            held = ws.segment(x, rate, 0.4, 3.0)
            side, mono, dip = row(name, f"{spread:.1f}", held, rate)
            if name in ("bass-a1", "bass-c2"):
                check(side < -40, f"{name} at Spread {spread}: a bass note is not centered ({side:.1f} dB)")
            check(mono > -3.0 and dip > -6.0,
                  f"{name} at Spread {spread}: the mono sum loses {-mono:.2f} dB, {-dip:.2f} dB in one band")
            if name == "bass-and-chord":
                low_side = row("  below 200 Hz", "", band(held, rate, 20, 200), rate, False)[0]
                row("  above 200 Hz", "", band(held, rate, 200, 20000), rate, False)
                check(low_side < -40, f"bass-and-chord at Spread {spread}: the range below 200 Hz is wide")

    print("\n== A held bass note: how far the level of its fundamental moves in 12 s ==")
    print("   Two detuned saws cancel their fundamental when their phases are opposite.")
    print(f"   {'note':<10}{'Spread':>7}{'range dB':>10}{'lowest, relative to the start, dB':>36}")
    for pitch in (33, 45, 57):
        for spread in (0.0, 0.5, 1.0):
            rate, x = r.render(f"held-note{pitch}-spread{int(spread * 100):03d}", [(pitch, 0.1, 12.5, 1.0)],
                               {SPREAD: spread, SUSTAIN: 1.0, PUNCH: 0.0}, seconds=13.0)
            mono = ws.segment(x, rate, 0.5, 12.5).sum(axis=1)
            moved, lowest = ws.tone_level_range_db(mono, rate, note_hz(pitch))
            print(f"   {pitch:<10}{spread:>7.1f}{moved:>10.1f}{lowest:>36.1f}")
            if pitch == 33:
                check(lowest > -9.0, f"note {pitch} at Spread {spread}: the fundamental drops by {-lowest:.1f} dB")

    print("\n== Eight voices at velocity 1, Spread 1, filter open ==")
    notes = [(p, 0.1, 3.0, 1.0) for p in (36, 43, 48, 55, 60, 64, 67, 72)]
    rate, x = r.render("eight-voices-open", notes, {SPREAD: 1.0, CUTOFF: 20000.0, SUSTAIN: 1.0})
    peak, level = ws.levels(x)
    print(f"   peak {peak:.2f} dBFS, RMS {level:.1f} dBFS")
    check(peak <= 0.0, f"eight voices: the output exceeds 0 dBFS ({peak:.2f})")


def aliasing(r):
    print("\n== Aliasing: one note, Spread 0, filter open, no resonance ==")
    print("   non-harmonic: all energy below 18 kHz that is not on a harmonic of the note, relative to the")
    print("   harmonics below 18 kHz. strongest: the largest such component, relative to the fundamental.")
    print(f"   {'rate':>7}{'note':>6}{'Hz':>8}{'non-harmonic dB':>17}{'strongest dBc':>15}{'at Hz':>9}")
    patch = {SPREAD: 0.0, CUTOFF: 20000.0, RESONANCE: 0.0, PUNCH: 0.0, SUSTAIN: 1.0, ATTACK: 0.001}
    for rate in (44100, 48000, 96000):
        for pitch in (72, 84, 96, 108, 120):
            _, x = r.render(f"alias-{rate}-note{pitch}", [(pitch, 0.05, 2.5, 1.0)], patch, seconds=3.0, rate=rate)
            steady = ws.segment(x, rate, 0.5, 2.4)[:, 0]
            total, worst, at = ws.inharmonic(steady, rate, note_hz(pitch), highest=18000.0)
            print(f"   {rate:>7}{pitch:>6}{note_hz(pitch):>8.0f}{total:>17.1f}{worst:>15.1f}{at:>9.0f}")
            check(total < -50, f"aliasing at {rate} Hz, note {pitch}: {total:.1f} dB")


def clicks(r):
    print("\n== Clicks: the largest sample-to-sample step around an event, relative to the largest step ==")
    print("   of the steady tone (1.0: no faster than the tone itself moves). A discontinuity gives 10 or more.")

    def ratio(x, rate, at, steady):
        reference = ws.max_jump(ws.segment(x, rate, *steady))
        return ws.max_jump(ws.segment(x, rate, at - 0.002, at + 0.03)) / max(reference, 1e-9)

    # A dark, low tone moves slowly, so a step stands out.
    dark = {SPREAD: 0.0, CUTOFF: 150.0, RESONANCE: 0.0, PUNCH: 0.0, SUSTAIN: 1.0}
    for label, attack, release in (("default envelope", 0.004, 0.45), ("fastest envelope", 0.001, 0.005)):
        rate, x = r.render(f"click-{label.split()[0]}", [(33, 0.5, 1.5, 1.0)],
                           {**dark, ATTACK: attack, RELEASE: release}, seconds=3.0)
        on, off = ratio(x, rate, 0.5, (1.0, 1.9)), ratio(x, rate, 2.0, (1.0, 1.9))
        print(f"   {label:<34} note-on {on:5.2f}   note-off {off:5.2f}")
        check(on < 5 and off < 5, f"click with the {label}: {on:.1f} / {off:.1f}")

    # Eight held notes, then four more: each one takes a voice that still sounds.
    held = [(p, 0.2, 3.0, 1.0) for p in (33, 36, 40, 43, 45, 48, 52, 55)]
    more = [(p, 1.0 + 0.3 * i, 1.0, 1.0) for i, p in enumerate((38, 41, 47, 50))]
    rate, x = r.render("click-steal", held + more, {**dark, ATTACK: 0.004, RELEASE: 0.45}, seconds=4.0)
    worst = max(ratio(x, rate, 1.0 + 0.3 * i, (0.6, 0.95)) for i in range(4))
    print(f"   {'voice stealing (4 times)':<34} worst   {worst:5.2f}")
    check(worst < 5, f"click on voice stealing: {worst:.1f}")

    # The same key again while its release still sounds.
    again = [(33, 0.5, 0.5, 1.0), (33, 1.1, 0.5, 1.0), (33, 1.7, 0.5, 1.0)]
    rate, x = r.render("click-retrigger", again, {**dark, ATTACK: 0.004, RELEASE: 2.0}, seconds=4.0)
    worst = max(ratio(x, rate, t, (0.7, 0.95)) for t in (1.1, 1.7))
    print(f"   {'same key during its release':<34} worst   {worst:5.2f}")
    check(worst < 5, f"click on retrigger: {worst:.1f}")

    # Knob jumps while a chord sounds: the smoothing must hide them.
    chord = [(p, 0.2, 3.0, 1.0) for p in (48, 55, 60, 64)]
    jumps = [(CUTOFF, 6000.0, 1.0), (SPREAD, 1.0, 1.5), (RESONANCE, 0.9, 2.0), (SUSTAIN, 0.1, 2.5)]
    rate, x = r.render("click-knobs", chord, {SPREAD: 0.0, CUTOFF: 200.0, PUNCH: 0.0, SUSTAIN: 1.0},
                       seconds=4.0, automation=jumps)
    for (_, _, t), label in zip(jumps, ("Cutoff 200 Hz to 6 kHz", "Spread 0 to 100 %", "Resonance to 90 %",
                                        "Sustain to -40 dB")):
        value = ratio(x, rate, t, (t + 0.2, t + 0.45))
        print(f"   {'knob jump: ' + label:<34} ratio   {value:5.2f}")
        check(value < 5, f"click on a knob jump ({label}): {value:.1f}")


def stability(r):
    print("\n== Filter at Resonance 100 % and Punch 100 %: peak while held, and level 1 s after release ==")
    print(f"   {'rate':>7}{'cutoff':>9}{'peak dBFS':>11}{'tail dBFS':>11}")
    notes = [(24, 0.1, 1.0, 1.0), (60, 0.1, 1.0, 1.0), (108, 0.1, 1.0, 1.0), (127, 0.3, 0.8, 1.0)]
    for rate in (44100, 48000, 96000):
        for cutoff in (20.0, 630.0, 20000.0):
            patch = {SPREAD: 1.0, CUTOFF: cutoff, RESONANCE: 1.0, PUNCH: 1.0, SUSTAIN: 1.0, RELEASE: 0.2}
            _, x = r.render(f"resonance-{rate}-cutoff{int(cutoff)}", notes, patch, seconds=3.0, rate=rate)
            peak = ws.levels(x)[0]
            tail = ws.levels(ws.segment(x, rate, 2.3, 3.0))[1]
            print(f"   {rate:>7}{cutoff:>9.0f}{peak:>11.2f}{tail:>11.1f}")
            check(np.isfinite(x).all() and peak <= 0.0, f"resonance at {rate} Hz, cutoff {cutoff}: peak {peak:.2f}")
            check(tail < -100, f"resonance at {rate} Hz, cutoff {cutoff}: the filter still sounds after release")

    # A short note ends while Punch still moves its filter, and the other voice of its pair plays on.
    patch = {RESONANCE: 0.8, PUNCH: 1.0, RELEASE: 0.02}
    _, x = r.render("idle-voice-beside-held-note", [(36, 0.0, 0.1, 1.0), (48, 0.05, 3.0, 1.0)], patch, seconds=4.0)
    tail = ws.levels(ws.segment(x, 48000, 3.5, 4.0))[1]
    print(f"   a note that ends beside a held note: {'finite' if np.isfinite(x).all() else 'NOT FINITE'}, "
          f"tail {tail:.1f} dBFS")
    check(np.isfinite(x).all() and tail < -100, "the filter of an ended note runs on beside a held note")


def sample_rates(r):
    print("\n== The same chord at each sample rate (default patch): level per band, dBFS ==")
    bands = ((20, 200), (200, 1000), (1000, 4000), (4000, 16000))
    print(f"   {'rate':>7}{'RMS':>8}" + "".join(f"{f'{a}-{b} Hz':>15}" for a, b in bands) + f"{'side/mid dB':>13}")
    rows = []
    for rate in (44100, 48000, 96000):
        _, x = r.render(f"rate-{rate}", [(p, 0.1, 3.0, 0.8) for p in (48, 60, 64, 67)], rate=rate)
        held = ws.segment(x, rate, 0.2, 1.2)
        rows.append([ws.levels(held)[1]] + [ws.levels(band(held, rate, a, b))[1] for a, b in bands])
        print(f"   {rate:>7}{rows[-1][0]:>8.2f}" + "".join(f"{v:>15.1f}" for v in rows[-1][1:])
              + f"{ws.side_mid_db(held):>13.1f}")
    spread = max(abs(a - b) for row in rows for a, b in zip(row, rows[0]))
    check(spread < 1.0, f"the sound depends on the sample rate: a band differs by {spread:.1f} dB")


def block_sizes(r):
    print("\n== The same notes rendered in blocks of 16, 128 and 1024 frames ==")
    notes = [(36, 0.1013, 1.0, 1.0), (60, 0.1502, 1.0, 0.7), (67, 0.3333, 0.5, 0.9)]
    renders = [r.render(f"block-{size}", notes, seconds=2.5, extra=("--block", str(size)))[1]
               for size in (16, 128, 1024)]
    for size, x in zip((16, 1024), (renders[0], renders[2])):
        difference = ws.db(np.abs(x - renders[1]).max())
        print(f"   block {size:>4} against block 128: the largest difference is {difference:.1f} dBFS")
        check(difference < -100, f"the output depends on the block size ({size}: {difference:.1f} dBFS)")


def note_matching(r):
    print("\n== Note-offs: with VST3 note IDs and by pitch only, the same key twice at once ==")
    notes = [(60, 0.1, 1.0, 1.0), (60, 0.3, 1.0, 1.0), (64, 0.2, 0.01, 1.0), (67, 0.5, 0.5, 0.3)]
    for label, extra in (("by pitch", ()), ("with note IDs", ("--note-ids",))):
        rate, x = r.render("noteoff-" + label.split()[-1].lower(), notes, {RELEASE: 0.1}, seconds=3.0, extra=extra)
        tail = ws.levels(ws.segment(x, rate, 2.0, 3.0))[1]
        print(f"   {label:<16} level 0.6 s after the last note-off: {tail:.1f} dBFS")
        check(tail < -100, f"a note still sounds after its note-off ({label})")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build/maschine-plus")
    parser.add_argument("--out", default="/tmp/zacken-renders")
    parser.add_argument("--launcher", default="")
    renderer = Renderer(parser.parse_args())

    stereo_and_levels(renderer)
    aliasing(renderer)
    clicks(renderer)
    stability(renderer)
    sample_rates(renderer)
    block_sizes(renderer)
    note_matching(renderer)

    print(f"\nThe renders are in {renderer.out}.")
    if failures:
        print(f"{len(failures)} check(s) FAILED:")
        for message in failures:
            print("  " + message)
    else:
        print("All checks passed.")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
