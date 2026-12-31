"""Validate owner-local PRQ mixer defaults and test offline mic_stats output.
No device access, recording, or ADC writes. Physical wiring is not inferred.
"""
import argparse
import json
import math
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ORDER = ('A4', 'A3', 'A2', 'A1', 'B1', 'B3', 'B4', 'B2')
FRAMES = 1024


def require(ok, why):
    if not ok:
        raise ValueError(why)


def mixer(raw):
    root = ET.fromstring(raw)
    require(root.tag == 'mixer', 'not mixer XML')
    def control(name):
        values = [n.get('value') for n in root.findall('ctl') if n.get('name') == name]
        require(len(values) == 1, name)
        value = values[0]
        if value is None:
            raise ValueError(name)
        return int(value)
    labels = {}
    for adc in 'AB':
        for ch in range(1, 5):
            slot = control(f'Ch{ch} Slot Offset {adc}')
            volume = control(f'Ch{ch} Digital Capture Vol {adc}')
            require(slot not in labels and 0 <= slot < 8, 'duplicate or invalid slot')
            require(volume == (0 if slot == 7 else 201), 'unexpected digital volume')
            labels[slot] = f'{adc}{ch}'
    require(tuple(labels[i] for i in range(8)) == ORDER, 'slot permutation changed')
    return ORDER


def fixture():
    # Lane 7 is a negative control, not a reference or a physical mic claim.
    tags = {label: 1024*(i+1) for i, label in enumerate(('A1','A2','A3','A4','B1','B3','B4'))}
    return b''.join(struct.pack('<8h', *(sign * tags.get(label, 0) for label in ORDER))
                    for sign in (1, -1) * (FRAMES // 2))


def check(result):
    require(result['schema'] == 1 and result['source'] == 'offline-stdin' and
            result['frames'] == FRAMES and len(result['channels']) == 8, 'bad geometry')
    for i, tag in enumerate((4,3,2,1,5,6,7,0)):
        c = result['channels'][i]
        require(c['lane'] == i and c['clips'] == 0 and c['mean_fs'] == 0 and
                all(math.isclose(c[k], tag/32, abs_tol=1e-8) for k in ('peak_fs','rms_fs')),
                f'lane {i} mismatch')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--mixer', type=Path)
    group.add_argument('--fixture', type=Path)
    group.add_argument('--result', type=Path)
    args = parser.parse_args()
    if args.mixer:
        print('PRQ mixer slot order:', *mixer(args.mixer.read_bytes()))
    elif args.fixture:
        with args.fixture.open('xb') as f:
            f.write(fixture())
    else:
        check(json.loads(args.result.read_text()))
        print('PASS synthetic PRQ lane order, levels and silent lane 7')
