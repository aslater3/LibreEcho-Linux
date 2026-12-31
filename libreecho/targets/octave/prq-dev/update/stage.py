# SPDX-License-Identifier: GPL-2.0-only
"""Apply to an isolated PRQ kernel with the existing userdata-only fence."""
from pathlib import Path
import shutil, sys
root = Path(sys.argv[1]).resolve()
key = Path(sys.argv[2]).read_bytes()
if len(key) != 398 or not key.startswith(bytes.fromhex('3082018a')):
    sys.exit('need RSA3072 PKCS#1 DER public key')
mmc = root / 'drivers/mmc/core'
f = mmc / 'block.c'
s = f.read_text()
a = 'enum mmc_issued mmc_blk_mq_issue_rq('
b = 'if (req_op(req) != REQ_OP_FLUSH &&'
if s.count(a) != 1 or s.count(b) != 1 or 'octave-update.inc' in s or 'first = 6966272, end = 15273560;' not in s:
    sys.exit('unexpected MMC source')
(mmc/'octave-pub.h').write_text('static const u8 oc_pub[] = {' + ','.join(map(str,key)) + '};\n')
shutil.copyfile(Path(__file__).with_name('octave-update.inc'), mmc/'octave-update.inc')
f.write_text(s.replace(a, '#include "octave-update.inc"\n\n'+a).replace(b,b+' !oc_permit(req) &&'))
