#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

"""Designs the half-band FIR of common/dsp/Halfband.h and prints its coefficients.

A half-band low-pass has its -6 dB point at a quarter of the input rate, and every second
coefficient is zero except the center one. The script designs the non-zero half with the Remez
exchange algorithm: a full-band filter g of length 2*n, whose coefficients are placed at the odd
offsets from the center.

    design_halfband.py [taps_per_side] [passband_edge]

passband_edge is a fraction of the input (oversampled) rate. The stopband starts at
0.5 - passband_edge. Needs numpy and scipy.
"""
import sys

import numpy as np
from scipy import signal

n = int(sys.argv[1]) if len(sys.argv) > 1 else 16
edge = float(sys.argv[2]) if len(sys.argv) > 2 else 0.21

g = signal.remez(2 * n, [0, 2 * edge, 0.5, 0.5], [1, 0], weight=[1, 1])
side = 0.5 * g[n:]          # the coefficients at offsets +1, +3, ... from the center
taps = np.zeros(4 * n - 1)
taps[2 * n - 1] = 0.5
for i, c in enumerate(side):
    taps[2 * n - 1 + 2 * i + 1] = c
    taps[2 * n - 1 - 2 * i - 1] = c

w, h = signal.freqz(taps, worN=1 << 15)
f = w / (2 * np.pi)
db = 20 * np.log10(np.abs(h) + 1e-12)
print(f"// {4 * n - 1} taps, passband to {edge} fs: ripple {np.ptp(db[f <= edge]):.4f} dB, "
      f"stopband from {0.5 - edge:.2f} fs: {db[f >= 0.5 - edge].max():.1f} dB")
print(", ".join(f"{c:.9e}f" for c in side))
