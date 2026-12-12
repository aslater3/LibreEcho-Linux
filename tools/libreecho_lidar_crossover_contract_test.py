#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The Lidar speaker crossover in the machine driver matches its generator."""

from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import libreecho_lidar_crossover as gen  # noqa: E402

DRIVER = ROOT / "sound/soc/mediatek/mt8516/mt8516-amazon-lidar.c"


def table_in_driver() -> bytes:
    src = DRIVER.read_text()
    m = re.search(r"static const u8 lidar_speaker_biquads\[AIC32X4_BIQUAD_BYTES\] = \{(.*?)\};",
                  src, re.S)
    if not m:
        raise AssertionError("lidar_speaker_biquads table not found")
    body = re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S)
    return bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]{2}", body))


def response_db(sections, f):
    import cmath
    import math
    h = 1
    for kind, fc, q, gain in sections:
        b, a = gen.rbj(kind, fc, q)
        z = cmath.exp(-2j * math.pi * f / gen.FS)
        h *= gain * (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return 20 * math.log10(abs(h))


class LidarCrossoverContractTests(unittest.TestCase):
    def test_driver_table_matches_generator(self) -> None:
        self.assertEqual(table_in_driver(), gen.table_bytes(),
                         "regenerate with tools/libreecho_lidar_crossover.py")

    def test_speaker_route_loads_the_crossover_and_line_out_stays_flat(self) -> None:
        src = DRIVER.read_text()
        self.assertIn("speaker ? lidar_speaker_biquads : flat", src)

    def test_design_points(self) -> None:
        woofer, tweeter = gen.WOOFER[1], gen.TWEETER[1]
        self.assertAlmostEqual(response_db(woofer, 950), -3.01, places=1)
        self.assertAlmostEqual(response_db(tweeter, 2500), -6.02, places=1)
        self.assertLess(response_db(tweeter, 300), -60)
        self.assertGreater(response_db(woofer, 100), -0.1)
        self.assertLess(gen.WOOFER[1][0][3], 0, "woofer polarity must be inverted")

    def test_pass_through_sections_are_unity(self) -> None:
        for _, sections in gen.table():
            for sec in sections[len([s for s in sections if s != gen.PASS_THROUGH]):]:
                self.assertEqual(sec, gen.PASS_THROUGH)


if __name__ == "__main__":
    unittest.main()
