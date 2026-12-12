#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Generate the Lidar speaker crossover for the TLV320AIC32x4 DAC biquads.

The crossover is defined by its design parameters, not by a coefficient
table: each section is an Audio EQ Cookbook (RBJ) filter at the DAC rate.

  woofer  (left DAC):  2nd order Butterworth low-pass at 950 Hz, polarity
                       inverted (the woofer and tweeter are wired so the two
                       bands sum in phase only with the woofer inverted)
  tweeter (right DAC): 4th order Linkwitz-Riley high-pass at 2500 Hz (two
                       Butterworth sections)

The codec stores per channel three biquads of five 24 bit coefficients
N0, N1, N2, D1, D2 (MSB first) with
  H(z) = (N0 + 2*N1 z^-1 + N2 z^-2) / (2^23 - 2*D1 z^-1 - D2 z^-2).

Run without arguments to print the C initialiser that
sound/soc/mediatek/mt8516/mt8516-amazon-lidar.c carries; the contract test
checks the two agree.
"""

import math

FS = 48000
Q_BW = 1 / math.sqrt(2)
SCALE = 1 << 23

# (label, sections) per channel; a section is (kind, fc_hz, q, gain)
WOOFER = ("woofer low-pass, polarity inverted",
          [("lowpass", 950.0, Q_BW, -1.0)])
TWEETER = ("tweeter high-pass, fourth order",
           [("highpass", 2500.0, Q_BW, 1.0), ("highpass", 2500.0, Q_BW, 1.0)])


def rbj(kind: str, fc: float, q: float):
    w = 2 * math.pi * fc / FS
    c, alpha = math.cos(w), math.sin(w) / (2 * q)
    if kind == "lowpass":
        b = [(1 - c) / 2, 1 - c, (1 - c) / 2]
    elif kind == "highpass":
        b = [(1 + c) / 2, -(1 + c), (1 + c) / 2]
    else:
        raise ValueError(kind)
    a = [1 + alpha, -2 * c, 1 - alpha]
    return [x / a[0] for x in b], [x / a[0] for x in a]


def q23(x: float) -> int:
    v = round(x * SCALE)
    if not -SCALE <= v < SCALE:
        raise ValueError(f"coefficient {x} out of range")
    return v & 0xFFFFFF


def section_words(kind: str, fc: float, q: float, gain: float):
    b, a = rbj(kind, fc, q)
    b = [gain * x for x in b]
    return [q23(b[0]), q23(b[1] / 2), q23(b[2]), q23(-a[1] / 2), q23(-a[2])]


PASS_THROUGH = [SCALE - 1, 0, 0, 0, 0]


def channel_words(sections):
    words = [section_words(*s) for s in sections]
    while len(words) < 3:
        words.append(PASS_THROUGH)
    return words


def table():
    """[(comment, [[5 words] x 3]) for left then right]."""
    return [(label, channel_words(secs)) for label, secs in (WOOFER, TWEETER)]


def table_bytes() -> bytes:
    out = bytearray()
    for _, sections in table():
        for sec in sections:
            for w in sec:
                out += w.to_bytes(3, "big")
    return bytes(out)


def c_initialiser() -> str:
    lines = []
    for label, sections in table():
        side = "left" if "woofer" in label else "right"
        lines.append(f"\t/* {side}: {label}, then pass-through */")
        for sec in sections:
            bs = b"".join(w.to_bytes(3, "big") for w in sec)
            lines.append("\t" + ", ".join(f"0x{x:02x}" for x in bs) + ",")
    return "\n".join(lines)


if __name__ == "__main__":
    print(c_initialiser())
