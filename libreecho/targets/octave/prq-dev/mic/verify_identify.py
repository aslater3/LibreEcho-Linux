"""Verify a private v14-id package without opening a hardware device."""
from pathlib import Path
import hashlib
import lzma
import os
import struct
import subprocess
import sys
import zlib

if not __debug__:
    sys.exit('assertions required')
mic = Path(__file__).resolve().parent
os.chdir(sys.argv[1])
read = lambda name: Path(name).read_bytes()
sha = lambda data: hashlib.sha256(data).hexdigest()
img = read('octave-usb-v14-id.img')
assert len(img) == 16777216 and img[:8] == b'ANDROID!'
n, ka, size, ra = struct.unpack_from('<4I', img, 8)
assert (ka, ra) == (0x40080000, 0x44000000)
assert struct.unpack_from('<II', img, 2048) == (0x58881688, n-512)
zipper = zlib.decompressobj(31)
kernel = zipper.decompress(img[2560:2048+n])
assert zipper.eof and kernel == read('out/arch/arm64/boot/Image')
assert zipper.unused_data == read('octave.dtb')
assert sha(zipper.unused_data) == 'ab82b5a77e91bfe7aa7ea7eb31acba6f2d9a033922becc632ca42d4e43cecc40'
start = 2048 + ((n+2047)//2048)*2048
rd = img[start:start+size]
assert not any(img[start+size:])
assert sha(rd) == '9c43100adfdff7f32c98b021cc087886925f1ede959e68e8cbf0db81964f0c6f'
cp = lzma.decompress(rd)
assert kernel.count(cp) == 1 and b'i2s_to_spi' not in cp and b'identify-v209' not in cp
for marker in (b'6.18.65-octave-usb-v14-id', b'libreecho,octave-v209-lab',
               b'identify-v209-12mhz', b'manual CS configuration, 12 MHz ceiling',
               b'octave/i2s_to_spi_v209.bin', b'GPIO99'):
    assert marker in kernel, marker
cfg = Path('out/.config').read_text().splitlines()
for sym in ('SPI', 'SPI_MT65XX', 'CRYPTO_LIB_SHA256', 'FW_LOADER', 'INITRAMFS_FORCE'):
    assert 'CONFIG_'+sym+'=y' in cfg, sym
for sym in ('SPI_SPIDEV', 'MODULES', 'DEVMEM', 'BT_MTKSDIO'):
    assert 'CONFIG_'+sym+'=y' not in cfg, sym
assert 'CONFIG_EXTRA_FIRMWARE=""' in cfg
for f in ('octave-v209-lab.c', 'v209_sequence.h', 'octave_v209.h'):
    assert read('src/drivers/spi/'+f) == (mic/f).read_bytes()
assert b'octave-v209-lab.o' in read('out/drivers/spi/built-in.a')
assert b' oct_probe' in read('out/System.map')
print('PASS v14-id: linked SPI lab, pinned PRQ DT and original firmware-free mic environment;', sha(img))
