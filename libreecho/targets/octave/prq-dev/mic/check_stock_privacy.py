# SPDX-License-Identifier: GPL-2.0-only
"""Offline PRQ privacy state comparison. No GPIO access or enable handler."""
import re
import struct
import sys
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC,
                                 UC_ARM64_REG_X0, UC_ARM64_REG_X3)
from stock_capture import BASE, read_kernel, require


def compare_ies(kernel, source):
    table = source.split('mt8167_ies_set[] = {', 1)[1].split('};', 1)[0]
    rows = [tuple(int(v, 0) for v in row.split(',')) for row in
            re.findall(r'MTK_PIN_IES_SMT_SPEC\(([^)]+)\)', table)]
    require(len(rows) == 46, 'unexpected IES table length')
    for i, row in enumerate(rows):
        require(row == struct.unpack_from('<HHHBx', kernel, 0x7b0458 + 8*i),
                f'IES mismatch at row {i}')
    require(not any(lo <= 87 <= hi for lo, hi, _, _ in rows), 'GPIO87 coverage changed')


def state(kernel, raw, flags, count=1):
    # Model the single state-gpios entry. Intercept descriptor lookup, raw
    # read, mutex and formatting. Execute the real show and polarity paths.
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(0x10000, 0x500000)
    u.mem_map(0x74f000, 0x1000)  # intercepted mutex calls
    u.mem_write(0x497080, kernel[0x497080:0x497178])
    dev, priv, pins, attrs, end = 0x11000, 0x12000, 0x13000, 0x14000, 0x15000
    u.mem_write(dev+0xa0, struct.pack('<Q', priv))
    u.mem_write(priv, struct.pack('<I4xQQ', count, pins, attrs))
    u.mem_write(pins, struct.pack('<I', 87))
    u.mem_write(attrs, struct.pack('<I', flags))
    u.reg_write(UC_ARM64_REG_SP, 0x30000)
    u.reg_write(UC_ARM64_REG_LR, end)
    u.reg_write(UC_ARM64_REG_X0, dev)
    report = []

    def hook(cpu, pc, size, unused):
        if pc in (0x74fb78, 0x74f97c):
            result = 0
        elif pc == 0x2f1b04:
            require(cpu.reg_read(UC_ARM64_REG_X0) == 87, 'wrong pin')
            result = pins
        elif pc == 0x2f0b98:
            result = raw
        elif pc == 0x2c5dfc:
            report.append(cpu.reg_read(UC_ARM64_REG_X3))
            result = 2
        else:
            return
        cpu.reg_write(UC_ARM64_REG_X0, result)
        cpu.reg_write(UC_ARM64_REG_PC, cpu.reg_read(UC_ARM64_REG_LR))

    u.hook_add(UC_HOOK_CODE, hook)
    u.emu_start(0x497104, end, count=160)
    require(u.reg_read(UC_ARM64_REG_PC) == end, 'incomplete state read')
    return report, u.reg_read(UC_ARM64_REG_X0)


if __name__ == '__main__':
    kernel = read_kernel(Path(sys.argv[1]), True)
    source = Path(__file__).resolve().parents[5] / 'drivers/pinctrl/mediatek/pinctrl-mt8167.c'
    compare_ies(kernel, source.read_text())
    print('PASS 46 stock IES entries; no GPIO87 row in either table')
    require(struct.unpack_from('<Q', kernel, 0xb1f1e8)[0] == BASE + 0x497104, 'show pointer')
    require(struct.unpack_from('<Q', kernel, 0xb1f1d8)[0] == BASE + 0x938fb8, 'state pointer')
    require(kernel[0x938fb8:0x938fbe] == b'state\0', 'state attribute')
    for flag in (0, 1):
        for raw in (0, 1):
            require(state(kernel, raw, flag) == ([raw ^ flag], 2), 'polarity')
    require(state(kernel, 0, 1, 0) == ([], (1 << 64)-22), 'no state pins')
    require(state(kernel, -5, 1) == ([0], 2), 'stock read-error handling changed')
    print('PASS stock state: active-low 0->1, 1->0; zero pins EINVAL; injected -EIO maps to 0')
