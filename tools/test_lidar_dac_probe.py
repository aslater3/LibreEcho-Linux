#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the actual codec probe -> registered DAC control with a host bus.

No kernel or hardware execution is claimed. The existing fault harness covers
coefficient replay and amplifier gating; this test covers their probe lifetime.
"""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

import libreecho_lidar_fault_contract_test as fault

ROOT = Path(__file__).resolve().parents[1]

STUBS = r'''
#define GFP_KERNEL 0
#define IS_ENABLED(x) 1
#define ndelay(n) ((void)(n))
#define mdelay(n) ((void)(n))
#define mutex_init(p) ((void)(p))
#define dev_err_probe(d, e, ...) (e)
struct device_node { int unused; };
struct device { struct device_node *of_node; };

static int alloc_fail, reset_error, clocks_error, register_error;
static int registrations, disables;
static int soc_component_dev_aic32x4_tas2505, aic32x4_tas2505_dai;
static int soc_component_dev_aic32x4, aic32x4_dai;
static void *devm_kzalloc(void *dev, size_t size, int flags) {
    (void)dev; (void)size; (void)flags;
    memset(&state, 0, sizeof(state));
    return alloc_fail ? NULL : &state;
}
static void dev_set_drvdata(void *dev, void *data) {
    (void)dev; assert(data == &state);
}
static bool of_property_read_bool(void *np, const char *name) {
    (void)np; (void)name; return false;
}
static int aic32x4_parse_dt(void *s, void *np) { (void)s; (void)np; return 0; }
static int aic32x4_setup_regulators(void *dev, void *s) {
    (void)dev; (void)s; return 0;
}
static void aic32x4_disable_regulators(void *s) { (void)s; disables++; }
int aic32x4_register_clocks(struct device *dev, const char *name) {
    (void)dev; (void)name; return clocks_error;
}
static int regmap_write(void *map, unsigned reg, unsigned value) {
    assert(map == &bus); assert(reg == AIC32X4_RESET && value == 1);
    return reset_error;
}
static int devm_snd_soc_register_component(void *dev, void *driver, void *dai_arg, int n) {
    struct snd_kcontrol ctl = {0};
    struct snd_ctl_elem_value val = {0};
    (void)dev; (void)driver; (void)dai_arg; assert(n == 1);
    registrations++;
    /* Binding may call machine late_probe before registration returns. */
    assert(state.regmap == &bus);
    val.value.integer.value[0] = 1;
    assert(aic32x4_dac_mix_put(&ctl, &val) == 1);
    assert(state.dac_mix && state.dac_mix_applied);
    return register_error;
}
'''

MAIN = r'''
int main(void) {
    struct device dev = {0};
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_AIC32X4) == 0);
    assert(registrations == 1 && !disables);
    /* Same desired mix still retries an unsuccessful bus write. */
    struct snd_kcontrol ctl = {0};
    struct snd_ctl_elem_value val = {0};
    val.value.integer.value[0] = 1;
    state.dac_mix_applied = false; mix_error = 1;
    assert(aic32x4_dac_mix_put(&ctl, &val) == -EIO);
    assert(!state.dac_mix_applied);
    mix_error = 0;
    assert(aic32x4_dac_mix_put(&ctl, &val) == 1);
    assert(aic32x4_dac_mix_put(&ctl, &val) == 0);
    /* Common probe initializes the bus for the other codec variant too. */
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_TAS2505) == 0);
    alloc_fail = 1;
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_AIC32X4) == -ENOMEM);
    alloc_fail = 0; reset_error = -EIO;
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_AIC32X4) == -EIO);
    reset_error = 0; clocks_error = -EINVAL;
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_AIC32X4) == -EINVAL);
    clocks_error = 0; register_error = -EIO;
    assert(aic32x4_probe(&dev, &bus, AIC32X4_TYPE_AIC32X4) == -EIO);
    assert(disables == 3 && registrations == 3);
    puts("PASS: actual probe publishes bus before DAC control; forced write, retry, variants, error unwind");
    return 0;
}
'''


class LidarDacProbeTest(unittest.TestCase):
    def test_probe_initializes_control_bus_before_registration(self):
        src = fault.CODEC.read_text()
        prelude = fault.PRELUDE.replace(
            "struct aic32x4_priv {", """struct aic32x4_priv {
    struct device *dev;
    int type, diag_lock, power_cfg, micpga_routing;
    bool defer_playback_unmute, lidar_codec_quirks;
    void *rstn_gpio;
    const char *mclk_name;""")
        prelude = prelude.replace("static int regmap_write_bits(",
                                  "struct regmap { int unused; };\nstatic struct regmap bus;\nstatic int regmap_write_bits(")
        prelude = prelude.replace("(void)c; (void)m; (void)v;",
                                  "assert(c == &bus); (void)m; (void)v;")
        funcs = "\n".join(fault.function(src, n) for n in
                          ("aic32x4_dac_chan", "aic32x4_dac_mix_put"))
        program = prelude + funcs + STUBS + fault.function(src, "aic32x4_probe") + MAIN
        with tempfile.TemporaryDirectory(prefix="lidar-probe-") as tmp:
            cfile, exe = Path(tmp) / "probe.c", Path(tmp) / "probe"
            cfile.write_text(program)
            subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11",
                            "-Werror=implicit-function-declaration", "-I", str(ROOT),
                            str(cfile), "-o", str(exe)], check=True, timeout=30)
            subprocess.run([str(exe)], check=True, timeout=10,
                           preexec_fn=lambda: __import__("resource").setrlimit(
                               __import__("resource").RLIMIT_CORE, (0, 0)))


if __name__ == "__main__":
    unittest.main()
