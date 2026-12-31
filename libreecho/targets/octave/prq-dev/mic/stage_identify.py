"""Create a fresh, private identification-only stage from the WLAN-fixed board build."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys

base, dst = map(lambda p: Path(p).resolve(), sys.argv[1:])
mic = Path(__file__).resolve().parent
pins = {
    'product-installer.py': 'f6c52779e16dbc60dfda4cfb039a552a767b6aee09fd42d7702eb0821fc1242c',
    'octave-userdata-v11.sparse.img': '0c85d451b36cbac56b1fd47dc2420799f14594083852a21d5f07a69be3dd0a71',
    'wifi.dtsi': '9c6cd75b4a5063d4bf557d9c3c4ce2d29395747105f3755342fa6c7ba7f3d21c',
    'audio.dtsi': 'dd742fed4f093c769af0c823f7f5dec074e13b89e630fc55816df0dff85584ad',
    'octave-keys.dtsi': '1834ebaa8b5adae3bf87423dd8006942a9239c1e18021642a5c68f266398dd8e',
    'radio-rx.dtsi': '3f4054127b84b73472900fffbd2229a4c4e3df9729122d6e986829b6de91d209',
    'ring.dtsi': '3fd0dbb8b85eac772fcb7dff665a2972a8120fe88b831ec363a69f2333a274ea',
    'ramdisk.xz': '9c43100adfdff7f32c98b021cc087886925f1ede959e68e8cbf0db81964f0c6f',
    'octave.dts': 'cb64128e2507048ea2f20f6c3cccc1060eeef272f8bba996cddece125e1d5264',
    'kernel.sh': '1c9cf22c6f21f4bb663b8323734a736c48eac6d93fc8f9a046f7a102da7e4244',
    'package.py': '7f27401cbf5807e54718a2a689e6c6ad67452400b4d73faf53c774228c0fe5ed',
    'verify.py': 'efb809df12245be57b2e60972c574aaadafc500cfa8f29c8ba9514645d1d8c3e',
    'tree.sh': 'b7057928ec6ab06a988af029f9c5631f2c0433f41b1d38593f71d6f468d477b7',
    'guest.py': '8f790e5b14029e0e32c57f2e9632deeb0ef0d43ac177249c46a16d01dc1a5a30',
    'userdata.py': '33da10ca35f39a82e7fc1bce3cb589b76fe334852d855e933dd8cee7732c11e8',
}
if base in dst.parents or any((p/'.git').exists() for p in dst.parents):
    sys.exit('require separate non-Git destination')
for name, digest in pins.items():
    if hashlib.sha256((base/name).read_bytes()).hexdigest() != digest:
        sys.exit('unexpected baseline: '+name)
dst.mkdir(mode=0o700)
for name in [*pins, 'init']:
    shutil.copy(base/name, dst/name)
for name in ('tools', 'qemu'):
    (dst/name).symlink_to((base/name).resolve(strict=True))
for name in ('src', 'root'):
    shutil.copytree(base/name, dst/name, symlinks=True)
subprocess.run([sys.executable, '-B', mic/'prepare_lab.py', dst], check=True)
common = dst/'src/drivers/pinctrl/mediatek/pinctrl-mtk-common.c'
if (common.resolve() != common or common.stat().st_nlink != 1 or
        hashlib.sha256(common.read_bytes()).hexdigest() !=
        '62137692fc1d524b9ae7a777c1bfdc497a47fca69d015352c11f4829160fcf5f'):
    sys.exit('unexpected pinctrl source')
anchor = 'int mtk_pctrl_init('
register = '\t/* Only initialize EINT if we have EINT pins */'
s = common.read_text()
if s.count(anchor) != 1 or s.count(register) != 1:
    sys.exit('unexpected pinctrl anchors')
s = s.replace(anchor, '#include <linux/capability.h>\n' +
              (mic/'octave-pad-state.inc').read_text() + '\n' + anchor)
common.write_text(s.replace(register, '''\tif (of_machine_is_compatible("amzn,octave-prq") &&
\t    of_device_is_compatible(pdev->dev.of_node, "mediatek,mt8167-pinctrl")) {
\t\tret = devm_device_add_group(&pdev->dev, &octave_pad_group);
\t\tif (ret)
\t\t\treturn ret;
\t}

''' + register))
spi = dst/'src/drivers/spi'
if spi.resolve() != spi or (spi/'Makefile').is_symlink():
    sys.exit('unexpected SPI source path')
for name in ('octave-v209-lab.c', 'octave_v209.h', 'v209_sequence.h'):
    with (spi/name).open('xb') as f:
        f.write((mic/name).read_bytes())
with (spi/'Makefile').open('a') as f:
    f.write('\nobj-$(CONFIG_SPI_MT65XX) += octave-v209-lab.o\n')
lab = (mic/'v209-lab.dtsi').read_text()
if lab.count('status = "disabled";') != 1:
    sys.exit('unexpected lab DT')
with (dst/'octave.dts').open('a') as f:
    f.write('\n'+lab.replace('status = "disabled";', 'status = "okay";'))
for name in ('kernel.sh', 'verify.py', 'package.py', 'guest.py'):
    path = dst/name
    s = path.read_text().replace('octave-usb-v14', 'octave-usb-v14-id')
    if name == 'kernel.sh':
        s = s.replace(' -e SERIAL_8250_MT6577 ', ' -e SPI -e SPI_MT65XX -d SPI_SPIDEV -e SERIAL_8250_MT6577 ')
    path.write_text(s)
print('Prepared private stage; run kernel.sh, tree.sh, package.py, verify.py and guest.py in order')
