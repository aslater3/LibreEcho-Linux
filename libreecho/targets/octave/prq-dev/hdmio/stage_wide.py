# SPDX-License-Identifier: GPL-2.0-only
"""Stage the guarded WIDE1 transaction on a clean ROUTE1 copy."""
from pathlib import Path
from hashlib import sha256
import sys

work = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
sound = work / 'src/sound'
afe = sound / 'octavepcm/prq-afe.c'
codec = sound / 'drivers/octave-cs42526.c'
if (work/'octave-usb-v14-id.img').exists() or (work/'out/source').resolve() != work/'src':
    sys.exit('not a clean copy')
for f, digest in [(afe, '7b79beefacfd8cdce26a7432f59bae0c87db952488ad9b25f08733e43b0ba866'),
                  (codec, 'ff0e01472fa113560ce251a7f4291c9fbb778edaade801ac56d2a02b2961a932')]:
    if f.resolve() != f or f.stat().st_nlink != 1 or sha256(f.read_bytes()).hexdigest() != digest:
        sys.exit('unexpected ROUTE1 source')
for item in ('wide-driver.inc', 'wide-clock.inc', 'i2s64.c', 'wide-layout.h', 'route.h'):
    dest = afe.parent/item
    if dest.exists() and (dest.is_symlink() or dest.stat().st_nlink != 1):
        sys.exit('shared file')
    dest.write_bytes((here/item).read_bytes())
s = afe.read_text().replace('#include "route.h"', '#define OCT_WIDE_TEST\n#include "route.h"')
clock = (here/'clock-trial.inc').read_text().split('#ifdef OCT_CLOCK_OUTPUT_TEST')[0]
s = s[:s.index('int octave_afe_prepare_only')] + clock + '\n#include "wide-driver.inc"\n\n' + s[s.index('static int prq_probe'):]
afe.write_text(s.replace('route only, DMA off', 'wide gated, DMA off'))
s = codec.read_text().replace('extern int octave_afe_prepare_only(void);', 'extern int octave_wide_only(struct i2c_client *);')
s = s.replace('rc = octave_afe_prepare_only();', 'rc = octave_wide_only(o->c);\n  if (rc == -EUCLEAN) hold_reset(o->reset);')
codec.write_text(s.replace('check-inactive-route', 'check-gated-i2s64'))