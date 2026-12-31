#!/usr/bin/env python3
"""Offline only; synthetic PCM exists in memory, never recorded to disk."""
import json
import os
import pathlib
import subprocess
import sys
import unittest
import tempfile

if __name__ == '__main__' and len(sys.argv) == 1:
    # Contract runner has no prebuilt binaries. Preserve explicit QEMU invocations.
    here = pathlib.Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory() as tmp:
        env = os.environ.copy()
        env.pop('QEMU_USER', None)
        for name in ('test_sequence', 'test_v209', 'mic_stats'):
            exe = pathlib.Path(tmp) / name
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                            here / (name + '.c'), '-lm', '-o', exe], check=True)
            cmd = [sys.executable, '-B', __file__, exe] if name == 'mic_stats' else [exe]
            subprocess.run(cmd, check=True, env=env, timeout=30)
    sys.exit(0)

BINARY = str(pathlib.Path(sys.argv.pop(1)).resolve())
PREFIX = [os.environ['QEMU_USER']] if os.environ.get('QEMU_USER') else []

class AggregateTests(unittest.TestCase):
    def run_pcm(self, channels=2, frames=1024, fmt='s16le', data=b''):
        return subprocess.run(PREFIX + [BINARY, str(channels), str(frames), fmt],
                              input=data, capture_output=True, timeout=5)

    def test_silence(self):
        p = self.run_pcm(data=bytes(4096))
        self.assertEqual(p.returncode, 0)
        obj = json.loads(p.stdout)
        self.assertEqual(obj['frames'], 1024)
        self.assertEqual(len(obj['channels']), 2)
        for lane in obj['channels']:
            self.assertEqual(lane['rms_fs'], 0)
            self.assertEqual(lane['clips'], 0)
            self.assertEqual(set(lane), {'lane','mean_fs','rms_fs','peak_fs','clips'})

    def test_signed_extremes_all_widths(self):
        for width in (2,3,4):
            full = 1 << (8 * width - 1)
            data = (-full).to_bytes(width, 'little', signed=True)
            data += (full-1).to_bytes(width, 'little', signed=True)
            p = self.run_pcm(fmt=f's{width*8}le', data=data * 1024)
            self.assertEqual(p.returncode, 0, p.stderr)
            lanes = json.loads(p.stdout)['channels']
            self.assertEqual(lanes[0]['mean_fs'], -1)
            self.assertEqual(lanes[0]['peak_fs'], 1)
            self.assertEqual(lanes[0]['clips'], 1024)
            self.assertEqual(lanes[1]['clips'], 1024)
            self.assertGreater(lanes[1]['mean_fs'], 0.99)

    def test_partial_is_not_reported(self):
        for data in (b'', bytes(4095)):
            p = self.run_pcm(data=data)
            self.assertNotEqual(p.returncode, 0)
            self.assertEqual(p.stdout, b'')

    def test_invalid_bounds_and_formats(self):
        for channels, frames, fmt in [(0,1024,'s16le'), (17,1024,'s16le'),
                                     (2,1,'s16le'), (2,480001,'s16le'),
                                     (2,1024,'wav'), ('2x',1024,'s16le')]:
            p = self.run_pcm(channels, frames, fmt)
            self.assertEqual(p.returncode, 2)
            self.assertEqual(p.stdout, b'')

    def test_lane_check(self):
        for width in (2, 3, 4):
            full = 1 << (8 * width - 1)
            def frame(i):
                # Equal RMS but opposite phase; lane 15 copies 0 until the last frame.
                v = full - 4 + (i % 2) * 2
                values = [v, full - 3, -v, v] + [0]*11 + [v - (i == 1023)]
                return b''.join(x.to_bytes(width, 'little', signed=True) for x in values)
            data = b''.join(frame(i) for i in range(1024))
            cmd = PREFIX + [BINARY, '16', '1024', f's{8*width}le', '--lane-check']
            result = subprocess.run(cmd, input=data, capture_output=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report['schema'], 2)
            lanes = report['channels']
            self.assertGreater(lanes[1]['rms_fs'], .99)
            self.assertEqual(lanes[1]['ac_rms_fs'], 0)
            self.assertAlmostEqual(lanes[0]['ac_rms_fs'], 1/full, delta=1e-12)
            self.assertEqual(lanes[0]['duplicate_mask'], 1 << 3)
            self.assertEqual(lanes[3]['duplicate_mask'], 1)
            self.assertEqual(lanes[2]['duplicate_mask'], 0)
            self.assertEqual(lanes[15]['duplicate_mask'], 0)
            self.assertEqual(lanes[4]['duplicate_mask'], sum(1 << i for i in range(5,15)))
            short = subprocess.run(cmd, input=data[:-1], capture_output=True, timeout=5)
            self.assertEqual((short.returncode, short.stdout), (1, b''))

    def test_frame_bound(self):
        p = self.run_pcm(data=bytes(8192))
        self.assertEqual(json.loads(p.stdout)['frames'], 1024)

if __name__ == '__main__':
    unittest.main()
