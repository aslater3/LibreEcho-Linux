# SPDX-License-Identifier: GPL-2.0-only
"""PRQ ADC probe replay only. All kernel services are simulated, no bus access."""
from pathlib import Path
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC,
                                 UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                                 UC_ARM64_REG_X3)
from stock_capture import BASE, read_kernel, require


def replay(kernel, index, fault=None):
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(0x10000, 0xb40000)
    for lo, hi in [(0x5a00ec, 0x5a02f0), (0x99c700, 0x99c810)]:
        u.mem_write(lo, kernel[lo:hi])
    client, adapter, regulator, end = 0x11000, 0x12000, 0x13000, 0x14000
    u.mem_write(client+0x18, struct.pack('<Q', adapter))
    u.reg_write(UC_ARM64_REG_SP, 0x31000)
    u.reg_write(UC_ARM64_REG_LR, end)
    u.reg_write(UC_ARM64_REG_X0, client)
    u.reg_write(UC_ARM64_REG_X1, 0x15000)
    events = []

    def hook(cpu, pc, size, unused):
        a, b, c, d = [cpu.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1,
                                               UC_ARM64_REG_X2, UC_ARM64_REG_X3)]
        result = 0
        if pc == 0x326b1c:
            require(b == 32, 'allocation size')
            result = 0x16000  # zero-filled memory
        elif pc == 0x34123c:
            result = 0x17000
        elif pc == 0x2fd300:
            require(bytes(cpu.mem_read(b, 20)) == b'reset-adc-regulator\0', 'supply')
            events.append('get')
            result = -19 if fault == 'get' else regulator
        elif pc in (0x4aac10, 0x4aac5c):
            require(a == adapter, 'wrong adapter')
            events.append('lock' if pc == 0x4aac10 else 'unlock')
        elif pc == 0x2fbe2c:
            require(a == regulator, 'wrong regulator')
            events.append('enable')
            result = -5 if fault == 'enable' else 0
        elif pc == 0x750be8:
            events.append((a, b))
        elif pc == 0x3286ec:
            require(bytes(cpu.mem_read(b, 8)) == b'adc-num\0' and d == 1, 'ADC selector')
            events.append('selector')
            cpu.mem_write(c, struct.pack('<I', index))
        elif pc == 0x58e9b0:
            require(d == 1 and b == 0xb38ce0, 'codec registration')
            events.append({0xb38df0: 'A', 0xb38e98: 'B'}[c])
        elif pc not in (0x31fe54, 0x31fc18, 0x31fd2c):
            return
        cpu.reg_write(UC_ARM64_REG_X0, result)
        cpu.reg_write(UC_ARM64_REG_PC, cpu.reg_read(UC_ARM64_REG_LR))

    u.hook_add(UC_HOOK_CODE, hook)
    u.emu_start(0x5a00ec, end, count=300)
    require(u.reg_read(UC_ARM64_REG_PC) == end, 'incomplete probe')
    return events, u.reg_read(UC_ARM64_REG_X0)


if __name__ == '__main__':
    k = read_kernel(Path(sys.argv[1]), True)
    require(struct.unpack_from('<Q', k, 0xb38c18)[0] == BASE + 0x5a00ec, 'probe pointer')
    for index, name in enumerate(('A', 'B')):
        ptr = struct.unpack_from('<Q', k, (0xb38df0, 0xb38e98)[index])[0] - BASE
        require(k[ptr:ptr+22] == f'tlv320adc5140-codec-{name.lower()}\0'.encode(), 'DAI name')
        expected = ['get', 'lock', 'enable', (1000, 1100), 'unlock', (10000, 11000),
                    'selector', name]
        require(replay(k, index) == (expected, 0), 'normal probe sequence')
        require(replay(k, index, 'get') == (['get', 'selector', name], 0), 'lookup failure')
        require(replay(k, index, 'enable') == (['get', 'lock', 'enable', 'unlock', 'A'], 0),
                'enable failure with zero-initialized selector')
        print(f'PASS ADC {name}: normal probe, missing supply, enable failure with mocked registration')
