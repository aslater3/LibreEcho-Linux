"""Offline only: check stock wiring and enforce an exact two-pin DT delta."""
from pathlib import Path
import subprocess as sp
import sys


def get(tree, node, prop, kind='x'):
    return sp.check_output(['fdtget', '-t', kind, tree, node, prop], text=True).strip()


def check(stock, baseline, candidate):
    if not __debug__:
        raise RuntimeError('assertions required')
    old = '/soc/uart2@11007000'
    pins = '/soc/pinctrl@10005000/uart2_pin_uart_mode'
    new = '/soc/serial@11007000'
    group = '/soc/pinctrl@1000b000/octave-zb-rx'
    for tree in (stock, baseline, candidate):
        assert get(tree, '/', 'compatible', 's').split()[0] == 'amzn,octave-prq'
    assert get(stock, old, 'pinctrl-0') == get(stock, pins, 'phandle')
    assert get(stock, old, 'pinctrl-names', 's') == 'default sleep'
    for name, number in [('rx', 34), ('tx', 35), ('cts', 5), ('rts', 6)]:
        val = get(stock, pins + '/pins_' + name, 'pinmux')
        assert int(val, 16) == (number << 8 | 1)
        if name != 'tx':
            assert get(candidate, group + '/pins-' + name, 'pinmux') == val
    assert get(candidate, '/aliases', 'serial2', 's') == new
    assert get(candidate, new, 'status', 's') == 'okay'
    assert get(candidate, new, 'pinctrl-0') == get(candidate, group, 'phandle')
    def decode(tree):
        return sp.check_output(['dtc', '-q', '-s', '-I', 'dtb', '-O', 'dts', tree], text=True)
    original = decode(baseline)
    modified = decode(candidate)
    import re
    for role, val in [('cts', '501'), ('rts', '601')]:
        pattern = r'\s*pins-' + role + r'\s*\{\s*pinmux = <0x' + val + r'>;\s*\};'
        modified, count = re.subn(pattern, '', modified)
        assert count == 1
    assert modified.split() == original.split(), 'unrelated DT change'
    print('PASS PRQ stock UART2 RX34 CTS5 RTS6; only CTS/RTS added to baseline')


if __name__ == '__main__':
    check(*map(Path, sys.argv[1:]))
