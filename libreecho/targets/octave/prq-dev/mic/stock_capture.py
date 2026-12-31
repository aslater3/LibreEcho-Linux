"""Offline PRQ capture evidence. Accept regular owner-local backup files only."""
import argparse
import hashlib
import os
from pathlib import Path
import stat
import struct
import zlib

BOOT = '2ce1731b1c890d4dfbb68a3e9fc3cc3c9ccb752f7ae8a55d2ca30885a8f9d26d'
PROBE = 'a65e1def545e5475f8f32c75417c79fd1b81650ed90891b6bcb5debcaa523a4d'
FW = '11320873b268a3e4bf2d69ae244a57527474de1e1605ce0a36a8f6a42cd30f0b'
NAME = 'i2s_to_spi_v209.bin'
BASE = 0xffffff8008080000


def require(ok, why):
    if not ok:
        raise ValueError(why)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def inspect_kernel(k):
    def ptr(pos):
        off = struct.unpack_from('<Q', k, pos)[0] - BASE
        require(0 <= off < len(k), 'bad image pointer')
        return off

    def text(pos):
        start = ptr(pos)
        end = k.index(b'\0', start, start+80)
        return k[start:end].decode('ascii')

    require(digest(k[0x5b0b94:0x5b0da4]) == PROBE, 'unrecognized octave_dev_probe')
    # Image offsets, not addresses on the running board. Probe loads one-based
    # capture-config and copies a 168-byte link over the TDM Capture placeholder.
    direct = 0x822180 + 168
    link = direct + 168
    require(text(direct+32) == 'TDM_IN', 'unexpected config 2')
    require(text(link) == 'TDM Capture' and text(link+32) == text(link+80)
            == 'amzn-mt-spi-pcm', 'unexpected config 3 CPU/platform')
    codecs = ptr(link+64)
    require(struct.unpack_from('<I', k, link+72)[0] == 2 and
            [text(codecs+n) for n in (16, 40)] == ['tlv320adc5140-codec-a',
                                                     'tlv320adc5140-codec-b'], 'codec pair')
    entry = 0x9c0b78
    require(text(entry) == NAME, 'unexpected built-in firmware')
    start = ptr(entry+8)
    size = struct.unpack_from('<Q', k, entry+16)[0]
    require(size == 104177 and start + size <= len(k), 'firmware extent')
    blob = k[start:start+size]
    require(digest(blob) == FW, 'firmware identity')
    return blob


def read_kernel(path, emmc):
    require(stat.S_ISREG(path.lstat().st_mode), 'expected regular backup')
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        st = os.fstat(fd)
        require(stat.S_ISREG(st.st_mode) and st.st_size == (15273600*512 if emmc else 16777216),
                'unexpected backup geometry')
        boot = os.pread(fd, 16777216, 117760*512 if emmc else 0)
    finally:
        os.close(fd)
    require(digest(boot) == BOOT, 'not the pinned stock boot_b')
    return zlib.decompress(boot[2560:], 31)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('backup', type=Path)
    parser.add_argument('--emmc', action='store_true', help='full disk backup instead of boot_b')
    parser.add_argument('--private-dir', type=Path, help='optional existing 0700 directory outside Git')
    args = parser.parse_args()
    blob = inspect_kernel(read_kernel(args.backup, args.emmc))
    if args.private_dir:
        dest = args.private_dir.resolve(strict=True)
        st = dest.stat()
        require(st.st_uid == os.getuid() and stat.S_IMODE(st.st_mode) == 0o700 and
                not any((p/'.git').exists() for p in (dest, *dest.parents)), 'unsafe destination')
        target = dest/NAME
        with os.fdopen(os.open(target, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), 'wb') as out:
            out.write(blob)
        require(digest(target.read_bytes()) == FW, 'readback failed')
    print('PRQ config 3: SPI PCM + ADC5140 A/B;', NAME, len(blob), digest(blob))
