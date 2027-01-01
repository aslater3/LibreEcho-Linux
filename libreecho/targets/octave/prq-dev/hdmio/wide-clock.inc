/* SPDX-License-Identifier: GPL-2.0-only */
/* Both output gates remain closed. Caller owns the bus and codec mutex. */
static int wide_match(struct oct_trial *t)
{
	unsigned int mux, div;

	if (regmap_read(t->top, 0x44, &mux) || regmap_read(t->top, 0x4c, &div))
		return -EIO;
	if ((mux & 0x10030) != 0x10030 || (div & 0xffff) != 0x030f ||
	    __clk_is_enabled(t->b) || __clk_is_enabled(t->m) ||
	    clk_hw_is_prepared(__clk_get_hw(t->b)) ||
	    clk_hw_is_prepared(__clk_get_hw(t->m)) ||
	    clk_hw_is_prepared(__clk_get_hw(t->sel)) ||
	    !clk_is_match(clk_get_parent(t->sel), t->aud2) ||
	    clk_get_rate(t->sel) != 196608000 || clk_get_rate(t->m) != 12288000 ||
	    clk_get_rate(t->b) != 3072000)
		return -ERANGE;
	return 0;
}

static int wide_clocks(struct oct_trial *t, int (*visit)(struct oct_trial *, void *), void *ctx)
{
	int rc = oct_match(t, false, false);
	unsigned int mux;

	if (rc)
		return rc;
	if (clk_round_rate(t->m, 11289600) != 11289600)
		return -ERANGE;
	rc = clk_set_rate(t->m, 11289600);
	if (!rc)
		rc = oct_match(t, false, true);
	if (!rc) {
		rc = clk_set_parent(t->sel, t->aud2);
		if (!rc)
			rc = oct_match(t, true, true);
		if (!rc && clk_round_rate(t->b, 3072000) != 3072000)
			rc = -ERANGE;
		if (!rc) {
			rc = clk_set_rate(t->b, 3072000);
			if (!rc)
				rc = wide_match(t);
			if (!rc)
				rc = visit(t, ctx);
			if (rc == -EUCLEAN || regmap_read(t->top, 0x44, &mux) ||
			    (mux & 0x10030) != 0x10030 || __clk_is_enabled(t->b) ||
			    __clk_is_enabled(t->m) || clk_set_rate(t->b, 1536000) ||
			    oct_match(t, true, true))
				return -EUCLEAN;
		}
		if (regmap_read(t->top, 0x44, &mux) || (mux & 0x30) != 0x30 ||
		    clk_set_parent(t->sel, t->aud1) || oct_match(t, false, true))
			return -EUCLEAN;
	}
	if (regmap_read(t->top, 0x44, &mux) || (mux & 0x10030) != 0x30 ||
	    !clk_is_match(clk_get_parent(t->sel), t->aud1) ||
	    clk_set_rate(t->m, 22579200) || oct_match(t, false, false))
		return -EUCLEAN;
	return rc;
}
