"""Prepare only a disposable, non-Git PRQ staging tree, never the live baseline."""
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve(strict=True)
if any((p/'.git').exists() for p in (root, *root.parents)) or (root/'octave-usb-v14.img').exists():
    sys.exit('require fresh private non-Git stage')
path = root/'src/drivers/pinctrl/mediatek/pinctrl-mtk-mt8167.h'
if path.resolve() != path or path.stat().st_nlink != 1:
    sys.exit('shared pin header')
s = path.read_text()
old = 'MTK_FUNCTION(0, "GPI99")'
if s.count(old) != 1 or 'MTK_FUNCTION(0, "GPIO93")' not in s or '"amzn,octave-prq"' not in (root/'octave.dts').read_text():
    sys.exit('unexpected pin or board profile')
path.write_text(s.replace(old, 'MTK_FUNCTION(0, "GPIO99") /* CDONE input only */'))
