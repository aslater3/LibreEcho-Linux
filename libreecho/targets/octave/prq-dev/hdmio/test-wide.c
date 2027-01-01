// SPDX-License-Identifier: GPL-2.0-only
#define main old_trial
#include "test-trial.c"
#undef main
#define OCT_WIDE_TEST
#include "route.h"
#include "wide-clock.inc"
static unsigned int regs[1024], saved[1024], sent, lost, visits;
static unsigned char ring[6144];
static unsigned int rd(void *ctx, unsigned int off)
{
	assert(ctx == regs && off < sizeof(regs) && !(off & 3));
	return regs[off/4];
}
static void wr(void *ctx, unsigned int off, unsigned int val)
{
	assert(ctx == regs && sent < 18);
	assert(off == oct_route_reg[sent < 9 ? sent : 17 - sent] || lost);
	if (off == 0x370 || off == 0x548) assert(!(val & 1));
	assert(off != 0x10 && off != 0x3a4 && off != 0x1f8);
	if (++sent != lost) regs[off/4] = val;
}
static int visit(struct oct_trial *t, void *ctx)
{
	struct oct_wire w = { .mclk = clk_get_rate(t->m), .bclk = clk_get_rate(t->b),
		.rate = 48000, .div = top.div, .fmt = 0x40, .clock = 2 };
	struct oct_mmio io = {ctx, rd, wr};
	struct oct_route_log log;
	int rc;

	visits++;
	assert((top.mux & 0x10030) == 0x10030 && (top.div & 0xffff) == 0x030f);
	rc = oct_wide_cycle(&io, &log, &w, ring, 0x42000000);
	if (!rc) {
		assert(log.attempted == 9 && log.undone == 9);
		assert(log.seen[5] == 0x42000000 && log.seen[6] == 0x420017ff);
		assert(log.seen[4] == 0x300003ff && log.seen[0] == 0x1f00221c);
	}
	return rc;
}
static void init(void)
{
	reset(); sent = lost = visits = 0;
	memset(regs, 0, sizeof(regs));
	regs[0x34/4] = 0x40000;
	regs[0x3d8/4] = 0x3ff;
	memcpy(saved, regs, sizeof(regs));
}
static int trial(void)
{
	struct oct_trial t = {&a1,&a2,&sel,&m,&b,&top};
	int rc = wide_clocks(&t, visit, regs);
	if (rc != -EUCLEAN) {
		assert(!memcmp(saved, regs, sizeof(regs)));
		assert(top.div == 0xdead0707 && top.mux == 0xa5a00030);
	}
	return rc;
}
int main(void)
{
	int i;
	init(); assert(!trial() && visits == 1 && sent == 18 && writes == 6);
	for (i = 1; i <= 6; i++) {
		init(); fail = i; assert(trial());
		init(); skip = i; assert(trial());
	}
	for (i = 1; i <= 18; i++) {
		init(); lost = i; assert(trial() == (i <= 9 ? -EIO : -EUCLEAN));
	}
	init(); ring[6143] = 1; assert(trial() == -EILSEQ && !sent);
	puts("PASS gated I2S64 roundtrip, all six clock setter failures/skips, 18 dropped writes, dirty ring");
}
