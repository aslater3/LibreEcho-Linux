// SPDX-License-Identifier: GPL-2.0-only
/* Standalone compile target only. No probe, registration or clock changes. */
#ifdef __KERNEL__
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/errno.h>
#endif
#include "contract.h"

enum oct_clock { BUS, AUD2, ENGEN2, SELECTOR, MCLK, BCLK, NUM_CLOCKS };

int oct_clock_audit(struct device *dev);

/* Sleepable snapshot, not a reservation or a physical clock measurement. */
int oct_clock_audit(struct device *dev)
{
	struct clk_bulk_data clocks[NUM_CLOCKS] = {
		[BUS] = { .id = "top_pdn_audio" },
		[AUD2] = { .id = "aud2" },
		[ENGEN2] = { .id = "engen2" },
		[SELECTOR] = { .id = "i2s4_m_sel" },
		[MCLK] = { .id = "apll12_div4" },
		[BCLK] = { .id = "apll12_div4b" },
	};
	struct clk *parent;
	int i, j, ret;

	if (!dev)
		return -EINVAL;
	ret = clk_bulk_get(dev, NUM_CLOCKS, clocks);
	if (ret)
		return ret; /* bulk API unwinds partial acquisition */
	ret = -ENODEV;
	for (i = 0; i < NUM_CLOCKS; ++i) {
		if (!clocks[i].clk)
			goto out;
		for (j = 0; j < i; ++j)
			if (clk_is_match(clocks[i].clk, clocks[j].clk))
				goto out;
	}
	parent = clk_get_parent(clocks[SELECTOR].clk);
	if (IS_ERR_OR_NULL(parent) || !clk_is_match(parent, clocks[AUD2].clk))
		goto out;
	ret = -ERANGE;
	if (!clk_get_rate(clocks[BUS].clk) ||
	    clk_get_rate(clocks[AUD2].clk) != OCT_RATE * 4096UL ||
	    clk_get_rate(clocks[ENGEN2].clk) != OCT_RATE * 512UL ||
	    clk_get_rate(clocks[SELECTOR].clk) != OCT_RATE * 4096UL ||
	    clk_get_rate(clocks[MCLK].clk) != OCT_RATE * 256UL ||
	    clk_get_rate(clocks[BCLK].clk) != OCT_RATE * 32UL)
		goto out;
	ret = 0;
out:
	clk_bulk_put(NUM_CLOCKS, clocks);
	return ret;
}
