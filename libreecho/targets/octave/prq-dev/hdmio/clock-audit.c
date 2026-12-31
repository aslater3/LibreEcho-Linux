// SPDX-License-Identifier: GPL-2.0-only
/* Optional built-in snapshot. No platform device, driver or clock changes. */
#ifdef __KERNEL__
#include <linux/clk.h>
#include <linux/init.h>
#include <linux/of.h>
#include <linux/printk.h>
#include <linux/err.h>
#include <linux/errno.h>
#endif
#include "contract.h"

enum oct_clock { BUS, AUD2, ENGEN2, SELECTOR, MCLK, BCLK, NUM_CLOCKS };

/* The disabled AFE must never be populated just to inspect its clocks. */
static int oct_clock_audit(void)
{
	static const char * const names[NUM_CLOCKS] = {
		"top_pdn_audio", "aud2", "engen2", "i2s4_m_sel",
		"apll12_div4", "apll12_div4b",
	};
	struct device_node *np;
	struct clk *clocks[NUM_CLOCKS], *parent;
	unsigned long rates[NUM_CLOCKS];
	int i, j, held = 0, ret = -ENODEV;
	bool aud2;

	if (!of_machine_is_compatible("amzn,octave-prq"))
		return -ENODEV;
	np = of_find_node_by_path("/soc/audio-controller@11140000");
	if (!np)
		return -ENODEV;
	if (!of_device_is_compatible(np, "mediatek,mt8516-afe-pcm") ||
	    of_property_match_string(np, "status", "disabled") != 0 ||
	    of_device_is_available(np))
		goto out;
	for (i = 0; i < NUM_CLOCKS; ++i) {
		clocks[i] = of_clk_get_by_name(np, names[i]);
		if (IS_ERR_OR_NULL(clocks[i])) {
			if (IS_ERR(clocks[i]))
				ret = PTR_ERR(clocks[i]);
			goto out;
		}
		++held;
		for (j = 0; j < i; ++j)
			if (clk_is_match(clocks[i], clocks[j]))
				goto out;
	}
	parent = clk_get_parent(clocks[SELECTOR]);
	aud2 = !IS_ERR_OR_NULL(parent) && clk_is_match(parent, clocks[AUD2]);
	for (i = 0; i < NUM_CLOCKS; ++i)
		rates[i] = clk_get_rate(clocks[i]);
	pr_info("octave-ccf: bus=%lu aud2=%lu engen2=%lu i2s4=%lu mclk=%lu bclk=%lu parent_aud2=%d\n",
		rates[BUS], rates[AUD2], rates[ENGEN2], rates[SELECTOR],
		rates[MCLK], rates[BCLK], aud2);
	if (!aud2)
		goto out;
	ret = -ERANGE;
	if (!rates[BUS] || rates[AUD2] != OCT_RATE * 4096UL ||
	    rates[ENGEN2] != OCT_RATE * 512UL || rates[SELECTOR] != OCT_RATE * 4096UL ||
	    rates[MCLK] != OCT_RATE * 256UL || rates[BCLK] != OCT_RATE * 32UL)
		goto out;
	ret = 0;
out:
	while (held)
		clk_put(clocks[--held]);
	of_node_put(np);
	return ret;
}

#ifdef __KERNEL__
static int __init octave_clock_snapshot(void)
{
	int ret = oct_clock_audit();

	pr_info("octave-ccf: snapshot_rc=%d activation=blocked\n", ret);
	return 0; /* A diagnostic mismatch must not abort boot. */
}
late_initcall(octave_clock_snapshot);
#endif
