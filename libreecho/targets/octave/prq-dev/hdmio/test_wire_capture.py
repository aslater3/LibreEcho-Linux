# SPDX-License-Identifier: GPL-2.0-only
import unittest
from wire_capture import decode, stats


def trace():
    # 24 MHz asynchronous sampling, one-bit delayed serial words.
    raw = bytearray()
    phase = 0
    for frame in range(300):
        words = [0, (0, 1 << 23, 0, -(1 << 23))[frame % 4],
                 frame << 8, -frame << 8, 0x7fffffff, -0x80000000]
        for bit in range(64):
            v = 2 if 31 <= bit < 63 else 0
            for lane in range(3):
                w = words[2*lane + bit//32]
                v |= ((w >> (31-bit%32)) & 1) << (2+lane)
            for level in (v, v+1):
                phase += 24000000
                n, phase = divmod(phase, 6144000)
                raw.extend(bytes([level])*n)
    return raw


class Wire(unittest.TestCase):
    def test_samples(self):
        raw = trace()
        rate, c = decode(raw, 24000000)
        self.assertEqual(decode(b'META samplerate: 24000000\n'+raw, 24000000), (rate, c))
        with self.assertRaises(ValueError):
            decode(b'META samplerate: 48000000\n'+raw, 24000000)
        self.assertAlmostEqual(rate, 48000, delta=1)
        self.assertEqual(c[0], [0]*299)
        self.assertEqual(c[2], [i*256 for i in range(1,300)])
        self.assertEqual(c[3], [-i*256 for i in range(1,300)])
        self.assertEqual(c[4], [2147483647]*299)
        self.assertEqual(c[5], [-2147483648]*299)
        self.assertAlmostEqual(stats(c[1], rate)['crossing_hz'], 12000, delta=1)
        self.assertEqual(stats(c[1], rate)['peak_dbfs'], -48.16)
        self.assertTrue(stats(c[4], rate)['low_byte'])
        self.assertIsNone(stats(c[0], rate)['peak_dbfs'])

    def test_reject(self):
        raw = trace()
        for data, hz in [(raw, 12000000), (raw, 25000000), (raw[:100], 24000000),
                          (bytes(v & ~2 for v in raw), 24000000),
                          (raw[:15000]+raw[15008:], 24000000)]:
            with self.assertRaises(ValueError):
                decode(data, hz)


if __name__ == '__main__':
    unittest.main()
