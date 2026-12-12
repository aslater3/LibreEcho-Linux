#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Compile actual codec/amp functions with a fault-injected host bus.

This is host logic evidence, not a kernel build or hardware acceptance.
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CODEC = ROOT / "sound/soc/codecs/tlv320aic32x4.c"
MACHINE = ROOT / "sound/soc/mediatek/mt8516/mt8516-amazon-lidar.c"


def function(src, name):
    match = re.search(r"^(?:static )?(?:int|bool|void|unsigned int) " + name + r"\(", src, re.M)
    if not match:
        raise AssertionError(name)
    start = src.index("{", match.start())
    depth = 1
    end = start + 1
    while depth:
        depth += (src[end] == "{") - (src[end] == "}")
        end += 1
    return src[match.start():end]


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
typedef uint8_t u8;
#define BIT(x) (1U << (x))
#define GENMASK(h,l) (((~0U) << (l)) & (~0U >> (31-(h))))
struct regmap_range_cfg { int unused; };
struct regmap;
#include "sound/soc/codecs/tlv320aic32x4.h"
#define AIC32X4_MFP5_GPIO_OUT_HIGH 1
#define SND_SOC_DAPM_PRE_PMU 1
#define SND_SOC_DAPM_EVENT_ON(e) ((e) == 1)
#define LIDAR_AMP_SETTLE_MS 500
#define LIDAR_OUTPUT_SPEAKER 0
#define LIDAR_OUTPUT_LINE 1
#define dev_err(...) ((void)0)
struct snd_soc_dapm_context { int unused; };
struct snd_soc_component { void *regmap; };
struct snd_kcontrol { int unused; };
struct snd_ctl_elem_value {
    union { struct { u8 data[128]; } bytes;
            struct { long value[1]; } integer;
            struct { unsigned item[1]; } enumerated; } value;
};
struct snd_soc_dapm_widget { struct snd_soc_dapm_context *dapm; };
struct snd_soc_card { int unused; };
struct snd_soc_dai { struct snd_soc_component *component; };
struct aic32x4_priv {
    u8 dac_biquads[AIC32X4_BIQUAD_BYTES];
    bool dac_mix, mono_left, swapdacs, dac_biquad_replay;
    bool dac_biquads_applied, dac_mix_applied;
    unsigned int dac_channels;
    void *regmap;
};
struct lidar_priv { void *amp_gpio, *mux_gpio; unsigned route; };
static struct aic32x4_priv state;
static struct lidar_priv board;
static struct snd_soc_component component;
static struct snd_soc_dapm_context dapm;
static struct snd_soc_card card;
static struct snd_soc_dai dai = { &component };
static int writes, fail_at, read_error, powered, mix_error, mute_fail_at;
static int mute_writes, amp, enables, missing_dai;
static int speaker_pin, line_pin, sync_error;
static int amp_token, mux_token;
static void *snd_soc_component_get_drvdata(void *c) { (void)c; return &state; }
static void *snd_soc_component_to_dapm(void *c) { (void)c; return &dapm; }
static void *snd_kcontrol_chip(void *c) { (void)c; return &component; }
static void *snd_soc_dapm_to_component(void *c) { (void)c; return &component; }
static void *snd_soc_dapm_to_card(void *c) { (void)c; return &card; }
static void *snd_soc_card_get_drvdata(void *c) { (void)c; return &board; }
static void *snd_soc_card_to_dapm(void *c) { (void)c; return &dapm; }
static int snd_soc_dapm_disable_pin(void *c, const char *n) {
    (void)c; if (!strcmp(n, "Speaker")) speaker_pin = 0; else line_pin = 0; return 0;
}
static int snd_soc_dapm_enable_pin(void *c, const char *n) {
    (void)c; if (!strcmp(n, "Speaker")) speaker_pin = 1; else line_pin = 1; return 0;
}
static int snd_soc_dapm_sync(void *c) { (void)c; return sync_error; }
static void snd_soc_dapm_mutex_lock(void *c) { (void)c; }
static void snd_soc_dapm_mutex_unlock(void *c) { (void)c; }
static int snd_soc_component_read(void *c, unsigned r) {
    (void)c; (void)r; return read_error ? -EIO : powered;
}
static int snd_soc_component_write(void *c, unsigned r, unsigned v) {
    (void)c; (void)r; (void)v; return ++writes == fail_at ? -EIO : 0;
}
static int regmap_write_bits(void *c, unsigned r, unsigned m, unsigned v) {
    (void)c; (void)m; (void)v;
    if (r == AIC32X4_GPIOCTL)
        return ++mute_writes == mute_fail_at ? -EIO : 0;
    return mix_error ? -EIO : 0;
}
static void *snd_soc_card_get_codec_dai(void *c, const char *n) {
    (void)c; (void)n; return missing_dai ? NULL : &dai;
}
static void gpiod_set_value_cansleep(void *g, int v) {
    if (g == board.amp_gpio) { amp = v; enables += v; }
}
static void msleep(int n) { (void)n; }
'''

MAIN = r'''
static void reset(void) {
    memset(&state, 0, sizeof(state));
    board.amp_gpio = &amp_token; board.mux_gpio = &mux_token;
    state.dac_biquad_replay = true;
    state.dac_channels = 2;
    writes = fail_at = read_error = powered = mix_error = mute_fail_at = 0;
    mute_writes = amp = enables = missing_dai = 0;
    speaker_pin = line_pin = sync_error = 0;
}
int main(void) {
    struct snd_kcontrol ctl = {0};
    struct snd_ctl_elem_value val = {0}, mix = {0};
    struct snd_soc_dapm_widget widget = { &dapm };
    memcpy(val.value.bytes.data, lidar_speaker_biquads, AIC32X4_BIQUAD_BYTES);
    mix.value.integer.value[0] = 1;
    /* Fail each byte, preserve errno, then retry the identical shadow. */
    for (int i = 1; i <= AIC32X4_BIQUAD_BYTES; i++) {
        reset(); fail_at = i;
        assert(aic32x4_biquads_put(&ctl, &val) == -EIO);
        assert(writes == i && !state.dac_biquads_applied);
        assert(lidar_amp_event(&widget, &ctl, 1) == -EIO);
        assert(!amp && !enables);
        fail_at = 0; writes = 0;
        assert(aic32x4_biquads_put(&ctl, &val) == 0);
        assert(writes == AIC32X4_BIQUAD_BYTES);
        assert(aic32x4_dac_mix_put(&ctl, &mix) == 1);
        assert(aic32x4_biquads_ready(&component, lidar_speaker_biquads));
        /* DAPM ignores the replay error and still calls speaker ON. */
        writes = 0; fail_at = i;
        assert(aic32x4_dac_event(&widget, &ctl, 1) == -EIO);
        assert(lidar_amp_event(&widget, &ctl, 1) == -EIO);
        assert(!amp && !enables);
        fail_at = 0;
        assert(aic32x4_dac_event(&widget, &ctl, 1) == 0);
        assert(lidar_amp_event(&widget, &ctl, 1) == 0 && amp);
        assert(lidar_amp_event(&widget, &ctl, 0) == 0 && !amp);
    }
    reset(); powered = BIT(7);
    assert(aic32x4_biquads_put(&ctl, &val) == 1 && writes == 0);
    assert(aic32x4_dac_mix_put(&ctl, &mix) == 1);
    assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
    powered = 0;
    assert(aic32x4_dac_event(&widget, &ctl, 1) == 0);
    /* Stale flat shadow or failed mono mix is never speaker-ready. */
    state.dac_biquads[0] ^= 1;
    assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
    state.dac_biquads[0] ^= 1;
    mix_error = 1; state.dac_mix_applied = false;
    assert(aic32x4_dac_mix_put(&ctl, &mix) == -EIO);
    assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
    mix_error = 0;
    assert(aic32x4_dac_mix_put(&ctl, &mix) == 1);
    /* Read failure invalidates an earlier complete replay. */
    read_error = 1;
    assert(aic32x4_dac_event(&widget, &ctl, 1) == -EIO);
    assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
    assert(aic32x4_biquads_put(&ctl, &val) == -EIO);
    read_error = 0;
    assert(aic32x4_biquads_put(&ctl, &val) == 0);
    for (int i = 1; i <= 2; i++) {
        mute_writes = 0; mute_fail_at = i; amp = enables = 0;
        assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
        if (i == 1) assert(!enables);
    }
    mute_fail_at = 0; missing_dai = 1;
    assert(lidar_amp_event(&widget, &ctl, 1) == -EIO && !amp);
    /* No replay or new readiness requirement for non-Lidar codec users. */
    reset(); state.dac_biquad_replay = false; read_error = 1;
    assert(aic32x4_dac_event(&widget, &ctl, 1) == 0 && writes == 0);
    /* Route faults leave both endpoints off and same-route writes retry. */
    reset(); fail_at = 1;
    val.value.enumerated.item[0] = LIDAR_OUTPUT_SPEAKER;
    assert(lidar_output_route_put(&ctl, &val) == -EIO);
    assert(!speaker_pin && !line_pin && !amp);
    fail_at = 0;
    assert(lidar_output_route_put(&ctl, &val) == 1 && speaker_pin);
    val.value.enumerated.item[0] = LIDAR_OUTPUT_LINE;
    writes = 0; fail_at = 1;
    assert(lidar_output_route_put(&ctl, &val) == -EIO);
    assert(!speaker_pin && !line_pin && !amp);
    fail_at = 0;
    assert(lidar_output_route_put(&ctl, &val) == 1 && line_pin && !speaker_pin);
    assert(!aic32x4_biquads_ready(&component, lidar_speaker_biquads));
    val.value.enumerated.item[0] = LIDAR_OUTPUT_SPEAKER;
    assert(lidar_output_route_put(&ctl, &val) == 1 && speaker_pin && !line_pin);
    assert(aic32x4_biquads_ready(&component, lidar_speaker_biquads));
    puts("PASS: 90 byte-write faults + 90 ignored replay faults, retries, stale/deferred state, mix/read/mute faults, non-Lidar");
    return 0;
}
'''


class LidarFaultTests(unittest.TestCase):
    def test_actual_c_fault_paths(self):
        codec, machine = CODEC.read_text(), MACHINE.read_text()
        funcs = [function(codec, n) for n in (
            "aic32x4_dacs_off", "aic32x4_write_biquads", "aic32x4_dac_event",
            "aic32x4_biquads_put", "aic32x4_dac_chan", "aic32x4_dac_mix_put",
            "aic32x4_biquads_ready")]
        match = re.search(r"static const u8 lidar_speaker_biquads\[AIC32X4_BIQUAD_BYTES\] = \{.*?\n\};", machine, re.S)
        self.assertIsNotNone(match)
        assert match is not None
        table = match.group()
        funcs += [table, function(machine, "lidar_amp_mute"), function(machine, "lidar_amp_event")]
        # Model the card-control lookup only; execute real codec put callbacks.
        funcs += [r'''
static int lidar_dac_ctl(struct snd_soc_card *card, const char *name,
                         const u8 *bytes, long value) {
    struct snd_ctl_elem_value v = {0}; struct snd_kcontrol k = {0}; int ret;
    (void)card; (void)name;
    if (bytes) {
        memcpy(v.value.bytes.data, bytes, AIC32X4_BIQUAD_BYTES);
        ret = aic32x4_biquads_put(&k, &v);
    } else {
        v.value.integer.value[0] = value;
        ret = aic32x4_dac_mix_put(&k, &v);
    }
    return ret < 0 ? ret : 0;
}
''']
        funcs += [function(machine, n) for n in (
            "lidar_flat_biquads", "lidar_apply_route", "lidar_output_route_put")]
        with tempfile.TemporaryDirectory(prefix="lidar-fault-", dir=os.environ.get("TMPDIR")) as tmp:
            src, exe = Path(tmp) / "fault.c", Path(tmp) / "fault"
            src.write_text(PRELUDE + "\n".join(funcs) + MAIN)
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-Wno-unused-parameter", "-I", str(ROOT), str(src), "-o", str(exe)],
                           check=True, timeout=30)
            subprocess.run([str(exe)], check=True, timeout=10)

    def test_route_retries_quiesce_both_endpoints(self):
        src = MACHINE.read_text()
        route = function(src, "lidar_apply_route")
        self.assertIn('snd_soc_dapm_disable_pin(dapm, "Speaker")', route)
        self.assertIn('snd_soc_dapm_disable_pin(dapm, "Line Out")', route)
        self.assertLess(route.index('priv->amp_gpio, 0'), route.index('lidar_dac_ctl('))
        self.assertNotIn('route == priv->route', function(src, "lidar_output_route_put"))


if __name__ == "__main__":
    unittest.main()
