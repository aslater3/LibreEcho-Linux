"""Run against an owner-local full disk backup; no device or network access."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys
import stock_capture as sc

if not __debug__:
    sys.exit('assertions required')
backup = Path(sys.argv[1]).resolve()
k = sc.read_kernel(backup, True)
assert sc.digest(k[0x5a7758:0x5a8450]) == '347461222c814bf2492cf87afd88fd2eaae8a78b775700f3c9cfe62408a2e40f', 'SPI transfer implementation changed'
original = sc.inspect_kernel(k)
for pos in (0x5b0ca4, 0x822228+32, 0x8222d0+80, 0xb3f720+40,
            0x9c0b78, 0x9c0b78+16, 0x825560):
    changed = bytearray(k)
    changed[pos] ^= 1
    try:
        sc.inspect_kernel(changed)
    except ValueError:
        continue
    raise AssertionError(hex(pos))
with TemporaryDirectory() as tmp:
    p = Path(tmp)
    cmd = [sys.executable, '-B', sc.__file__, '--emmc', backup, '--private-dir', p]
    subprocess.run(cmd, check=True)
    target = p/sc.NAME
    assert target.read_bytes() == original and target.stat().st_mode & 0o777 == 0o600
    again = subprocess.run(cmd, capture_output=True)
    assert again.returncode and b'FileExistsError' in again.stderr
    assert target.read_bytes() == original
    target.unlink()
    (p/'.git').mkdir()
    refused = subprocess.run(cmd, capture_output=True)
    assert refused.returncode and b'unsafe destination' in refused.stderr and not target.exists()
print('PASS stock capture: 7 mutations rejected, private readback, overwrite and Git refusal')
