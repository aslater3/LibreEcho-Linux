# SPDX-License-Identifier: GPL-2.0-only
"""Apply once to a disposable copy of WIDE1; no device access."""
from hashlib import sha256
from pathlib import Path
import sys

here = Path(__file__).resolve().parent
work = Path(sys.argv[1]).resolve()
src = work / 'src'
audio = src / 'sound/octavepcm'
pins = src / 'drivers/pinctrl/mediatek'
common = pins / 'pinctrl-mtk-common.c'
afe = audio / 'prq-afe.c'
visit = audio / 'wide-driver.inc'
codec = src / 'sound/drivers/octave-cs42526.c'
if (work / 'out/source').resolve() != src or (work / 'octave-usb-v14-id.img').exists():
    sys.exit('require separate unpackaged WIDE1 copy')
for path, digest in [(common, 'ee31eee0d5f3a4d435b997764293f5b3ef46840c32a6e7c9ffffe9848a5e181b'),
                     (afe, '73dc12f3d66c75be1a29b38bd1e67bde7245932966a3a7537834801754b26986'),
                     (visit, '8ac90c69fce37006fbde5b428e3a45ea0d4761e1437bdc97e42be2afcf90d097'),
                     (codec, '036a24f09e1db2394540094023265cc273574258c04b31fb2028ebeffedfdd36')]:
    if path.resolve() != path or path.stat().st_nlink != 1 or sha256(path.read_bytes()).hexdigest() != digest:
        sys.exit(f'unexpected source: {path}')
for folder, names in [(pins, ['padclock.h', 'padclock.inc']),
                      (audio, ['padclock.h', 'cutoff.h', 'serial-visit.inc', 'serial-only.h'])]:
    for name in names:
        dest = folder / name
        if dest.is_symlink() or (dest.exists() and dest.stat().st_nlink != 1):
            sys.exit('shared file')
        dest.write_bytes((here / name).read_bytes())
marker = 'static ssize_t octave_audio_mux_show'
common.write_text(common.read_text().replace(marker, '#include "padclock.inc"\n'+marker))
s = visit.read_text()
s = s[:s.index('static void *wide_cpu')] + '#include "serial-visit.inc"\n' + s[s.index('int octave_wide_only'):]
s = s[:s.index('\t/* One pinned')] + s[s.index('\trc = clk_prepare_enable(bus);'):]
visit.write_text(s.replace('octave_wide_only', 'octave_serial_only'))
afe.write_text(afe.read_text().replace('wide gated, DMA off', 'serial-only ready, DMA off'))
codec.write_text(codec.read_text().replace('octave_wide_only', 'octave_serial_only').replace(
    'check-gated-i2s64', 'sample-muted-lrck'))
