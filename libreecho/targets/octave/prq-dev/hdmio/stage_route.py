# SPDX-License-Identifier: GPL-2.0-only
"""Stage the inactive format test in a disposable AFE1 copy only."""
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
for f, digest in [(afe, 'f73f1a2660da9c697a54cc415b6b963e7058b54ff3acf1d2a552449d125e984f'),
                  (codec, '1d05a17a1b56f697f49ee143b678a4b6a595cf9d1ff09e338fdf80ae936b0ecc')]:
    if f.resolve() != f or f.stat().st_nlink != 1 or sha256(f.read_bytes()).hexdigest() != digest:
        sys.exit('unexpected AFE1 source')
s = afe.read_text().replace('#include "prepare.h"', '#include "route.h"')
s = s.replace('struct oct_layout l;', 'struct oct_route_log report;\n\tunsigned int i;')
s = s.replace('static struct oct_ring ring;\n', '')
s = s[:s.index('\trc = oct_ring_alloc')] + s[s.index('\trc = clk_prepare_enable'):]
s = s.replace('rc = oct_prepare_cycle(&io, &l);', r"""rc = oct_route_cycle(&io, &report);
		dev_info(&owner->dev, "route attempted=%u restored=%u rc=%d\n",
			 report.attempted, report.undone, rc);
		for (i = 0; i < report.attempted; i++)
			dev_info(&owner->dev, "reg=%03x old=%08x set=%08x seen=%08x restored=%08x\n",
				 oct_route_reg[i], report.old[i], report.set[i], report.seen[i],
				 report.restored[i]);
		if (rc == -EUCLEAN)
			return rc; /* retain bus if state is uncertain */""")
if 'oct_route_cycle(' not in s or 'oct_prepare_cycle(' in s:
    sys.exit('route not substituted')
with (afe.parent/'route.h').open('xb') as dest:
    dest.write((here/'route.h').read_bytes())
afe.write_text(s.replace('prepare only, DMA off', 'route only, DMA off'))
codec.write_text(codec.read_text().replace('prepare-silent-ring', 'check-inactive-route'))
