// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "watch.c"
#ifdef NDEBUG
#error Assertions required
#endif
#define BASE 0x42000000U
struct sim {
	unsigned int rate, ring, step, burst, n, clears, fail, unsafe, stalled, backwards;
	int no_drain, bad_clear, absent, invalid, skip, dropped, late, rewind;
	unsigned long long us;
};
static int clear(void *ctx, unsigned int reg, unsigned int mask)
{
	struct sim *s = ctx;
	assert(reg == OCT_HDMI_CON0 && mask == 1 && !s->clears);
	s->clears++;
	if (s->rewind) s->us = 0;
	return s->bad_clear;
}
static int rd(void *ctx, unsigned int reg, unsigned int *value)
{
	struct sim *s = ctx;
	if (reg == OCT_HDMI_CON0) {
		*value = !s->clears && !s->dropped;
		return 0;
	}
	assert(reg == OCT_HDMI_CUR && !s->clears);
	if (++s->n == s->fail) return -EIO;
	s->us += s->step;
	*value = BASE + (s->stalled ? 0 : (s->us * s->rate / 1000 / s->burst * s->burst) % s->ring);
	if (s->backwards && s->n == 3) *value = BASE + 32;
	if (s->invalid) *value = BASE + 6144U;
	if (s->skip) *value = 0;
	if (s->late) s->us += OCT_STOP_US;
	return 0;
}
static int drain(void *ctx) { return !((struct sim *)ctx)->no_drain; }
static int safe(void *ctx) { struct sim *s = ctx; return s->unsafe != s->n + 1; }
static unsigned long long now(void *ctx) { return ((struct sim *)ctx)->us; }
static void check(struct sim s, int progress, int stop)
{
	struct oct_watch w = { .base = BASE };
	struct oct_stop_ops ops = {clear, rd, drain, now};
	if (!s.rate) s.rate = 1152;
	if (!s.ring) s.ring = 6144;
	if (!s.burst) s.burst = 16;
	if (!s.step) s.step = 250;
	if (s.absent) ops.drained = NULL;
	assert(oct_watch_stop(&w, &ops, safe, &s) == (stop ? stop : progress));
	assert(w.progress_rc == progress && w.stop_rc == stop);
	assert(w.stop == (stop ? OCT_QUARANTINE : OCT_DRAINED));
	if (!progress) assert(w.wraps && w.bytes >= 6144);
	assert(oct_watch_stop(&w, &ops, safe, &s) == -ESHUTDOWN && s.clears == 1);
}
int main(void)
{
	for (unsigned int b = 8; b <= 128; b *= 2)
		check((struct sim){.burst=b,.step=211}, 0, 0);
	for (unsigned int i = 1; i <= 33; i++) {
		check((struct sim){.unsafe=i}, -EPERM, 0);
		check((struct sim){.fail=i}, -EIO, 0);
	}
	check((struct sim){.rate=576}, -ERANGE, 0);
	check((struct sim){.ring=3072}, -ERANGE, 0);
	check((struct sim){.rate=2304}, -ERANGE, 0);
	check((struct sim){.step=1999}, 0, 0);
	check((struct sim){.backwards=1}, -ERANGE, 0);
	check((struct sim){.invalid=1}, -ERANGE, 0);
	check((struct sim){.skip=1}, -ERANGE, 0);
	check((struct sim){.stalled=1}, -ERANGE, 0);
	check((struct sim){.step=1}, -ETIMEDOUT, 0);
	check((struct sim){.step=2000}, -ETIMEDOUT, 0);
	check((struct sim){.dropped=1}, -EIO, 0);
	check((struct sim){.absent=1}, -EINVAL, -EOPNOTSUPP);
	check((struct sim){.late=1}, -ETIMEDOUT, -ETIMEDOUT);
	check((struct sim){.bad_clear=1,.unsafe=1}, -EPERM, -EIO);
	check((struct sim){.rewind=1}, 0, -ETIMEDOUT);
	check((struct sim){.no_drain=1}, 0, -ETIMEDOUT);
	puts("PASS I2S64 byte cursor, wrap, rate, safety, deadline, stop and quarantine");
}