# SPDX-License-Identifier: GPL-2.0-only
"""Offline HDMIO DAI prepare/trigger trace, using a pinned owner backup."""
from pathlib import Path
import struct
import sys
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                                 UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_LR,
                                 UC_ARM64_REG_PC, UC_ARM64_REG_SP)
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'mic'))
from stock_capture import read_kernel, require, BASE


def trace(k, mode, width, fmt, cmd=None):
    def ptr(i):
        return struct.unpack_from('<Q', k, i)[0] - BASE
    name = ptr(0xb3c348)
    require(k[name:name+6] == b'HDMIO\0', 'DAI name')
    ops = ptr(0xb3c388)
    address = ptr(ops + (0x78 if cmd is None else 0x80))
    require(address == (0x5ab914 if cmd is None else 0x5a8a28), 'DAI callback')
    sub, rtd, platform, dev, afe, dai, runtime, end = range(0x11000, 0x19000, 0x1000)
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(0x10000, 0x900000)
    for lo, hi in [(0x5ab914, 0x5abba4), (0x5a8a28, 0x5a8af0), (0x819000, 0x81b000)]:
        u.mem_write(lo, k[lo:hi])
    for offset, value in [(sub+16, rtd), (sub+0x118, runtime), (rtd+0x630, platform),
                          (platform+0x38, dev), (dev+0xa0, afe), (afe+0x328, mode),
                          (afe+0x16c, fmt), (dai+8, 10), (runtime+0x64, 48000),
                          (afe+0x20, 0x22000), (afe+0x260, 0x23000)]:
        u.mem_write(offset, struct.pack('<Q', value))
    u.mem_write(runtime+0x68, struct.pack('<I', 6))
    u.reg_write(UC_ARM64_REG_X0, sub)
    u.reg_write(UC_ARM64_REG_X1, dai if cmd is None else cmd)
    u.reg_write(UC_ARM64_REG_X2, dai)
    u.reg_write(UC_ARM64_REG_SP, 0x31000)
    u.reg_write(UC_ARM64_REG_LR, end)
    events = []

    def hook(cpu, pc, size, unused):
        if pc not in (0x578f08, 0x31fe54, 0x5aca30, 0x54704c, 0x5aa358,
                      0x33d098, 0x33d3ec, 0x5ac578):
            return
        a, b, c, d, e = [cpu.reg_read(r) & 0xffffffff for r in
                         (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                          UC_ARM64_REG_X3, UC_ARM64_REG_X4)]
        if pc == 0x5aa358:
            events.append(('clock', c, e))
        if pc in (0x33d098, 0x33d3ec):
            require(a == 0x22000, 'wrong regmap')
            events.append((b, c, d & c) if pc == 0x33d098 else (b, 0xffffffff, c))
        cpu.reg_write(UC_ARM64_REG_X0, width if pc == 0x578f08 else 0)
        cpu.reg_write(UC_ARM64_REG_PC, cpu.reg_read(UC_ARM64_REG_LR))
    u.hook_add(UC_HOOK_CODE, hook)
    u.emu_start(address, end, count=300)
    require(u.reg_read(UC_ARM64_REG_PC) == end and not u.reg_read(UC_ARM64_REG_X0), 'trace')
    return events

if __name__ == '__main__':
    image = read_kernel(Path(sys.argv[1]), True)
    for width, tdm in [(16, 0x0f00011c), (32, 0x1f00221c)]:
        for i2s in (0, 1):
            expected = [('clock', 12288000, 48000 * 2 * width),
                        (0x548, 0xfffffffe, tdm if i2s else tdm & ~12),
                        (0x54c, 0x7fff, 0x4210), (0xc, 8, 8*i2s),
                        (0x370, 0xf0, 0x60), (0x34, 0x40000, 0), (0x548, 1, 1)]
            require(trace(image, 1, width, i2s) == expected, 'prepare mismatch')
    for mode, route in [(1, 0xfac688), (0, 0xfac4c8)]:
        for cmd in (1, 6):
            require(trace(image, mode, 16, 1, cmd) == [
                (0x390, 0xffffffff, route), (0x370, 1, 1)], 'start/resume')
        for cmd in (0, 5):
            require(trace(image, mode, 16, 1, cmd) == [(0x370, 1, 0)], 'stop/suspend')
        print('mode', mode, 'slot sources', [(route >> (3*i)) & 7 for i in range(8)])
    # Use the actual emulated 32-bit prepare and trigger values, not the
    # S16 route trial. This is a requested tuple, not a physical measurement.
    wide = trace(image, 1, 32, 1)
    start = trace(image, 1, 32, 1, 1)
    require(wide[0] == ('clock', 12288000, 3072000) and
            wide[1] == (0x548, 0xfffffffe, 0x1f00221c) and
            start == [(0x390, 0xffffffff, 0xfac688), (0x370, 1, 1)],
            'I2S64 stock path')
    print('PASS stock I2S64 mode 1:', wide[0], hex(wide[1][2]), hex(start[0][2]))
    print('PASS stock prepare, start/resume, stop/suspend. Mock clocks and registers only.')
