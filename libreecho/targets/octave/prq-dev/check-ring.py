"""Check the compiled PRQ ring and controller topology, not physical output."""
import subprocess
import sys
from pathlib import Path

if not __debug__:
    raise SystemExit('run with assertions enabled')
dtb = Path(sys.argv[1])

def get(path, key, fmt='u'):
    return subprocess.check_output(['fdtget', '-t', fmt, dtb, path, key], text=True).strip()


def nodes(path):
    return subprocess.check_output(['fdtget', '-l', dtb, path], text=True).splitlines()


bus = '/soc/i2c@11009000'
rail = '/regulator-ring'
pins = '/soc/pinctrl@1000b000'
assert 'amzn,octave-prq' in get('/', 'compatible', 's').split()
assert get(bus, 'status', 's') == 'okay'
assert get(bus, 'pinctrl-0') == get(pins+'/octave-i2c0', 'phandle')
assert get(pins+'/octave-i2c0/pins', 'pinmux', 'x') == '3a01 3b01'
assert get(rail, 'gpio') == get(pins, 'phandle')+' 4 0'
assert get(rail, 'startup-delay-us') == '10000'
assert get(rail, 'regulator-min-microvolt') == get(rail, 'regulator-max-microvolt') == '3300000'
assert get(rail, 'enable-active-high') == ''
assert get(bus+'/light-sensor@39', 'compatible', 's') == 'amstaos,tsl2540'
assert get(bus+'/light-sensor@39', 'reg', 'x') == '39'
for chip in (0, 1):
    parent = f'{bus}/led-controller@3{chip}'
    assert get(parent, 'compatible', 's') == 'ti,lp5036'
    assert get(parent, 'reg', 'x') == f'3{chip}'
    assert get(parent, 'vled-supply') == get(rail, 'phandle')
    assert len(nodes(parent)) == 12
    for i in range(12):
        path = f'{parent}/multi-led@{11-i:x}'
        assert get(path, 'label', 's') == f'octave-ring-{12*chip+i:02d}'
        assert get(path, 'reg') == str(11-i)
        assert len(nodes(path)) == 3
        for j, color in enumerate((2, 1, 3)):
            assert get(f'{path}/led@{j}', 'reg') == str(j)
            assert get(f'{path}/led@{j}', 'color') == str(color)
print('PASS PRQ compiled DT: switched ring supply, 24 reversed GRB modules and ambient sensor')
