/* SPDX-License-Identifier: GPL-2.0-only */
/* Explicit lab-only inclusion in the muted codec driver, never auto-run. */
#ifndef OCT_TRIAL_TEST
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>
#endif
struct oct_trial {
	struct clk *aud1, *aud2, *sel, *m, *b;
	struct regmap *top;
};

/* DIV4 and DIV4B are active-low gates. Refuse even a bootloader-held gate.
 * Verify physical register fields separately from cached CCF values. */
static int oct_match(struct oct_trial *t, bool second, bool half)
{
	unsigned int mux, div;
	unsigned long src = second ? 196608000UL : 180633600UL;
	unsigned long m = src / (half ? 16 : 8);

	if (regmap_read(t->top, 0x44, &mux) || regmap_read(t->top, 0x4c, &div))
		return -EIO;
	if ((mux & 0x30) != 0x30 || __clk_is_enabled(t->m) || __clk_is_enabled(t->b) ||
	    clk_hw_is_prepared(__clk_get_hw(t->sel)) ||
	    clk_hw_is_prepared(__clk_get_hw(t->m)) || clk_hw_is_prepared(__clk_get_hw(t->b)))
		return -EBUSY;
	if (!!(mux & (1U << 16)) != second || (div & 0xffff) != (half ? 0x070f : 0x0707) ||
	    !clk_is_match(clk_get_parent(t->sel), second ? t->aud2 : t->aud1) ||
	    clk_get_rate(t->aud1) != 180633600UL || clk_get_rate(t->aud2) != 196608000UL ||
	    clk_get_rate(t->sel) != src || clk_get_rate(t->m) != m || clk_get_rate(t->b) != m / 8)
		return -ERANGE;
	return 0;
}

#ifdef OCT_CLOCK_OUTPUT_TEST
/* DIV4B is a child of DIV4. A single clock reference enables both.
 * Never reparent a live or unverified clock pair. No AFE access. */
static int oct_output_trial(struct oct_trial *t)
{
	unsigned int mux, div;
	int rc = clk_prepare_enable(t->b);

	if (!rc) {
		if (regmap_read(t->top, 0x44, &mux) || regmap_read(t->top, 0x4c, &div))
			rc = -EIO;
		else if ((mux & 0x30) || !(mux & (1U << 16)) ||
			 (div & 0xffff) != 0x070f ||
			 !__clk_is_enabled(t->m) || !__clk_is_enabled(t->b) ||
			 !clk_is_match(clk_get_parent(t->sel), t->aud2) ||
			 clk_get_rate(t->sel) != 196608000UL ||
			 clk_get_rate(t->m) != 12288000UL ||
			 clk_get_rate(t->b) != 1536000UL)
			rc = -ERANGE;
		clk_disable_unprepare(t->b);
	}
	return oct_match(t, true, true) ? -EUCLEAN : rc;
}
#endif

static int oct_roundtrip(struct oct_trial *t)
{
	int rc = oct_match(t, false, false), restore = 0;

	if (rc)
		return rc;
	if (clk_round_rate(t->m, 11289600) != 11289600)
		return -ERANGE;
	/* Change only DIV4; DIV4B stays at /8 throughout. Never set a PLL rate. */
	rc = clk_set_rate(t->m, 11289600);
	if (!rc)
		rc = oct_match(t, false, true);
	if (!rc) {
		rc = clk_set_parent(t->sel, t->aud2);
		if (!rc)
			rc = oct_match(t, true, true);
#ifdef OCT_CLOCK_OUTPUT_TEST
		if (!rc) {
			rc = oct_output_trial(t);
			if (rc == -EUCLEAN)
				return rc;
		}
#endif
		/* Even a failed setter may have changed hardware. */
		restore = clk_set_parent(t->sel, t->aud1);
	}
	/* Do not ask for an AUD1-derived rate if the parent failed to return. */
	if (!clk_is_match(clk_get_parent(t->sel), t->aud1) ||
	    clk_get_rate(t->sel) != 180633600UL)
		return -EUCLEAN;
	if (clk_set_rate(t->m, 22579200) || restore || oct_match(t, false, false))
		return -EUCLEAN;
	return rc;
}

#ifndef OCT_TRIAL_TEST
static int oct_run_trial(void)
{
	static const char * const names[] = {"aud1", "aud2", "i2s4_m_sel", "apll12_div4", "apll12_div4b"};
	static const char * const expected[] = {"rg_aud1", "rg_aud2", "aud_i2s4_m_sel", "apll12_div4", "apll12_div4b"};
	struct clk *c[ARRAY_SIZE(names)];
	struct device_node *np;
	struct oct_trial trial;
	int n = 0, rc = -ENODEV;

	if (!of_machine_is_compatible("amzn,octave-prq"))
		return rc;
	np = of_find_node_by_path("/soc/audio-controller@11140000");
	if (!np)
		return rc;
	if (of_device_is_available(np) || of_property_match_string(np, "status", "disabled") ||
	    !of_device_is_compatible(np, "mediatek,mt8516-afe-pcm"))
		goto out;
	while (n < ARRAY_SIZE(names)) {
		c[n] = of_clk_get_by_name(np, names[n]);
		if (IS_ERR_OR_NULL(c[n]))
			goto out;
		n++;
		if (strcmp(__clk_get_name(c[n-1]), expected[n-1]))
			goto out;
	}
	trial = (struct oct_trial){c[0], c[1], c[2], c[3], c[4],
		syscon_regmap_lookup_by_compatible("mediatek,mt8167-topckgen")};
	if (!IS_ERR_OR_NULL(trial.top))
		rc = oct_roundtrip(&trial);
out:
	while (n)
		clk_put(c[--n]);
	of_node_put(np);
	return rc;
}

static bool oct_trial_used;
static ssize_t octave_clock_trial_store(struct device *dev, struct device_attribute *attr,
				       const char *buf, size_t count)
{
	struct oct *o = dev_get_drvdata(dev);
	int rc = -EPERM;

#ifdef OCT_CLOCK_OUTPUT_TEST
	const char *request = "muted-clock-output";
#else
	const char *request = "gated-roundtrip";
#endif
	if (!capable(CAP_SYS_RAWIO) || !sysfs_streq(buf, request))
		return -EPERM;
	mutex_lock(&o->lock);
	if (!oct_trial_used && level(o) == 0 && !safe(o) &&
	    !gpiod_get_value_cansleep(o->fault) && !gpiod_get_value_cansleep(o->otw)) {
		oct_trial_used = true;
		rc = oct_run_trial();
		if (safe(o) || gpiod_get_value_cansleep(o->fault) || gpiod_get_value_cansleep(o->otw)) {
			hold_reset(o->reset);
			rc = -EUCLEAN;
		}
#ifdef OCT_CLOCK_OUTPUT_TEST
		dev_info(dev, "muted-clock-output rc=%d playback=0\n", rc);
#else
		dev_info(dev, "gated clock roundtrip rc=%d playback=0\n", rc);
#endif
	}
	mutex_unlock(&o->lock);
	if (rc)
		return rc;
	return count;
}
static DEVICE_ATTR_WO(octave_clock_trial);
#endif
