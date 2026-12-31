// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
struct device { int unused; };
struct clk { unsigned int id; unsigned long rate; };
struct clk_bulk_data { const char *id; struct clk *clk; };
static struct clk hw[] = {{0,26000000},{1,196608000},{2,24576000},
			  {3,196608000},{4,12288000},{5,1536000}};
static struct clk parent = {1,196608000};
static int missing = -1, alias = -1, acquire_error, puts_count, no_parent;
#define IS_ERR_OR_NULL(p) (!(p))
static int clk_bulk_get(struct device *dev, int n, struct clk_bulk_data *c)
{
	const char *names[] = {"top_pdn_audio", "aud2", "engen2", "i2s4_m_sel",
			       "apll12_div4", "apll12_div4b"};
	assert(dev && n == 6);
	if (acquire_error) return acquire_error;
	for (int i = 0; i < n; ++i) {
		assert(!strcmp(c[i].id, names[i]));
		c[i].clk = i == missing ? NULL : &hw[i == alias ? 0 : i];
	}
	return 0;
}
static void clk_bulk_put(int n, struct clk_bulk_data *c)
{
	assert(n == 6 && c); ++puts_count;
}
static int clk_is_match(struct clk *a, struct clk *b) { return a->id == b->id; }
static struct clk *clk_get_parent(struct clk *c)
{
	assert(c == &hw[3]); return no_parent ? NULL : &parent;
}
static unsigned long clk_get_rate(struct clk *c) { return c->rate; }
#include "clock-audit.c"
static void check(int expected)
{
	struct device d = {0};
	puts_count = 0;
	assert(oct_clock_audit(&d) == expected);
	assert(puts_count == !acquire_error);
}
int main(void)
{
	assert(oct_clock_audit(NULL) == -EINVAL);
	acquire_error = -EAGAIN; check(-EAGAIN); acquire_error = 0;
	check(0);
	for (int i=0; i<6; ++i) {
		unsigned long saved = hw[i].rate;
		missing = i; check(-ENODEV); missing = -1;
		hw[i].rate = 0; check(-ERANGE);
		if (i) {
			hw[i].rate = saved+1; check(-ERANGE);
			alias = i; check(-ENODEV); alias = -1;
		}
		hw[i].rate = saved;
	}
	no_parent = 1; check(-ENODEV); no_parent = 0;
	parent.id = 0; check(-ENODEV); parent.id = 1;
	check(0);
	assert(oct_activation_gate() == -EPERM);
	puts("PASS clock acquisition, distinct handles, parent/rates, balanced release, activation blocked");
	return 0;
}
