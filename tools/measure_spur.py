#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

"""Renders Spur in a set of test scenarios with vst3render and prints measurements of each.

    python3 tools/measure_spur.py [--build build/maschine-plus] [--out /tmp/spur-renders]
                                  [--launcher "<command>"]

--launcher goes in front of vst3render, as for measure_zacken.py.

The renders stay in the output folder: the test signals as in-*.wav, Spur's output for each
check, and Zacken played through Spur as zacken-*.wav. Needs numpy. The exit status is 1 if a check
fails. The checks catch defects (a click, a loop that does not decay, a repeat off its time).
They do not judge the sound.
"""
import argparse
import math
import os
import shlex
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure_zacken as zacken  # noqa: E402
import wavstats as ws  # noqa: E402

TIME, FEEDBACK, DIFFUSION, WIDTH, DRIFT, TONE, DUCK, MIX = range(8)

# Plain value to normalized value, as in plugins/spur/SpurParams.h. Time is in milliseconds.
NORMALIZE = {
    TIME: zacken.exponential(20.0, 2000.0),
    FEEDBACK: lambda plain: plain / 0.96,
    TONE: zacken.exponential(500.0, 18000.0),
}

# Spur with everything off that changes the wet signal: one clean repeat, wet only.
PLAIN = {TIME: 320.0, FEEDBACK: 0.0, DIFFUSION: 0.0, WIDTH: 1.0, DRIFT: 0.0, TONE: 18000.0, DUCK: 0.0, MIX: 1.0}

# A short, centered stab on Zacken: Spread 0 is mono, and the envelope ends before the first repeat.
STAB = {zacken.SPREAD: 0.0, zacken.PUNCH: 0.6, zacken.DECAY: 0.12, zacken.SUSTAIN: 0.0, zacken.RELEASE: 0.06}
STAB_NOTES = [(p, 0.1, 0.1, 1.0) for p in (48, 55, 60, 64)]

failures = []


def check(condition, message):
    if not condition:
        failures.append(message)
        print(f"    FAILED: {message}")


def points(normalize, params, automation):
    text = [f"{i}={normalize.get(i, float)(v):.9f}" for i, v in (params or {}).items()]
    text += [f"{i}={normalize.get(i, float)(v):.9f}@{t:.6f}" for i, v, t in automation]
    return ",".join(text)


class Renderer:
    def __init__(self, args):
        self.command = shlex.split(args.launcher) + [os.path.join(args.build, "bin/Release/vst3render")]
        self.spur = os.path.join(args.build, "VST3/Release/Spur.vst3")
        self.zacken = os.path.join(args.build, "VST3/Release/Zacken.vst3")
        self.out = args.out
        os.makedirs(self.out, exist_ok=True)

    def signal(self, name, rate, x):
        """Writes a test signal and returns its path. x: one channel, or an array (frames, 2)."""
        x = np.asarray(x, dtype=np.float64)
        if x.ndim == 1:
            x = np.stack([x, x], axis=1)
        path = os.path.join(self.out, f"in-{name}.wav")
        ws.write_wav(path, rate, x)
        return path

    def render(self, name, params=None, source=None, notes=None, zacken_params=None, seconds=4.0, rate=48000,
               automation=(), block=128, extra=()):
        """Spur with `params` ({id: plain value}, on top of the defaults) and `automation`
        ((id, plain value, time)). The input is the file `source`, or Zacken playing `notes` with
        `zacken_params`. Returns (rate, samples, the text that vst3render printed)."""
        path = os.path.join(self.out, name + ".wav")
        command = self.command + ["--out", path, "--rate", str(rate), "--seconds", str(seconds),
                                  "--block", str(block), *extra]
        if source:
            command += ["--in", source]
        else:
            command += ["--plugin", self.zacken, "--notes", ",".join(f"{p}:{s}:{l}:{v}" for p, s, l, v in notes)]
            if zacken_params:
                command += ["--params", points(zacken.NORMALIZE, zacken_params, ())]
        command += ["--plugin", self.spur]
        if params or automation:
            command += ["--params", points(NORMALIZE, params, automation)]
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            check(False, f"{name}: vst3render exited with {result.returncode}: {result.stdout} {result.stderr}")
        return (*ws.read_wav(path), result.stdout)


def impulse(rate, seconds, at=0.01):
    x = np.zeros(int(seconds * rate))
    x[int(at * rate)] = 1.0
    return x


def noise(rate, seconds, level_db, seed=1, stereo=False):
    random = np.random.default_rng(seed)
    x = random.uniform(-1.0, 1.0, (int(seconds * rate), 2 if stereo else 1))
    return (x if stereo else x[:, 0]) * 10 ** (level_db / 20)


def sine(rate, seconds, hz, level_db):
    return 10 ** (level_db / 20) * np.sin(2 * np.pi * hz * np.arange(int(seconds * rate)) / rate)


def padded(x, rate, seconds):
    """x followed by silence, `seconds` long in all."""
    out = np.zeros((int(seconds * rate),) + x.shape[1:])
    out[:len(x)] = x
    return out


def third_octave_levels(x, rate, low=100.0, high=16000.0):
    """The level of one channel in each third-octave band, in dB."""
    spectrum = np.abs(np.fft.rfft(x)) ** 2
    hz = np.fft.rfftfreq(len(x), 1.0 / rate)
    centers, levels = [], []
    center = low
    while center <= high:
        inside = (hz >= center * 2 ** (-1 / 6)) & (hz < center * 2 ** (1 / 6))
        centers.append(center)
        levels.append(10 * np.log10(spectrum[inside].sum() + 1e-30))
        center *= 2 ** (1 / 3)
    return np.array(centers), np.array(levels)


def single_repeat(r):
    print("\n== Feedback 0: a mono impulse gives one repeat, at Time, centered ==")
    print("   Mix 100 %, Duck 0 %. The other settings are the defaults, except where stated.")
    print("   repeat at: the center of the repeat's samples, per side. sum: of those samples (the input is 1).")
    print("   A drifting tap is between two samples, and the interpolation spreads the impulse over four.")
    print(f"   {'case':<28}{'rate':>7}{'Time ms':>9}{'repeat at ms L':>16}{'R':>10}{'sum L':>9}{'R':>9}{'all else dBFS':>15}")
    cases = [("defaults", {}, 48000, 320.0, ()),
             ("defaults", {}, 48000, 20.0, ()),
             ("defaults", {}, 48000, 2000.0, ()),
             ("defaults", {}, 44100, 137.0, ()),
             ("defaults", {}, 96000, 320.0, ()),
             ("Drift 0 %, Diffusion 100 %", {DRIFT: 0.0, DIFFUSION: 1.0}, 48000, 320.0, ()),
             ("Drift 0 %, mono input bus", {DRIFT: 0.0}, 48000, 320.0, ("--mono-in",))]
    for index, (label, params, rate, time, extra) in enumerate(cases):
        at = 0.01
        source = r.signal(f"impulse-{rate}", rate, impulse(rate, 3.0, at))
        _, x, _ = r.render(f"single-repeat-{index}", {FEEDBACK: 0.0, DUCK: 0.0, MIX: 1.0, TIME: time, **params},
                           source, seconds=3.0, rate=rate, extra=extra)
        expected = int(at * rate) + int(round(time * rate / 1000))
        reach = int(0.0005 * rate)   # the default Drift of 15 % moves a tap by up to 0.3 ms
        piece = x[expected - reach:expected + reach + 1]
        center = (piece * np.arange(-reach, reach + 1)[:, None]).sum(axis=0) / piece.sum(axis=0)
        where = (expected - int(at * rate) + center) * 1000.0 / rate
        total = piece.sum(axis=0)
        rest = x.copy()
        rest[expected - reach:expected + reach + 1] = 0
        rest_db = ws.db(np.abs(rest).max())
        print(f"   {label:<28}{rate:>7}{time:>9.0f}{where[0]:>16.3f}{where[1]:>10.3f}{total[0]:>9.5f}{total[1]:>9.5f}"
              f"{rest_db:>15.1f}")
        name = f"single repeat ({label}, {rate} Hz, {time} ms)"
        check(np.abs(where - time).max() < 0.32, f"{name}: the repeat is at {where} ms")
        check(np.abs(total - 1.0).max() < 1e-3, f"{name}: the repeat has the level {total}")
        check(rest_db < -120, f"{name}: more than one repeat ({rest_db:.1f} dBFS)")
        if params.get(DRIFT) == 0.0:
            check(x[expected, 0] == 1.0 and x[expected, 1] == 1.0 and np.count_nonzero(x) == 2,
                  f"{name}: without drift the repeat is not the input sample itself")


def diffusion(r):
    print("\n== Drift 0 %, Feedback 70 %: Diffusion leaves the first repeat as it is and changes the later ones ==")
    print("   A mono noise burst of 20 ms, Time 500 ms, Tone 18 kHz, Width 100 %, wet only. Each repeat is")
    print("   measured in the window of one Time around it. Level: relative to the same repeat at Diffusion 0 %.")
    print("   80 % within: the shortest time span that holds 80 % of the repeat's energy.")
    rate, time = 48000, 0.5
    burst = noise(rate, 0.02, -6.0)
    source = r.signal("burst", rate, padded(burst, rate, 4.0))
    renders = {}
    for amount in (0.0, 0.35, 0.5, 1.0):
        _, renders[amount], _ = r.render(f"diffusion-{int(amount * 100):03d}",
                                         {**PLAIN, TIME: time * 1000, FEEDBACK: 0.7, DIFFUSION: amount}, source)

    def window(x, n):
        return x[int((n - 0.5) * time * rate):int((n + 0.5) * time * rate)]

    def span_ms(x, share=0.8):
        energy = np.cumsum(x[:, 0] ** 2 + x[:, 1] ** 2)
        need = share * energy[-1]
        ends = np.searchsorted(energy, energy + need)
        ok = ends < len(energy)
        return (ends[ok] - np.arange(len(energy))[ok]).min() * 1000.0 / rate

    print(f"   {'Diffusion':<11}{'repeat':>7}{'level dB':>10}{'side/mid dB':>13}{'L = R':>8}{'80 % within ms':>16}")
    for amount, x in renders.items():
        for n in (1, 2, 3, 5):
            w, reference = window(x, n), window(renders[0.0], n)
            level = ws.db(ws.rms(w)) - ws.db(ws.rms(reference))
            same = bool((w[:, 0] == w[:, 1]).all())
            side = ws.side_mid_db(w)
            print(f"   {amount * 100:>6.0f} %   {n:>7}{level:>10.2f}{side:>13.1f}{'yes' if same else 'no':>8}"
                  f"{span_ms(w):>16.1f}")
            if n == 1:
                check(same and np.array_equal(w, reference),
                      f"Diffusion {amount}: the first repeat differs from the one at Diffusion 0")
            else:
                check(abs(level) < 0.2, f"Diffusion {amount}: repeat {n} changes its level by {level:.2f} dB")
                if amount > 0:
                    check(side > -20 and span_ms(w) > span_ms(reference) + 2.5,
                          f"Diffusion {amount}: repeat {n} is not spread")
                else:
                    check(same, "Diffusion 0: a later repeat of a mono input is not mono")

    print("\n   The level of repeat 2 relative to repeat 1 per third-octave band, 100 Hz to 16 kHz: the spread of")
    print("   the bands around their mean. The loop's filters are taken out by the difference to Diffusion 0 %.")

    def per_pass(x):
        return third_octave_levels(window(x, 2)[:, 0], rate)[1] - third_octave_levels(window(x, 1)[:, 0], rate)[1]

    for amount in (0.35, 0.5, 1.0):
        ripple = per_pass(renders[amount]) - per_pass(renders[0.0])
        print(f"   Diffusion {amount * 100:>3.0f} %: {ripple.min():+.2f} to {ripple.max():+.2f} dB")
        check(np.abs(ripple).max() < 1.0, f"Diffusion {amount}: a band of the second repeat is off by {ripple}")

    # A linear blend, as a model: out = (1 - d) in + d allpass(in), with the three
    # left all-passes at the coefficient 0.5.
    print("\n   For comparison, a linear blend of the loop signal before and after three all-passes with the")
    print("   coefficient 0.5 (not what Spur does, see SpurEngine.h), per trip around the loop, 100 Hz to 16 kHz:")
    hz = np.linspace(100.0, 16000.0, 400000)
    z = np.exp(-2j * np.pi * hz / rate)
    allpass = np.ones(len(hz), dtype=complex)
    for ms in (5, 11, 17):
        delay = z ** round(ms * rate / 1000)
        allpass *= (delay - 0.5) / (1 - 0.5 * delay)
    for amount in (0.35, 0.5):
        gain = np.abs(1 - amount + amount * allpass) ** 2
        dips = np.count_nonzero((gain[1:-1] < gain[:-2]) & (gain[1:-1] < gain[2:]) & (gain[1:-1] < 0.5))
        print(f"   blend {amount * 100:.0f} %: mean level {10 * np.log10(gain.mean()):+.1f} dB, deepest dip "
              f"{10 * np.log10(gain.min()):+.1f} dB, {dips} dips of more than 3 dB, "
              f"one per {(hz[-1] - hz[0]) / max(dips, 1):.0f} Hz")


def width_and_mix(r):
    print("\n== Width and Mix ==")
    rate = 48000
    stereo = padded(noise(rate, 1.0, -12.0, seed=2, stereo=True), rate, 4.0)
    source = r.signal("stereo-noise", rate, stereo)
    lively = {FEEDBACK: 0.7, DIFFUSION: 1.0, DRIFT: 1.0, DUCK: 0.5}

    _, x, _ = r.render("width-000", {**lively, WIDTH: 0.0, MIX: 1.0}, source)
    difference = ws.db(np.abs(x[:, 0] - x[:, 1]).max())
    print(f"   Width 0 %, stereo input, Diffusion and Drift 100 %, wet only: largest L - R {difference:.1f} dBFS, "
          f"wet level {ws.levels(x)[1]:.1f} dBFS")
    check(difference <= -240 and ws.levels(x)[1] > -40, f"Width 0: the wet signal is not mono ({difference:.1f} dBFS)")

    for width in (0.5, 1.0):
        _, x, _ = r.render(f"width-{int(width * 100):03d}", {**PLAIN, WIDTH: width, TIME: 100.0}, source)
        wet = ws.segment(x, rate, 0.2, 1.0)
        dry = ws.segment(stereo, rate, 0.1, 0.9)
        change = ws.side_mid_db(wet) - ws.side_mid_db(dry)
        print(f"   Width {width * 100:.0f} %, one clean repeat of the stereo input: side/mid changes by {change:+.2f} dB "
              f"(expected {ws.db(width):+.2f})")
        check(abs(change - ws.db(width)) < 0.05, f"Width {width}: side/mid changes by {change:.2f} dB")

    _, x, _ = r.render("mix-000", {**lively, MIX: 0.0}, source)
    same = np.array_equal(x.astype(np.float32), stereo.astype(np.float32))
    print(f"   Mix 0 %: the output equals the input bit for bit: {'yes' if same else 'no'}")
    check(same, "Mix 0: the output is not the dry signal")

    click = r.signal("impulse-48000", rate, impulse(rate, 3.0))
    print(f"   {'Mix':<8}{'dry gain':>10}{'wet gain':>10}{'expected':>20}{'power sum':>11}")
    for mix in (0.0, 0.28, 0.5, 1.0):
        _, x, _ = r.render(f"mix-impulse-{int(mix * 100):03d}", {**PLAIN, MIX: mix}, click, seconds=1.0)
        dry, wet = x[int(0.01 * rate), 0], x[int(0.33 * rate), 0]
        want = (math.cos(0.5 * math.pi * mix), math.sin(0.5 * math.pi * mix))
        print(f"   {mix * 100:>3.0f} %   {dry:>10.5f}{wet:>10.5f}{want[0]:>12.5f}{want[1]:>8.5f}{dry * dry + wet * wet:>11.5f}")
        check(abs(dry - want[0]) < 1e-5 and abs(wet - want[1]) < 1e-5, f"Mix {mix}: gains {dry}, {wet}")
        if mix in (0.0, 1.0):
            check(dry == 1.0 - mix and wet == mix, f"Mix {mix}: an end of the crossfade is not exact")


def ducking(r):
    print("\n== Duck: the reduction of the wet signal against the input level ==")
    print("   A 440 Hz sine, one clean repeat, wet only. Reduction: the wet level against the input level,")
    print("   after the detector has settled.")
    rate = 48000
    print(f"   {'input dBFS':<12}" + "".join(f"{f'Duck {d * 100:.0f} %':>12}" for d in (0.2, 0.5, 1.0)))
    for level in (-40.0, -30.0, -24.0, -18.0, -12.0, -6.0, 0.0):
        source = r.signal(f"sine-{int(-level):02d}", rate, sine(rate, 3.0, 440.0, level))
        row = []
        for amount in (0.2, 0.5, 1.0):
            _, x, _ = r.render(f"duck-{int(amount * 100):03d}-level{int(-level):02d}",
                               {**PLAIN, TIME: 100.0, DUCK: amount}, source, seconds=3.0)
            row.append(ws.levels(ws.segment(x, rate, 2.0, 3.0))[1] - (level - 3.01))
        print(f"   {level:<12.0f}" + "".join(f"{v:>12.2f}" for v in row))
        if level <= -30.0:
            check(abs(row[2]) < 0.3, f"Duck 100 % reduces an input at {level} dBFS by {-row[2]:.2f} dB")
        if level >= -6.0:
            check(all(abs(v + 18.0 * d) < 0.5 for v, d in zip(row, (0.2, 0.5, 1.0))),
                  f"Duck at {level} dBFS: reductions {row}, expected 3.6, 9 and 18 dB")

    print("\n   The loop is not ducked. Four noise bursts 250 ms apart, Feedback 80 %, Time 250 ms, wet only:")
    bursts = np.zeros(int(6.0 * rate))
    for n in range(4):
        start = int((0.1 + 0.25 * n) * rate)
        bursts[start:start + int(0.12 * rate)] = noise(rate, 0.12, -6.0, seed=3 + n)
    source = r.signal("bursts", rate, bursts)
    base = {**PLAIN, TIME: 250.0, FEEDBACK: 0.8, DIFFUSION: 0.35, TONE: 5500.0}
    _, open_, _ = r.render("duck-loop-000", {**base, DUCK: 0.0}, source, seconds=6.0)
    _, ducked, _ = r.render("duck-loop-100", {**base, DUCK: 1.0}, source, seconds=6.0)
    during = ws.levels(ws.segment(ducked, rate, 0.6, 0.95))[1] - ws.levels(ws.segment(open_, rate, 0.6, 0.95))[1]
    print(f"   {'time s':<10}{'Duck 0 % dBFS':>15}{'Duck 100 % dBFS':>17}{'difference dB':>15}")
    for start in (0.6, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0):
        a = ws.levels(ws.segment(open_, rate, start, start + 0.25))[1]
        b = ws.levels(ws.segment(ducked, rate, start, start + 0.25))[1]
        print(f"   {start:<10.2f}{a:>15.1f}{b:>17.1f}{b - a:>15.2f}")
    late = ws.levels(ws.segment(ducked, rate, 4.0, 6.0))[1] - ws.levels(ws.segment(open_, rate, 4.0, 6.0))[1]
    check(during < -12, f"Duck 100 %: the wet signal is only {-during:.1f} dB lower while the input is loud")
    check(abs(late) < 0.1, f"Duck 100 %: the tail differs by {late:.2f} dB after the input: the loop was ducked")


def time_changes(r):
    print("\n== Time changes while a tone sounds: clicks and pitch ==")
    print("   A 1 kHz sine at -12 dBFS, Feedback 50 %, wet only. step: the largest sample-to-sample step during")
    print("   the change, relative to the largest step of the sine itself (a click gives 10 or more).")
    print("   off the tone: the energy farther than 150 Hz from 1 kHz, and above 3 kHz, relative to the total.")
    print("   A tap that moved through the delay line would shift the tone by up to 8 % (80 Hz) in the sweeps.")
    rate = 48000
    source = r.signal("sine-1k", rate, sine(rate, 8.0, 1000.0, -12.0))
    sweeps = {
        "sweep 320 to 80 ms in 2 s": [(TIME, 320.0 * (80.0 / 320.0) ** (i / 200), 2.0 + i * 0.01) for i in range(201)],
        "sweep 80 to 1000 ms in 2 s": [(TIME, 80.0 * (1000.0 / 80.0) ** (i / 200), 2.0 + i * 0.01) for i in range(201)],
        "jump 320 to 45 ms": [(TIME, 45.0, 2.0)],
        "jump 320 to 2000 ms": [(TIME, 2000.0, 2.0)],
        "jumps every 50 ms": [(TIME, 60.0 + 37.0 * (i * 7 % 11), 2.0 + i * 0.05) for i in range(40)],
    }
    print(f"   {'change':<30}{'step':>7}{'off the tone dB':>17}{'above 3 kHz dB':>16}{'level dB':>10}")
    for index, (label, automation) in enumerate(sweeps.items()):
        start = {TIME: automation[0][1]} if label.startswith("sweep") else {}
        _, x, _ = r.render(f"time-change-{index}", {**PLAIN, FEEDBACK: 0.5, DIFFUSION: 0.35, **start}, source,
                           seconds=8.0, automation=automation)
        steady = ws.segment(x, rate, 1.5, 1.95)
        moving = ws.segment(x, rate, 1.98, 4.3)
        step = ws.max_jump(moving) / ws.max_jump(steady)
        window = np.hanning(len(moving))
        spectrum = np.abs(np.fft.rfft(moving[:, 0] * window)) ** 2
        hz = np.fft.rfftfreq(len(moving), 1.0 / rate)
        off = 10 * np.log10(spectrum[np.abs(hz - 1000.0) > 150.0].sum() / spectrum.sum())
        high = 10 * np.log10(spectrum[hz > 3000.0].sum() / spectrum.sum() + 1e-30)
        level = ws.levels(moving)[1] - ws.levels(steady)[1]
        print(f"   {label:<30}{step:>7.2f}{off:>17.1f}{high:>16.1f}{level:>10.1f}")
        check(step < 2.0, f"Time change ({label}): a step {step:.1f} times as large as in the tone")
        check(high < -70, f"Time change ({label}): a click ({high:.1f} dB above 3 kHz)")
        check(off < -20, f"Time change ({label}): the tone moves away from its pitch ({off:.1f} dB)")


def knob_jumps(r):
    print("\n== Jumps of the other knobs while a low tone sounds: the largest step, relative to the tone's ==")
    rate = 48000
    source = r.signal("sine-110", rate, sine(rate, 6.0, 110.0, -12.0))
    jumps = [(FEEDBACK, 0.96, "Feedback 42 to 96 %"), (FEEDBACK, 0.0, "Feedback to 0 %"),
             (DIFFUSION, 1.0, "Diffusion 35 to 100 %"), (WIDTH, 0.0, "Width 65 to 0 %"),
             (DRIFT, 1.0, "Drift 15 to 100 %"), (TONE, 500.0, "Tone 5.5 kHz to 500 Hz"),
             (DUCK, 1.0, "Duck 20 to 100 %"), (MIX, 1.0, "Mix 28 to 100 %"), (MIX, 0.0, "Mix to 0 %")]
    automation = [(i, v, 1.0 + 0.5 * n) for n, (i, v, _) in enumerate(jumps)]
    _, x, _ = r.render("knob-jumps", {TIME: 100.0}, source, seconds=6.0, automation=automation)
    reference = ws.max_jump(ws.segment(x, rate, 0.7, 0.95))
    for (_, _, at), (_, _, label) in zip(automation, jumps):
        ratio = ws.max_jump(ws.segment(x, rate, at - 0.002, at + 0.1)) / reference
        print(f"   {label:<28}{ratio:>6.2f}")
        check(ratio < 3.0, f"knob jump ({label}): a step {ratio:.1f} times as large as in the tone")


def decay(r):
    print("\n== Feedback 96 %: the tail decays after the input stops ==")
    print("   A noise burst of 100 ms at -6 dBFS, Time 100 ms, wet only, 20 s. start: the level of the first")
    print("   second. per trip: the mean change of level per Time between 1 s and 9 s (Feedback alone gives")
    print("   -0.35 dB). -60 dB at: when the level, in windows of 250 ms, has fallen 60 dB below the start.")
    print("   DC: the mean of the last 5 s.")
    print(f"   {'rate':>7}{'Diffusion':>11}{'Drift':>7}{'Tone Hz':>9}{'start dBFS':>12}{'per trip dB':>13}"
          f"{'-60 dB at s':>13}{'end dBFS':>10}{'DC dBFS':>9}{'CPU %':>7}")
    cases = [(48000, d, 0.0, tone) for d in (0.0, 0.5, 1.0) for tone in (500.0, 3000.0, 18000.0)]
    cases += [(48000, 1.0, 1.0, 18000.0), (44100, 1.0, 0.0, 18000.0), (96000, 1.0, 0.0, 18000.0),
              (96000, 0.5, 1.0, 18000.0)]
    for rate, amount, drift, tone in cases:
        source = r.signal(f"noise-burst-{rate}", rate, padded(noise(rate, 0.1, -6.0, seed=5), rate, 1.0))
        _, x, text = r.render(f"decay-{rate}-diffusion{int(amount * 100):03d}-drift{int(drift * 100):03d}-tone{int(tone)}",
                              {**PLAIN, TIME: 100.0, FEEDBACK: 0.96, DIFFUSION: amount, DRIFT: drift, TONE: tone},
                              source, seconds=20.0, rate=rate, extra=("--bench",))
        size = rate // 4
        levels = np.array([ws.db(ws.rms(x[i:i + size])) for i in range(0, len(x) - size + 1, size)])
        start = ws.db(ws.rms(x[:rate]))
        below = np.nonzero(levels < start - 60)[0]
        reached = below[0] * 0.25 if len(below) else float("inf")
        per_trip = (levels[36] - levels[4]) / 80.0
        dc = ws.db(np.abs(x[-5 * rate:].mean(axis=0)).max())
        cpu = float(text.split("=")[-1].split("%")[0]) if "% of one core" in text else float("nan")
        print(f"   {rate:>7}{amount * 100:>9.0f} %{drift * 100:>5.0f} %{tone:>9.0f}{start:>12.1f}{per_trip:>13.2f}"
              f"{reached:>13.2f}{levels[-1]:>10.1f}{dc:>9.1f}{cpu:>7.2f}")
        label = f"decay at {rate} Hz, Diffusion {amount}, Drift {drift}, Tone {tone}"
        check(np.isfinite(x).all() and reached <= 18.0, f"{label}: not 60 dB down after 18 s")
        check(per_trip <= -0.34, f"{label}: {per_trip:.2f} dB per trip")
        check(np.all(np.diff(levels[4:]) < 0.5), f"{label}: the level rises again")
        check(dc < -100, f"{label}: DC of {dc:.1f} dBFS")

    print("\n   The longest Time, 2000 ms, Diffusion 100 %, Tone 18 kHz, 60 s: the level of each repeat")
    rate = 48000
    source = r.signal("noise-burst-48000", rate, padded(noise(rate, 0.1, -6.0, seed=5), rate, 1.0))
    _, x, _ = r.render("decay-time2000", {**PLAIN, TIME: 2000.0, FEEDBACK: 0.96, DIFFUSION: 1.0}, source, seconds=60.0)
    levels = [ws.db(ws.rms(x[int((2 * n - 1) * rate):int((2 * n + 1) * rate)])) for n in range(1, 30)]
    steps = np.diff(levels)
    print(f"   repeat 1: {levels[0]:.1f} dBFS, repeat 29: {levels[-1]:.1f} dBFS, change per repeat "
          f"{steps.max():.2f} to {steps.min():.2f} dB")
    check(steps.max() < -0.34, f"Time 2000 ms: a repeat is only {-steps.max():.2f} dB below the one before")

    print("\n   A full-scale input that never stops, at Feedback 96 %: 30 s of a 100 Hz square wave whose period")
    print("   divides Time (100 ms), so every repeat adds in phase. Wet only.")
    square = np.sign(sine(rate, 30.0, 100.0, 0.0) + 1e-9)
    source = r.signal("square", rate, padded(square, rate, 40.0))
    _, x, _ = r.render("decay-square", {**PLAIN, TIME: 100.0, FEEDBACK: 0.96, DIFFUSION: 0.35}, source, seconds=40.0)
    peak = ws.levels(x)[0]
    after = ws.levels(ws.segment(x, rate, 39.0, 40.0))[1]
    print(f"   peak {peak:+.1f} dBFS (the loop's clip allows +6.0), level 9 s after the input stops {after:.1f} dBFS")
    check(peak <= 6.03 and after < ws.levels(ws.segment(x, rate, 29.0, 30.0))[1] - 20, "the loop does not recover")


def drift(r):
    print("\n== Drift: the delay of each side over 60 s ==")
    print("   An impulse every 6 ms, Time 20 ms, Feedback 0 %, wet only. The delay of each repeat is the")
    print("   center of its interpolated samples. fastest: the largest change between two repeats, 6 ms")
    print("   apart, as the pitch shift that it gives a repeat. jerk: the largest change of that change,")
    print("   relative to it (a tap that jumped would give 1 or more).")
    rate = 48000
    train = np.zeros(60 * rate)
    starts = np.arange(int(0.01 * rate), len(train) - int(0.04 * rate), int(0.006 * rate))
    train[starts] = 1.0
    source = r.signal("impulse-train", rate, train)
    print(f"   {'Drift':<8}{'L ms':>18}{'R ms':>18}{'RMS L, R ms':>16}{'fastest cents':>15}{'jerk':>7}{'L against R':>13}")
    for amount in (0.0, 0.15, 1.0):
        _, x, _ = r.render(f"drift-{int(amount * 100):03d}", {**PLAIN, TIME: 20.0, DRIFT: amount}, source, seconds=60.0)
        deviation = np.zeros((len(starts), 2))
        for n, start in enumerate(starts):
            nominal = start + int(0.02 * rate)
            piece = x[nominal - 120:nominal + 121]
            deviation[n] = (piece * np.arange(-120, 121)[:, None]).sum(axis=0) / piece.sum(axis=0) * 1000.0 / rate
        step = np.abs(np.diff(deviation, axis=0)).max()
        cents = 1200.0 * math.log2(1.0 + step / 6.0)
        jerk = np.abs(np.diff(deviation, n=2, axis=0)).max() / max(step, 1e-12)
        correlation = np.corrcoef(deviation[:, 0], deviation[:, 1])[0, 1] if amount > 0 else 0.0
        low, high = deviation.min(axis=0), deviation.max(axis=0)
        spread = deviation.std(axis=0)
        print(f"   {amount * 100:>3.0f} %   {f'{low[0]:+.3f} to {high[0]:+.3f}':>18}{f'{low[1]:+.3f} to {high[1]:+.3f}':>18}"
              f"{f'{spread[0]:.3f}, {spread[1]:.3f}':>16}{cents:>15.1f}{jerk:>7.2f}{correlation:>13.2f}")
        check(np.abs(deviation).max() <= 2.0 * amount + 1e-9, f"Drift {amount}: a tap is {np.abs(deviation).max():.3f} ms off")
        if amount > 0:
            check(spread.min() > 0.15 * 2.0 * amount, f"Drift {amount}: the taps hardly move")
            check(jerk < 0.15, f"Drift {amount}: a tap jumps (jerk {jerk:.2f})")
            check(abs(correlation) < 0.5, f"Drift {amount}: left and right move together ({correlation:.2f})")
        else:
            check(np.abs(deviation).max() == 0.0, "Drift 0: the taps are not exact")


def with_zacken(r):
    print("\n== Zacken through Spur: a short, centered stab at Spur's defaults ==")
    print("   Zacken: Spread 0 %, Punch 60 %, Decay 120 ms, no sustain, four notes for 100 ms. Each repeat is")
    print("   measured in the 320 ms that start 40 ms before it. Mix 100 % and Duck 0 % for these rows, so that")
    print("   only the repeats are in the file. rise: the time in which a 5 ms RMS envelope goes from 10 % to")
    print("   90 % of its largest value. above 4 kHz, below 150 Hz: the energy there, relative to 200 Hz to 1 kHz.")
    rate, time = 48000, 0.32
    _, x, _ = r.render("zacken-stab-wet", {MIX: 1.0, DUCK: 0.0}, notes=STAB_NOTES, zacken_params=STAB, seconds=6.0)
    _, source, _ = r.render("zacken-stab-dry", {MIX: 0.0}, notes=STAB_NOTES, zacken_params=STAB, seconds=6.0)

    def measure(w):
        peak, level = ws.levels(w)
        size = int(0.005 * rate)
        envelope = np.sqrt(np.convolve((w ** 2).sum(axis=1), np.ones(size) / size, mode="same"))
        top = int(np.argmax(envelope))
        above = lambda share: int(np.argmax(envelope[:top + 1] >= share * envelope[top]))  # noqa: E731
        rise = (above(0.9) - above(0.1)) * 1000.0 / rate
        spectrum = (np.abs(np.fft.rfft(w * np.hanning(len(w))[:, None], axis=0)) ** 2).sum(axis=1)
        hz = np.fft.rfftfreq(len(w), 1.0 / rate)
        middle = spectrum[(hz > 200) & (hz < 1000)].sum()
        share = lambda inside: 10 * np.log10(spectrum[inside].sum() / middle)  # noqa: E731
        return peak, level, peak - level, rise, ws.side_mid_db(w), ws.mono_loss_db(w), share(hz > 4000), share(hz < 150)

    print(f"   {'':<10}{'peak dBFS':>10}{'RMS dBFS':>10}{'crest dB':>10}{'rise ms':>9}{'side/mid dB':>13}{'mono dB':>9}"
          f"{'above 4 kHz dB':>16}{'below 150 Hz dB':>17}")
    rows = []
    for n in range(0, 9):
        start = int((0.1 + n * time - 0.04) * rate)
        rows.append(measure((source if n == 0 else x)[start:start + int(time * rate)]))
        peak, level, crest, rise, side, mono, high, low = rows[-1]
        print(f"   {'Zacken' if n == 0 else f'repeat {n}':<10}{peak:>10.1f}{level:>10.1f}{crest:>10.1f}{rise:>9.1f}"
              f"{side:>13.1f}{mono:>9.2f}{high:>16.1f}{low:>17.1f}")
    check(abs(rows[1][2] - rows[0][2]) < 1.0 and abs(rows[1][3] - rows[0][3]) < 1.0,
          "the first repeat does not keep the transient of the stab")
    check(rows[1][4] < -15, f"the first repeat is not close to the center ({rows[1][4]:.1f} dB side/mid)")
    check(rows[2][4] > rows[1][4] + 6 and rows[3][4] > rows[2][4] and min(row[4] for row in rows[3:7]) > -9,
          "the repeats do not open into a stereo trail")
    check(rows[3][2] < rows[1][2] - 2 and rows[4][2] < rows[1][2] - 3 and min(rows[2][3], rows[3][3]) > rows[1][3] * 2,
          "the later repeats are not softer than the first")
    check(rows[2][6] < rows[1][6] and rows[4][6] < rows[2][6] - 2, "the later repeats are not darker than the first")
    check(rows[4][7] < rows[1][7], "the later repeats do not lose their lowest octave")

    print("\n   The same stab at Spur's defaults (Mix 28 %, Duck 20 %), and the trail after the first repeat")
    _, x, _ = r.render("zacken-stab-defaults", notes=STAB_NOTES, zacken_params=STAB, seconds=6.0)
    print("   in mono. Independent left and right signals lose 3 dB in every band. Drift moves the two taps")
    print("   apart, which puts a moving comb filter on the mono sum: the row without Drift is for comparison.")
    _, still, _ = r.render("zacken-stab-no-drift", {DRIFT: 0.0}, notes=STAB_NOTES, zacken_params=STAB, seconds=6.0)
    print(f"   peak {ws.levels(x)[0]:.1f} dBFS (Zacken alone {ws.levels(source)[0]:.1f} dBFS)")
    for label, y in (("Drift 15 %", x), ("Drift 0 %", still)):
        trail = ws.segment(y, rate, 0.1 + 1.5 * time, 6.0)
        dip, at = ws.mono_band_dip_db(trail, rate)
        print(f"   {label:<11} trail: side/mid {ws.side_mid_db(trail):.1f} dB, mono sum {ws.mono_loss_db(trail):+.2f} dB, "
              f"worst third-octave band {dip:+.2f} dB at {at:.0f} Hz")
        check(ws.mono_loss_db(trail) > -3.0 and dip > -9.0, f"the trail loses too much in mono ({label})")
    check(ws.levels(x)[0] <= ws.levels(source)[0] + 0.5, "Spur at its defaults raises the peak level")

    print("\n== Zacken through Spur: levels at Mix 100 % and Feedback 96 % ==")
    print("   Zacken at its defaults, eight notes at velocity 1.")
    chord = (36, 43, 48, 55, 60, 64, 67, 72)
    once = [(p, 0.1, 0.25, 1.0) for p in chord]
    often = [(p, 0.1 + 0.32 * n, 0.25, 1.0) for n in range(40) for p in chord]
    for label, notes, seconds in (("one stab", once, 12.0), ("a stab on every repeat for 12.8 s", often, 20.0)):
        _, dry, _ = r.render(f"zacken-loud-dry-{len(notes)}", {MIX: 0.0}, notes=notes, seconds=seconds)
        _, x, _ = r.render(f"zacken-loud-wet-{len(notes)}", {MIX: 1.0, FEEDBACK: 0.96}, notes=notes, seconds=seconds)
        peak = ws.levels(x)[0]
        print(f"   {label:<36} Zacken peak {ws.levels(dry)[0]:+.1f} dBFS, Spur peak {peak:+.1f} dBFS, "
              f"RMS of the last second {ws.levels(x[-rate:])[1]:.1f} dBFS")
        if len(notes) == len(once):
            check(peak <= 0.0, f"one stab at Feedback 96 %: the wet signal reaches {peak:+.1f} dBFS")
        else:
            check(peak <= 6.0, f"repeated stabs at Feedback 96 %: the wet signal reaches {peak:+.1f} dBFS")

    print("\n== Zacken through Spur: a phrase at the defaults of both, for listening ==")
    phrase = [(48, 0.0, 0.2, 1.0), (55, 0.0, 0.2, 0.9), (63, 0.0, 0.2, 0.9), (36, 0.64, 0.3, 1.0), (58, 1.28, 0.15, 0.8),
              (62, 1.28, 0.15, 0.8), (67, 1.6, 0.15, 0.7), (48, 2.56, 0.2, 1.0), (55, 2.56, 0.2, 0.9), (63, 2.56, 0.2, 0.9),
              (36, 3.2, 0.3, 1.0), (70, 3.84, 0.4, 0.8), (72, 4.48, 0.6, 0.8)]
    phrase = [(p, 0.1 + s, l, v) for p, s, l, v in phrase]
    for name, params in (("zacken-phrase-dry", {MIX: 0.0}), ("zacken-phrase-defaults", {}),
                         ("zacken-phrase-wash", {FEEDBACK: 0.75, DIFFUSION: 0.9, MIX: 0.45, TONE: 3500.0, DRIFT: 0.4}),
                         ("zacken-phrase-slap", {TIME: 110.0, FEEDBACK: 0.25, DIFFUSION: 0.6, MIX: 0.35})):
        _, x, _ = r.render(name, params, notes=phrase, seconds=12.0)
        peak, level = ws.levels(x)
        print(f"   {name + '.wav':<28} peak {peak:+.1f} dBFS, RMS {level:.1f} dBFS, side/mid {ws.side_mid_db(x):.1f} dB, "
              f"mono sum {ws.mono_loss_db(x):+.2f} dB")
        check(peak <= 0.0, f"{name}: peak {peak:+.1f} dBFS")


def rates_and_blocks(r):
    print("\n== The same Zacken stab through Spur at each sample rate: the level of the wet signal per band, dBFS ==")
    bands = ((20, 200), (200, 1000), (1000, 4000), (4000, 16000))
    print(f"   {'rate':>7}{'RMS':>8}" + "".join(f"{f'{a}-{b} Hz':>15}" for a, b in bands) + f"{'side/mid dB':>13}")
    rows = []
    for rate in (44100, 48000, 96000):
        _, x, _ = r.render(f"rate-{rate}", {MIX: 1.0, FEEDBACK: 0.7, DRIFT: 0.0}, notes=STAB_NOTES, zacken_params=STAB,
                           seconds=5.0, rate=rate)
        tail = ws.segment(x, rate, 0.7, 4.7)
        rows.append([ws.levels(tail)[1]] + [ws.levels(zacken.band(tail, rate, a, b))[1] for a, b in bands]
                    + [ws.side_mid_db(tail)])
        print(f"   {rate:>7}{rows[-1][0]:>8.2f}" + "".join(f"{v:>15.1f}" for v in rows[-1][1:-1]) + f"{rows[-1][-1]:>13.1f}")
    spread = max(abs(a - b) for row in rows for a, b in zip(row, rows[1]))
    check(spread < 1.5, f"the sound depends on the sample rate: a figure differs by {spread:.1f} dB")

    print("\n== The same input in blocks of 16, 128 and 1024 frames, all settings at their defaults ==")
    rate = 48000
    source = r.signal("stereo-noise", rate, padded(noise(rate, 1.0, -12.0, seed=2, stereo=True), rate, 4.0))
    renders = [r.render(f"block-{size}", {FEEDBACK: 0.8}, source, block=size)[1] for size in (16, 128, 1024)]
    for size, x in zip((16, 1024), (renders[0], renders[2])):
        difference = ws.db(np.abs(x - renders[1]).max())
        print(f"   block {size:>4} against block 128: the largest difference is {difference:.1f} dBFS")
        check(difference < -100, f"the output depends on the block size ({size}: {difference:.1f} dBFS)")


def state(r):
    print("\n== The saved state ==")
    path = os.path.join(r.out, "spur.state")
    source = r.signal("impulse-48000", 48000, impulse(48000, 3.0))
    r.render("state", {TIME: 500.0, FEEDBACK: 0.96, MIX: 1.0}, source, seconds=0.1, extra=())
    command = r.command + ["--out", os.path.join(r.out, "state.wav"), "--seconds", "0.1", "--in", source, "--plugin", r.spur,
                           "--params", points(NORMALIZE, {TIME: 500.0, FEEDBACK: 0.96, MIX: 1.0}, ()), "--state-out", path]
    subprocess.run(command, capture_output=True, text=True)
    data = open(path, "rb").read()
    count = int.from_bytes(data[8:12], "little")
    values = {int.from_bytes(data[12 + 12 * n:16 + 12 * n], "little"):
              float(np.frombuffer(data[16 + 12 * n:24 + 12 * n], dtype="<f8")[0]) for n in range(count)}
    print(f"   {len(data)} bytes, magic {data[:4]!r}, version {int.from_bytes(data[4:8], 'little')}, {count} entries")
    print("   " + ", ".join(f"{i}={v:.4f}" for i, v in sorted(values.items())))
    check(data[:4] == b"SPUR" and count == 8 and sorted(values) == list(range(8)), "the state does not hold 8 values")
    check(abs(values[TIME] - NORMALIZE[TIME](500.0)) < 1e-6 and values[FEEDBACK] == 1.0 and values[MIX] == 1.0,
          "the state does not hold the values that were set")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build/maschine-plus")
    parser.add_argument("--out", default="/tmp/spur-renders")
    parser.add_argument("--launcher", default="")
    renderer = Renderer(parser.parse_args())

    single_repeat(renderer)
    diffusion(renderer)
    width_and_mix(renderer)
    ducking(renderer)
    time_changes(renderer)
    knob_jumps(renderer)
    decay(renderer)
    drift(renderer)
    with_zacken(renderer)
    rates_and_blocks(renderer)
    state(renderer)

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
