# SPDX-License-Identifier: GPL-2.0-only
"""Decode raw 8-bit logic samples. No hardware access or activation verdict."""
import argparse
import json
import math
from pathlib import Path


def decode(raw, hz):
    # D0 = BCLK, D1 = LRCK, D2..4 = CX_SDIN1..3. Rising edge, I2S delay.
    if raw.startswith(b'META samplerate: '):
        meta, _, raw = raw.partition(b'\n')
        if meta != f'META samplerate: {hz}'.encode():
            raise ValueError('sigrok rate mismatch')
    if hz < 24000000:
        raise ValueError('need >=24 MS/s')
    edges = [i for i in range(1, len(raw)) if raw[i] & 1 and not raw[i-1] & 1]
    if len(edges) < 64 * 256:
        raise ValueError('missing or short BCLK')
    nominal = hz / 3072000
    if any(abs(b-a-nominal) > 1.1 for a, b in zip(edges, edges[1:])):
        raise ValueError('BCLK discontinuity')
    rate = hz * (len(edges)-1) / (edges[-1]-edges[0]) / 64
    if abs(rate - 48000) > 48:
        raise ValueError('wrong frame rate')
    data = bytes(raw[i] for i in edges)
    changes = [i for i in range(1, len(data)) if (data[i] ^ data[i-1]) & 2]
    if (not changes or changes[0] > 32 or len(data)-changes[-1] > 32 or
            any(b-a != 32 for a, b in zip(changes, changes[1:]))):
        raise ValueError('invalid LRCK framing')
    first = next(i for i in changes if not data[i] & 2) + 1
    channels = [[] for _ in range(6)]
    for start in range(first, len(data)-63, 64):
        for lane in range(3):
            for side in range(2):
                pos = start + side * 32
                value = 0
                for byte in data[pos:pos+32]:
                    value = (value << 1) | ((byte >> (lane+2)) & 1)
                channels[2*lane+side].append(value - (1 << 32) if value >> 31 else value)
    if len(channels[0]) < 256:
        raise ValueError('need 256 complete frames')
    return rate, channels


def stats(samples, rate):
    # The converter takes the 24 MSBs; retain low-byte activity separately.
    x = [s >> 8 for s in samples]
    peak = max(map(abs, x))
    crossings = [i for i in range(1, len(x)) if x[i-1] <= 0 < x[i]]
    freq = None
    if len(crossings) >= 5:
        period = (crossings[-1]-crossings[0]) / (len(crossings)-1)
        if all(abs(b-a-period) <= 1.01 for a, b in zip(crossings, crossings[1:])):
            freq = round(rate / period, 1)
    return dict(peak_dbfs=round(20*math.log10(peak/8388608), 2) if peak else None,
                crossing_hz=freq, dc=sum(x)/len(x)/8388608,
                nonzero_words=sum(s != 0 for s in samples), low_byte=any(s & 255 for s in samples))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--hz', required=True, type=int)
    args = parser.parse_args()
    try:
        rate, channels = decode(args.binary.read_bytes(), args.hz)
    except ValueError as exc:
        parser.error(str(exc))
    print(json.dumps(dict(frames=len(channels[0]), frame_hz=rate,
                          lanes=[stats(c, rate) for c in channels]), indent=2))
