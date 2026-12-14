# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

"""Measurements on stereo 32-bit float WAV files, as vst3render writes them. Needs numpy.

Used by measure_zacken.py and measure_spur.py. As a program it prints the level and stereo figures of each file:

    python3 tools/wavstats.py a.wav b.wav
"""
import struct
import sys

import numpy as np


def read_wav(path):
    """Returns (sample rate, array of shape (frames, 2))."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a WAV file")
    rate = channels = None
    i = 12
    while i + 8 <= len(data):
        tag, size = data[i:i + 4], struct.unpack("<I", data[i + 4:i + 8])[0]
        body = data[i + 8:i + 8 + size]
        if tag == b"fmt ":
            fmt, channels, rate, _, _, bits = struct.unpack("<HHIIHH", body[:16])
            if fmt != 3 or bits != 32 or channels != 2:
                raise ValueError(f"{path}: only stereo 32-bit float")
        elif tag == b"data":
            return rate, np.frombuffer(body, dtype="<f4").reshape(-1, 2).astype(np.float64)
        i += 8 + size + (size & 1)
    raise ValueError(f"{path}: no data chunk")


def write_wav(path, rate, x):
    """Writes an array of shape (frames, 2) as stereo 32-bit float."""
    body = np.asarray(x, dtype="<f4").tobytes()
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(body), b"WAVE", b"fmt ", 16, 3, 2, rate, rate * 8, 8,
                         32, b"data", len(body))
    with open(path, "wb") as f:
        f.write(header + body)


def db(x):
    return 20 * np.log10(max(float(x), 1e-12))


def rms(x):
    return float(np.sqrt(np.mean(np.square(x)))) if len(x) else 0.0


def levels(x):
    """Peak and RMS in dBFS, over both channels."""
    return db(np.abs(x).max()), db(rms(x))


def side_mid_db(x):
    """The energy of the side signal (L - R) / 2 relative to the mid signal (L + R) / 2, in dB.
    -inf dB is mono. 0 dB is as much side as mid."""
    mid, side = 0.5 * (x[:, 0] + x[:, 1]), 0.5 * (x[:, 0] - x[:, 1])
    return db(rms(side)) - db(rms(mid))


def mono_loss_db(x):
    """The level of the mono sum (L + R) / 2 relative to the mean level of the two channels, in
    dB. 0 dB: nothing is lost in mono. Negative: left and right partly cancel."""
    return db(rms(0.5 * (x[:, 0] + x[:, 1]))) - db(rms(x))


def mono_band_dip_db(x, rate, low=60.0, high=12000.0):
    """The worst third-octave band of the mono sum: its level relative to the mean level of the
    two channels in that band, in dB, and the band's center frequency. Left and right signals
    that are independent give -3 dB in every band. A comb filter in the mono sum gives one band
    far below the others."""
    n = len(x)
    left, right = np.fft.rfft(x[:, 0]), np.fft.rfft(x[:, 1])
    hz = np.fft.rfftfreq(n, 1.0 / rate)
    mono = np.abs(0.5 * (left + right)) ** 2
    mean = 0.5 * (np.abs(left) ** 2 + np.abs(right) ** 2)
    worst, at = 0.0, 0.0
    center = low
    while center <= high:
        inside = (hz >= center * 2 ** (-1 / 6)) & (hz < center * 2 ** (1 / 6))
        if mean[inside].sum() > 1e-4 * mean.sum():   # a band 40 dB below the total says nothing
            ratio = 10 * np.log10(mono[inside].sum() / mean[inside].sum() + 1e-30)
            if ratio < worst:
                worst, at = ratio, center
        center *= 2 ** (1 / 3)
    return worst, at


def tone_level_range_db(x, rate, hz, window=0.25):
    """How far the level of the component at `hz` moves over time: (highest - lowest level in dB,
    lowest level relative to the first window in dB). x is one channel."""
    size = int(window * rate)
    phasor = np.exp(-2j * np.pi * hz * np.arange(size) / rate) * np.hanning(size)
    levels = [db(abs(np.dot(x[i:i + size], phasor)) / size) for i in range(0, len(x) - size, size // 2)]
    return max(levels) - min(levels), min(levels) - levels[0]


def max_jump(x):
    """The largest difference between two consecutive samples, over both channels."""
    return float(np.abs(np.diff(x, axis=0)).max()) if len(x) > 1 else 0.0


def segment(x, rate, start, end):
    return x[int(start * rate):int(end * rate)]


def inharmonic(x, rate, f0, lowest=20.0, highest=None):
    """Splits the spectrum of a steady tone into the harmonics of f0 and everything else.

    For a sawtooth without detune, every component that is not a harmonic is an alias (or noise).
    Only the range from `lowest` to `highest` Hz counts. `highest` defaults to the Nyquist
    frequency.
    Returns (the energy of everything else relative to the harmonics in dB, the level of the
    strongest other component relative to the fundamental in dB, its frequency in Hz).
    """
    n = 1 << int(np.floor(np.log2(len(x))))
    # A Kaiser window with beta 24 has side lobes below -170 dB: the leakage of the harmonics
    # stays under the 32-bit float noise floor. Its main lobe is about 16 bins wide.
    window = np.kaiser(n, 24.0)
    spectrum = np.abs(np.fft.rfft(x[:n] * window)) ** 2
    hz_per_bin = rate / n

    # Refine f0 from the fundamental's peak: the mask below must stay centered up to the top
    # harmonic.
    guess = int(round(f0 / hz_per_bin))
    peak = guess - 8 + int(np.argmax(spectrum[guess - 8:guess + 9]))
    a, b, c = np.log(spectrum[peak - 1:peak + 2] + 1e-300)
    f0 = (peak + 0.5 * (a - c) / (a - 2 * b + c)) * hz_per_bin

    half_width = 12
    harmonic = np.zeros(len(spectrum), dtype=bool)
    for k in range(1, int(0.5 * rate / f0) + 1):
        center = int(round(k * f0 / hz_per_bin))
        harmonic[max(center - half_width, 0):center + half_width + 1] = True
    other = ~harmonic
    other[:int(lowest / hz_per_bin)] = False
    if highest is not None:
        other[int(highest / hz_per_bin):] = False
        harmonic[int(highest / hz_per_bin):] = False

    fundamental = spectrum[peak - half_width:peak + half_width + 1].sum()
    other_spectrum = np.where(other, spectrum, 0.0)
    worst = int(np.argmax(other_spectrum))
    worst_energy = other_spectrum[max(worst - half_width, 0):worst + half_width + 1].sum()
    return (10 * np.log10(other_spectrum.sum() / spectrum[harmonic].sum() + 1e-30),
            10 * np.log10(worst_energy / fundamental + 1e-30), worst * hz_per_bin)


if __name__ == "__main__":
    for path in sys.argv[1:]:
        rate, x = read_wav(path)
        peak, level = levels(x)
        print(f"{path}: {rate} Hz, {len(x) / rate:.2f} s, peak {peak:.1f} dBFS, RMS {level:.1f} dBFS, "
              f"side/mid {side_mid_db(x):.1f} dB, mono sum {mono_loss_db(x):+.2f} dB")
