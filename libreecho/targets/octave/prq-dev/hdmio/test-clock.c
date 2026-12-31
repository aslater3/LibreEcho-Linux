// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
struct device_node { int unused; };
struct clk { unsigned int id; unsigned long rate; };

static struct clk hw[] = {{0,26000000},{1,196608000},{2,24576000},
			  {3,196608000},{4,12288000},{5,1536000}};
static struct clk parent = {1,196608000};
static struct device_node node;
static int missing = -1, alias = -1, acquire_error = -1, no_parent;
static int gets, held, refs, block, reports;
static struct clk *stack[6];
#define IS_ERR(p) ((p) == &error_clk)
#define IS_ERR_OR_NULL(p) (!(p) || IS_ERR(p))
#define PTR_ERR(p) (-EAGAIN)
#define pr_info(...) (++reports)
static struct clk error_clk;
static int of_machine_is_compatible(const char *s)
{
	assert(!strcmp(s, "amzn,octave-prq")); return block != 1;
}
static struct device_node *of_find_node_by_path(const char *s)
{
	assert(!strcmp(s, "/soc/audio-controller@11140000"));
	if (block == 2) return NULL;
	++refs; return &node;
}
static void of_node_put(struct device_node *np) { assert(np == &node && !held); --refs; }
static int of_device_is_compatible(struct device_node *np, const char *s)
{
	assert(np == &node && !strcmp(s, "mediatek,mt8516-afe-pcm")); return block != 3;
}
static int of_property_match_string(struct device_node *np, const char *k, const char *v)
{
	assert(np == &node && !strcmp(k,"status") && !strcmp(v,"disabled"));
	return block == 4 ? -EINVAL : 0;
}
static int of_device_is_available(struct device_node *np) { assert(np == &node); return block == 5; }
static struct clk *of_clk_get_by_name(struct device_node *np, const char *s)
{
	const char *names[] = {"top_pdn_audio", "aud2", "engen2", "i2s4_m_sel",
			       "apll12_div4", "apll12_div4b"};
	int i = gets++;
	assert(np == &node && refs == 1 && i < 6 && !strcmp(s, names[i]));
	if (i == acquire_error) return &error_clk;
	if (i == missing) return NULL;
	return stack[held++] = &hw[i == alias ? 0 : i];
}
static void clk_put(struct clk *c) { assert(held && stack[--held] == c); }
static int clk_is_match(struct clk *a, struct clk *b) { return a->id == b->id; }
static struct clk *clk_get_parent(struct clk *c)
{
	assert(c == &hw[3]); return no_parent ? NULL : &parent;
}
static unsigned long clk_get_rate(struct clk *c) { return c->rate; }
#include "clock-audit.c"
static void check(int expected)
{
	gets = reports = 0;
	assert(oct_clock_audit() == expected);
	assert(!refs && !held);
	if (block) assert(!gets);
	assert(reports == (!block && missing < 0 && acquire_error < 0 && alias < 0));
}
int main(void)
{
	for (block = 5; block; --block) check(-ENODEV);
	check(0);
	for (int i=0; i<6; ++i) {
		unsigned long saved = hw[i].rate;
		acquire_error = i; check(-EAGAIN); acquire_error = -1;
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