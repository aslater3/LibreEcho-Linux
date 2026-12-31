# SPDX-License-Identifier: GPL-2.0-only
"""Check the *disabled* PRQ baseline, never authorize hardware access."""
import subprocess
import sys

AFE = '/soc/audio-controller@11140000'
TOP = '/soc/topckgen@10000000'
CLOCKS = {'top_pdn_audio': 70, 'aud2': 103, 'engen2': 105,
          'i2s4_m_sel': 153, 'apll12_div4': 123, 'apll12_div4b': 124}


def get(tree, node, key, kind='u'):
    values = subprocess.check_output(['fdtget', '-t', kind, tree, node, key],
                                     text=True).split()
    return values if kind == 's' else list(map(int, values))


def check(stock, candidate):
    if not __debug__:
        raise RuntimeError('assertions required')
    for tree in (stock, candidate):
        assert get(tree, '/', 'compatible', 's')[0] == 'amzn,octave-prq'
        assert get(tree, AFE, 'interrupts') == [0, 120, 8]
        names = get(tree, AFE, 'clock-names', 's')
        cells = get(tree, AFE, 'clocks')
        assert len(set(names)) == len(names) and len(cells) == 2 * len(names)
        assert CLOCKS.keys() <= set(names)
    assert get(stock, AFE, 'compatible', 's') == ['mediatek,mt8167-afe-pcm']
    assert get(stock, AFE, 'reg') == [0, 0x11140000, 0, 4096, 0, 0x11141000, 0, 0x9000]
    assert get(stock, AFE, 'mediatek,tdm-out-mode') == [1]
    assert get(candidate, AFE, 'status', 's') == ['disabled']
    assert get(candidate, AFE, 'compatible', 's') == ['mediatek,mt8516-afe-pcm']
    assert get(candidate, AFE, 'reg') == [0, 0x11140000, 0, 4096]
    assert get(candidate, TOP, 'compatible', 's')[0] == 'mediatek,mt8167-topckgen'
    assert get(candidate, TOP, '#clock-cells') == [1]
    provider, = get(candidate, TOP, 'phandle')
    assert provider not in (0, 0xffffffff)
    # The two PLL rate assignments precede the four audio muxes; their
    # null parent placeholders each consume one cell, not two.
    pll_node = '/soc/apmixedsys@10018000'
    assert get(candidate, pll_node, 'compatible', 's')[0] == 'mediatek,mt8167-apmixedsys'
    assert get(candidate, pll_node, '#clock-cells') == [1]
    pll, = get(candidate, pll_node, 'phandle')
    assert pll not in (0, 0xffffffff, provider)
    assigned = get(candidate, AFE, 'assigned-clocks')
    parents = get(candidate, AFE, 'assigned-clock-parents')
    assert assigned[:4] == [pll, 4, pll, 5]
    assert get(candidate, AFE, 'assigned-clock-rates') == [180633600, 196608000]
    assert len(assigned) == 12 and parents[:2] == [0, 0]
    assert assigned[4:] == [v for i in (144, 145, 146, 147) for v in (provider, i)]
    assert parents[2:] == [v for i in (33, 37, 115, 118) for v in (provider, i)]
    links = dict(zip(names, zip(cells[::2], cells[1::2])))
    for name, index in CLOCKS.items():
        assert links[name] == (provider, index), name
    print('PASS disabled PRQ AFE: register window, interrupt and six clock references; no SRAM assumed')


if __name__ == '__main__':
    check(*sys.argv[1:])
