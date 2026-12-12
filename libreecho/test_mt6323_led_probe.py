#!/usr/bin/env python3
"""The MFD can create a name-only LED device without a firmware node."""
from pathlib import Path
import unittest


class LedProbeTests(unittest.TestCase):
    def test_missing_match_data_stops_probe_before_use(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / 'drivers/leds/leds-mt6323.c').read_text()
        probe = source.split('static int mt6323_led_probe(', 1)[1].split('\n}', 1)[0]
        lookup = probe.index('leds->pdata = device_get_match_data(dev);')
        first_use = min(probe.index('leds->pdata->'), probe.index('regmap_update_bits('))
        self.assertRegex(probe[lookup:first_use], r'if\s*\(!leds->pdata\)\s*return -ENODEV;')


if __name__ == '__main__':
    unittest.main()