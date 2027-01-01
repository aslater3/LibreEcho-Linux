/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/i2c.h>
#include "wide-clock.inc"
static void *wide_cpu;
static dma_addr_t wide_dma;
static int wide_visit(struct oct_trial *t, void *ctx)
{
	const struct oct_mmio io = { NULL, oct_read, oct_write };
	struct oct_route_log report;
	struct i2c_client *c = ctx;
	struct oct_wire w = { .rate = OCT_RATE, .mclk = clk_get_rate(t->m),
		.bclk = clk_get_rate(t->b) };
	unsigned int i;
	int rc = -EIO;

	if (regmap_read(t->top, 0x4c, &w.div) || !oct_idle(&io) ||
	    i2c_smbus_read_byte_data(c, 2) != 0x81 ||
	    i2c_smbus_read_byte_data(c, 14) != 63 ||
	    i2c_smbus_read_byte_data(c, 6) != 0)
		return -EIO;
	w.mode = i2c_smbus_read_byte_data(c, 3);
	w.fmt = i2c_smbus_read_byte_data(c, 4);
	w.misc = i2c_smbus_read_byte_data(c, 5);
	if (w.mode || w.fmt != 0x40 || w.misc)
		return -EPROTO;
	/* DS585F3 table 12: manual OMCK. Keep global PDN and DAC mute. */
	if (i2c_smbus_write_byte_data(c, 6, 2))
		goto restore;
	w.clock = i2c_smbus_read_byte_data(c, 6);
	if (w.clock != 2 || wide_match(t))
		goto restore;
	dev_info(&owner->dev, "wide gated m=%u b=%u div=%04x codec06=%02x bytes=%u\n",
		 w.mclk, w.bclk, w.div & 0xffff, w.clock, OCT_WIDE_BYTES);
	rc = oct_wide_cycle(&io, &report, &w, wide_cpu, wide_dma);
	for (i = 0; i < report.attempted; i++)
		dev_info(&owner->dev, "reg=%03x old=%08x set=%08x seen=%08x restored=%08x\n",
			 oct_route_reg[i], report.old[i], report.set[i], report.seen[i],
			 report.restored[i]);
	if (wide_match(t))
		rc = -EUCLEAN;
restore:
	if (i2c_smbus_write_byte_data(c, 6, 0) || i2c_smbus_read_byte_data(c, 6) != 0)
		return -EUCLEAN;
	return rc;
}

int octave_wide_only(struct i2c_client *c);
int octave_wide_only(struct i2c_client *c)
{
	static const char * const names[] = {"aud1", "aud2", "i2s4_m_sel", "apll12_div4", "apll12_div4b"};
	static const char * const expect[] = {"rg_aud1", "rg_aud2", "aud_i2s4_m_sel", "apll12_div4", "apll12_div4b"};
	struct clk *clks[5];
	struct oct_trial t;
	unsigned int i;
	int rc;

	guard(mutex)(&owner_lock);
	if (!owner || used || __clk_is_enabled(bus) ||
	    clk_hw_is_prepared(__clk_get_hw(bus)) || clk_get_rate(bus) != 26000000)
		return -EBUSY;
	used = true;
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		clks[i] = devm_clk_get(&owner->dev, names[i]);
		if (IS_ERR_OR_NULL(clks[i]) || strcmp(__clk_get_name(clks[i]), expect[i]))
			return -ENODEV;
	}
	t = (struct oct_trial){clks[0], clks[1], clks[2], clks[3], clks[4],
		syscon_regmap_lookup_by_compatible("mediatek,mt8167-topckgen")};
	if (IS_ERR_OR_NULL(t.top))
		return -ENODEV;
	/* One pinned allocation per boot; never reuse after handoff. */
	wide_cpu = dma_alloc_coherent(&owner->dev, OCT_WIDE_BYTES, &wide_dma, GFP_KERNEL);
	if (!wide_cpu)
		return -ENOMEM;
	memset(wide_cpu, 0, OCT_WIDE_BYTES);
	dma_wmb();
	rc = clk_prepare_enable(bus);
	if (rc)
		return rc;
	if (!__clk_is_enabled(bus) || clk_get_rate(bus) != 26000000)
		rc = -EIO;
	else
		rc = wide_clocks(&t, wide_visit, c);
	if (rc == -EUCLEAN)
		return rc;
	clk_disable_unprepare(bus);
	if (__clk_is_enabled(bus) || clk_hw_is_prepared(__clk_get_hw(bus)))
		return -EUCLEAN;
	return rc;
}
