# SPDX-License-Identifier: GPL-2.0-only
"""Link dormant PCM and ring support, never the QEMU card or hardware probe."""
from pathlib import Path
import shutil,sys
root=Path(sys.argv[1]).resolve()/'sound'
prq=Path(__file__).resolve().parents[1]
make=root/'Makefile'
s=make.read_text()
if 'octavepcm/' in s or 'octtest/' in s or not (root/'drivers/octave-cs42526.c').is_file():
    sys.exit('require clean isolated OCTAVE 48k base')
for sub in ['mic','octavepcm']:
    (root/sub).mkdir()
shutil.copyfile(prq/'mic/octave_v209.h', root/'mic/octave_v209.h')
d=root/'octavepcm'
for src in ['pcm/octave_pcm.c','pcm/octave_pcm.h','hdmio/contract.h','hdmio/silent-ring.h','hdmio/shutdown.c']:
    shutil.copyfile(prq/src,d/Path(src).name)
(d/'Makefile').write_text('obj-y := octave_pcm.o shutdown.o ring.o\n')
(d/'ring.c').write_text('// SPDX-License-Identifier: GPL-2.0-only\n#include "silent-ring.h"\n/* No probe or hardware activation. */\nint octave_alloc_silence(struct oct_ring *r, struct device *dev);\nint octave_alloc_silence(struct oct_ring *r, struct device *dev)\n{\n\treturn oct_ring_alloc(r, dev);\n}\n')
make.write_text(s+'obj-y += octavepcm/\n')
