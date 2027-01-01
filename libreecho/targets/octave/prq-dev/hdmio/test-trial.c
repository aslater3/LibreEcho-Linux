// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error Assertions required
#endif
struct clk { int id; };
struct regmap { unsigned int mux, div; };
static struct clk a1 = {1}, a2 = {2}, sel = {3}, m = {4}, b = {5};
static struct regmap top;
static int writes, fail, skip, read_fail, reads, busy, bad_round, wrong_cache;
static bool second, half;
static int regmap_read(struct regmap *map, unsigned int reg, unsigned int *out)
{
	assert(map == &top && (reg == 0x44 || reg == 0x4c));
	*out = reg == 0x44 ? map->mux : map->div;
	return ++reads == read_fail ? -EIO : 0;
}
#ifdef OCT_CLOCK_OUTPUT_TEST
static int fault, enables, drops, live;
static int clk_prepare_enable(struct clk *c)
{
	assert(c == &b && half && second && !live && writes == 2);
	enables++;
	if (fault == 1) return -EIO;
	live = 1;
	top.mux &= ~0x30U;
	if (fault == 2) top.mux |= 0x10;
	return 0;
}
static void clk_disable_unprepare(struct clk *c)
{
	assert(c == &b && live && writes == 2);
	drops++;
	live = 0;
	if (fault != 3) top.mux |= 0x30;
}
#endif
static int __clk_is_enabled(struct clk *c)
{
#ifdef OCT_CLOCK_OUTPUT_TEST
	if (live) return !(fault == 4 && c == &b);
#endif
	return busy == c->id;
}
static struct clk *__clk_get_hw(struct clk *c) { return c; }
static int clk_hw_is_prepared(struct clk *c) { return busy == 10+c->id; }
static struct clk *clk_get_parent(struct clk *c)
{
	assert(c == &sel); return second ? &a2 : &a1;
}
static int clk_is_match(struct clk *a, struct clk *other) { return a == other; }
static unsigned long clk_get_rate(struct clk *c)
{
	unsigned long rate = second ? 196608000 : 180633600;
	if (wrong_cache == c->id) return 0;
	if (c == &a1) return 180633600;
	if (c == &a2) return 196608000;
	if (c == &sel) return rate;
	assert(c == &m || c == &b);
	return rate / (half ? 16 : 8) / (c == &b ? ((top.div >> 8) & 255U) + 1 : 1);
}
static long clk_round_rate(struct clk *c, unsigned long v)
{
	assert((c == &b && v == 3072000) || (c == &m && v == 11289600)); return bad_round ? 0 : v;
}
static int clk_set_rate(struct clk *c, unsigned long rate)
{
	if (c == &b) {
		assert(second && half && (top.mux & 0x30) == 0x30);
		assert(rate == 3072000 || rate == 1536000);
		if (++writes != skip)
			top.div = (top.div & ~0xff00U) | (rate == 3072000 ? 0x300 : 0x700);
		return fail == writes ? -EIO : 0;
	}
	assert(c == &m && !second && (top.mux & 0x30) == 0x30);
	assert(rate == (writes ? 22579200 : 11289600));
	if (++writes != skip) {
		half = rate == 11289600;
		top.div = (top.div & ~255U) | (half ? 15 : 7);
	}
	return fail == writes ? -EIO : 0;
}
static int clk_set_parent(struct clk *c, struct clk *parent)
{
	assert(c == &sel && half && (top.mux & 0x30) == 0x30);
	assert(parent == (writes == 1 ? &a2 : &a1));
	if (++writes != skip) {
		second = parent == &a2;
		top.mux = (top.mux & ~(1U<<16)) | ((unsigned)second<<16);
	}
	return fail == writes ? -EIO : 0;
}
#define OCT_TRIAL_TEST
#include "clock-trial.inc"
static void reset(void)
{
	top = (struct regmap){0xa5a00030, 0xdead0707};
	writes = fail = skip = read_fail = reads = busy = bad_round = wrong_cache = 0;
	second = half = false;
#ifdef OCT_CLOCK_OUTPUT_TEST
	fault = enables = drops = live = 0;
#endif
}
static void check(int expected, int count)
{
	struct oct_trial t = {&a1,&a2,&sel,&m,&b,&top};
	assert(oct_roundtrip(&t) == expected && writes == count);
	if (count && expected != -EUCLEAN)
		assert(top.mux == 0xa5a00030 && top.div == 0xdead0707 && !second && !half);
}
int main(void)
{
	reset(); check(0,4);
	for (int i=1;i<=4;i++) {
		reset(); fail=i; check(i<3 ? -EIO : -EUCLEAN, i==1 ? 2 : 4);
		reset(); skip=i; check(i<3 ? -ERANGE : -EUCLEAN, i==1 ? 2 : i==3 ? 3 : 4);
	}
#ifdef OCT_CLOCK_OUTPUT_TEST
	for (int i=1; i<=4; i++) {
		reset(); fault=i;
		check(i==1 ? -EIO : i==3 ? -EUCLEAN : -ERANGE, i==3 ? 2 : 4);
		assert(enables == 1 && drops == (i != 1) && !live);
	}
	for (int i=7;i<=12;i++) {
		reset(); read_fail=i; check(i<=8 ? -EIO : -EUCLEAN, i==9 || i==10 ? 2 : 4);
		assert(enables == 1 && drops == 1 && !live);
	}
	puts("PASS output clock model: paired gating, stale gate hold, read errors, balanced release");
#endif
#ifdef OCT_CLOCK_OUTPUT_TEST
	for (int i=1;i<=6;i++) {
#else
	for (int i=1;i<=8;i++) {
#endif
		reset(); read_fail=i; check(i>6 ? -EUCLEAN : -EIO, i<=2 ? 0 : i<=4 ? 2 : 4);
	}
	for (int i=1;i<=5;i++) { reset(); wrong_cache=i; check(-ERANGE,0); }
	for (int i=13;i<=15;i++) { reset(); busy=i; check(-EBUSY,0); }
	for (int i=4;i<=5;i++) {
		reset(); busy=i; check(-EBUSY,0);
		reset(); top.mux &= ~(1U<<i); check(-EBUSY,0);
	}
	reset(); top.div ^= 0x100; check(-ERANGE,0);
	reset(); top.mux |= 1U<<16; check(-ERANGE,0);
	reset(); bad_round=1; check(-ERANGE,0);
	puts("PASS gated trial: exact rates, gate refusal, partial writes, raw reads, rollback failures");
	return 0;
}
