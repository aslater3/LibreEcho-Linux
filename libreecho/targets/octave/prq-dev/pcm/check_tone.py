# SPDX-License-Identifier: GPL-2.0-only
"""Exercise aplay using a private file PCM over null, never the default sink."""
from pathlib import Path
import os
import struct
import subprocess as sp
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'octave-tone'
    sp.run(['cc', '-Wall', '-Wextra', '-Werror', Path(__file__).with_name('octave-tone.c'),
            '-o', exe], check=True)
    conf = Path(tmp) / 'alsa.conf'
    conf.write_text('pcm.silent { type null }\n'
                    'pcm.test { type file slave.pcm "silent" file "out.raw" format "raw" }\n')
    for name in ['woofer', 'sub', 'padding', '0', 'all']:
        bad = sp.run([exe, name], capture_output=True)
        assert bad.returncode == 2 and not bad.stdout
    for slot, name in enumerate(['tweeter', 'right', 'top', 'left'], 1):
        raw = sp.check_output([exe, name])
        assert len(raw) == 2560 * 24
        sp.run(['aplay', '-q', '-D', 'test', '-t', 'raw', '-f', 'S32_LE', '-c', '6',
                '-r', '48000', '--period-size=128', '--buffer-size=4096'],
               input=raw, cwd=tmp, env=dict(os.environ, ALSA_CONFIG_PATH=str(conf)), check=True)
        out = Path(tmp) / 'out.raw'
        data = out.read_bytes()
        out.unlink()
        assert data.startswith(raw) and not any(data[len(raw):])
        frames = list(struct.iter_unpack('<6i', raw))
        assert all(not any(row[:slot] + row[slot+1:]) for row in frames)
        samples = [row[slot] for row in frames]
        assert samples[0] == samples[-1] == 0
        assert max(samples) == -min(samples) == 1 << 23
        assert all(samples[i] == samples[i+12] for i in range(256, 2288))
        assert sum(samples[i] <= 0 < samples[i+1] for i in range(300, 2220)) == 160
        print('PASS aplay', name, slot, 'isolated 4 kHz, frames', len(samples))
