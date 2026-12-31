# SPDX-License-Identifier: GPL-2.0-only
"""Verify the PRQ SPI capture PCM open path, not the adjacent stereo PCM."""
import struct
import sys
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                                 UC_ARM64_REG_X3, UC_ARM64_REG_LR, UC_ARM64_REG_SP,
                                 UC_ARM64_REG_PC)
from stock_capture import BASE, read_kernel, require


def check(k, direction):
    def ptr(off):
        return struct.unpack_from('<Q', k, off)[0] - BASE
    entry = ptr(ptr(0xb3b418))
    require(entry == 0x5a7330, 'SPI open handler')
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(0x10000, 0xe00000)
    u.mem_write(entry, k[entry:0x5a73b8])
    u.mem_write(0x11000+0x118, struct.pack('<Q', 0x12000))
    u.mem_write(0x11000+0x3c, struct.pack('<I', direction))
    u.reg_write(UC_ARM64_REG_X0, 0x11000)
    u.reg_write(UC_ARM64_REG_SP, 0x31000)
    seen = []

    def hook(cpu, pc, size, unused):
        if pc not in (0xdf7f0, 0x2b8b00, 0x575ce0):
            return
        a, b, c, d = [cpu.reg_read(x) for x in (UC_ARM64_REG_X0, UC_ARM64_REG_X1,
                                               UC_ARM64_REG_X2, UC_ARM64_REG_X3)]
        if pc == 0x2b8b00:
            require((a, b, c) == (0x12188, 0xb3b1e8, 80), 'hardware copy')
            seen.append(b)
        if pc == 0x575ce0:
            require((a, b, c, d) == (0x12000, 0, 11, 0xb3b238), 'rate constraint')
            seen.append(d)
        cpu.reg_write(UC_ARM64_REG_X0, 0)
        cpu.reg_write(UC_ARM64_REG_PC, cpu.reg_read(UC_ARM64_REG_LR))

    u.hook_add(UC_HOOK_CODE, hook)
    stop = 0x5a73b8 if direction else 0x5a752c
    u.emu_start(entry, stop, count=100)
    require(u.reg_read(UC_ARM64_REG_PC) == stop, 'open trace incomplete')
    if not direction:
        require(not seen and u.reg_read(UC_ARM64_REG_X0) == 0xffffffea, 'playback accepted')
        return
    hw, constraint = seen
    fmt, mask, low, high, first, last, buf, pmin, pmax, nmin, nmax = struct.unpack_from(
        '<Q5I4x3Q2I', k, hw+8)
    require((fmt, first, last) == (1 << 32, 9, 9), 'not nine S24_3LE words')
    require((buf, pmin, pmax, nmin, nmax) == (138510, 13851, 138510, 1, 10), 'periods')
    require(struct.unpack_from('<I', k, constraint+8)[0] == 4, 'rate count')
    rates = struct.unpack_from('<4I', k, ptr(constraint))
    require(rates == (8000, 16000, 48000, 96000), 'rate list')
    require((mask, low, high) == (0x488, 16000, 96000), 'rate mask')
    dai = ptr(0xb3b328)
    require(k[dai:dai+12] == b'SPI Capture\0', 'DAI')
    require(struct.unpack_from('<QI8xII', k, 0xb3b330) == (fmt, mask, first, last), 'DAI mismatch')
    print('PASS SPI open and DAI: 9 x S24_3LE; 16000/48000/96000 advertised, not negotiated')
    for rate in rates[1:]:
        print(rate, 'minimum bit/s with full packets:', rate * pmin * 8 // 512)


if __name__ == '__main__':
    kernel = read_kernel(Path(sys.argv[1]), True)
    check(kernel, 0)
    check(kernel, 1)
