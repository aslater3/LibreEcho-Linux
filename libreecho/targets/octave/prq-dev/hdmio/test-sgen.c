// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "sgen.h"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned int regs[1024], saved[1024], writes, lost, activations, phase;
static int expire, missing, stray, timeout_phase;
static unsigned int rd(void *ctx, unsigned int reg)
{
	assert(ctx == regs && !(reg & 3) && reg < sizeof(regs));
	return regs[reg/4];
}
static void wr(void *ctx, unsigned int reg, unsigned int val)
{
	assert(ctx == regs && (reg == 0 || reg == 12 || reg == 0x548 ||
			       reg == 0x54c || reg == 0x1f8));
	if (reg == OCT_SGEN && (val & (1U << 28))) {
		assert(val == 0x11071071 && rd(ctx, 0x548) == 0x1f00221d);
		assert(++activations == 1);
	}
	if (++writes != lost) regs[reg/4] = val;
}
/* Host model of timer callbacks; the real hrtimer has its own virt suite. */
struct oct_cutoff { int pending, used, expired, failed, deadline, timer; };
static struct oct_cutoff serial_timer;
static struct oct_pad_stats serial_stats;
static void *serial_pins;
static void *context;
static int (*off)(void *);
#define raw_spin_lock_irqsave(lock,f) ((f) = 0)
#define raw_spin_unlock_irqrestore(lock,f) ((void)(f))
#define ktime_before(a,b) ((a)<(b))
static int tick;
#define ktime_get() (serial_timer.expired ? 20 : tick++)
#define READ_ONCE(x) (x)
#define usleep_range(a,b) ((void)0)
#define hrtimer_cancel(x) ((void)0)
#define dev_info(dev,fmt,...) ((void)s)
static int oct_cutoff_begin(struct oct_cutoff *c, void *ctx, int (*edge)(void *), int (*stop)(void *))
{
	context = ctx; off = stop;
	c->pending = c->used = 1; c->deadline = 20;
	return edge(ctx);
}
static int oct_cutoff_finish(struct oct_cutoff *c)
{
	if (c->pending && off(context)) return -EUCLEAN;
	c->pending = 0;
	return c->expired ? -ETIMEDOUT : 0;
}
static int octave_sample_pads(void *pins, struct oct_pad_stats *s, int quiet)
{
	assert(!pins && !quiet && phase < 3);
	assert(rd(regs, OCT_SGEN) == (phase == 1 ? OCT_SGEN_ON : 0x100100));
	*s = (struct oct_pad_stats){ .ies = OCT_DIN_MASK, .edges = 97, .changes = 0x308 };
	if (phase == 1 || stray == (int)phase) {
		s->changes |= 0xe0;
		for (int j = 0; j < 3; j++) s->transitions[j] = j == missing ? 7 : 64;
	}
	phase++;
	if (expire == (int)phase) {
		assert(!off(context)); serial_timer.expired = 1; serial_timer.pending = 0;
	}
	return (int)phase == timeout_phase ? -ETIMEDOUT : 0;
}
#include "sgen-pulse.inc"
static int run(int drop, int expiry, int lane, int noise, int stall)
{
	struct oct_mmio io = {regs, rd, wr};
	memset(regs, 0, sizeof(regs));
	regs[0] = OCT_SERIAL_GATES; regs[3] = 0x60000004; regs[0x1f8/4] = 0x100100;
	memcpy(saved, regs, sizeof(regs));
	serial_timer = (struct oct_cutoff){0}; serial_stats.ies = OCT_DIN_MASK;
	tick = 0; phase = writes = activations = 0; lost = drop; expire = expiry;
	missing = lane; stray = noise; timeout_phase = stall;
	int rc = serial_cycle(&io, serial_pulse);
	if (rc != -EUCLEAN) assert(!memcmp(saved, regs, sizeof(regs)));
	assert(!(regs[0x548/4] & 1) && !(regs[0x1f8/4] & (1U << 28)));
	return rc;
}
int main(void)
{
	assert(!run(0,0,-1,-1,0) && activations == 1 && phase == 3 && writes == 13);
	for (int i = 1; i <= 13; i++) {
		int rc = run(i,0,-1,-1,0);
		/* Stop writes the same already-restored value again. */
		assert(i == 8 ? !rc : rc < 0);
	}
	for (int i = 1; i <= 3; i++) {
		assert(run(0,0,i-1,-1,0) == -ENODATA && phase == 3);
		assert(run(0,0,-1,-1,i) == -ETIMEDOUT);
		assert(run(0,i,-1,-1,0) == -ETIMEDOUT);
	}
	assert(run(0,0,-1,0,0) == -EBUSY && !activations);
	assert(run(0,0,-1,2,0) == -EBUSY);
	struct oct_pad_stats s = {0};
	assert(!oct_pad_feed(&s, 0, 0, 50));
	assert(!oct_pad_feed(&s, 0x80, 200, 250));
	assert(!oct_pad_feed(&s, 0x40, 400, 450));
	assert(s.transitions[0] == 2 && s.transitions[1] == 1 && !s.transitions[2]);
	assert(!oct_pad_feed(&s, 0x20, 6000, 6050));
	assert(!s.transitions[0] && !s.transitions[1] && !s.transitions[2]);
	puts("PASS muted SGEN: baseline/source/restore, lane loss, noise, expiry, sample stalls, dropped writes");
}
