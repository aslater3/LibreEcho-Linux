// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "shutdown.c"
#ifdef NDEBUG
#error Assertions required
#endif
struct fake {
	unsigned int clears, reads, fences, clocks, delay, fail_read, rearm;
	int stuck, idle, clear_error;
	unsigned long long first, next;
	unsigned int change_at;
};
static int disable(void *ctx, unsigned int reg, unsigned int mask)
{
	struct fake *f = ctx;
	assert(reg == 0x370 && mask == 1 && !f->clears && !f->reads);
	f->clears++;
	return f->clear_error;
}
static int status(void *ctx, unsigned int reg, unsigned int *v)
{
	struct fake *f = ctx;
	assert(reg == 0x370 && f->clears == 1);
	f->reads++;
	*v = 0x60U | (f->stuck || f->reads <= f->delay || f->reads == f->rearm);
	return f->reads == f->fail_read ? -EIO : 0;
}
static int fence(void *ctx)
{
	struct fake *f = ctx;
	assert(!f->stuck && f->reads > f->delay);
	f->fences++;
	return f->idle;
}
static unsigned long long stamp(void *ctx)
{
	struct fake *f = ctx;
	return ++f->clocks > (f->change_at ? f->change_at : 1) ? f->next : f->first;
}
static void check(struct fake f, int expected, unsigned int reads, unsigned int fences)
{
	enum oct_stop_state state = OCT_RETAIN;
	struct oct_stop_ops ops = {disable, status, fence, stamp};
	if (expected == -EOPNOTSUPP)
		ops.drained = NULL;
	assert(oct_stop(&state, &ops, &f, 100) == expected);
	assert(state == (expected ? OCT_QUARANTINE : OCT_DRAINED));
	assert(oct_stop(&state, &ops, &f, 100) == -ESHUTDOWN);
	assert(f.clears == 1 && f.reads == reads && f.fences == fences);
}
int main(void)
{
	check((struct fake){.idle=1,.delay=2}, 0, 4, 1);
	check((struct fake){.clear_error=-EIO}, -EIO, 0, 0);
	check((struct fake){.idle=1}, -EOPNOTSUPP, 0, 0);
	check((struct fake){.first=100}, -ETIMEDOUT, 0, 0);
	check((struct fake){.stuck=1}, -ETIMEDOUT, OCT_MAX_POLLS, 0);
	check((struct fake){0}, -ETIMEDOUT, OCT_MAX_POLLS, OCT_MAX_POLLS);
	check((struct fake){.fail_read=1}, -EIO, 1, 0);
	check((struct fake){.idle=-EIO}, -EIO, 1, 1);
	check((struct fake){.idle=2}, -EIO, 1, 1);
	check((struct fake){.idle=1,.fail_read=2}, -EIO, 2, 1);
	check((struct fake){.idle=1,.rearm=2}, -EIO, 2, 1);
	/* No further register or fence callback after observing expiry/rollback. */
	for (unsigned int i = 1; i <= 3; ++i) {
		check((struct fake){.idle=1,.first=5,.next=4,.change_at=i},
		      -ETIMEDOUT, 1 + (i == 3), i > 1);
		check((struct fake){.idle=1,.next=100,.change_at=i},
		      -ETIMEDOUT, 1 + (i == 3), i > 1);
	}
	check((struct fake){.idle=1,.next=99}, 0, 2, 1);
	check((struct fake){.next=100,.change_at=2}, -ETIMEDOUT, 1, 1);
	assert(oct_activation_gate() == -EPERM);
	puts("PASS stop: disable/readback, independent drain, rearm, deadlines, quarantine");
}
