# SPDX-License-Identifier: GPL-2.0-only
"""Stage only in an unpackaged copy of PADCLK2, not on hardware."""
from pathlib import Path
from hashlib import sha256
import sys

here = Path(__file__).resolve().parent
work = Path(sys.argv[1]).resolve()
src = work / 'src'
audio = src / 'sound/octavepcm'
pins = src / 'drivers/pinctrl/mediatek'
codec = src / 'sound/drivers/octave-cs42526.c'
afe = audio / 'prq-afe.c'
visit = audio / 'serial-visit.inc'
if (work / 'octave-usb-v14-id.img').exists() or (work / 'out/source').resolve() != src:
    sys.exit('require unpackaged PADCLK2 copy')
for path, digest in [(afe, '251bc93d6525c21be8f84631e4e805ab2e16bf3e7deb25645fb3f568f2ab8049'),
                     (codec, '6a003ce991d87e1036dd8c0a428e2523703a3c16d42a7edb706cf54141dc62ae'),
                     (visit, '672943c316fb7502b49095caeed45a1c1629ab68222eafef6129616ede769a0c')]:
    if path.resolve() != path or path.stat().st_nlink != 1 or sha256(path.read_bytes()).hexdigest() != digest:
        sys.exit(f'unexpected input {path}')
for dest in [pins/'padclock.h', audio/'padclock.h', audio/'sgen.h', audio/'sgen-pulse.inc']:
    if dest.resolve() != dest or (dest.exists() and dest.stat().st_nlink != 1):
        sys.exit('shared input')
    dest.write_bytes((here / dest.name).read_bytes())
s = visit.read_text()
visit.write_text(s[:s.index('static int serial_pulse')] + '#include "sgen-pulse.inc"\n' +
                 s[s.index('static int wide_visit'):])
afe.write_text(afe.read_text().replace('serial-only ready', 'muted-sgen ready'))
codec.write_text(codec.read_text().replace('sample-muted-lrck', 'sample-muted-sgen'))
