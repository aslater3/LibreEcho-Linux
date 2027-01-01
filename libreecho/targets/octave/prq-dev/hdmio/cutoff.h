/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_CUTOFF_H
#define OCT_CUTOFF_H
#include <linux/hrtimer.h>
#include <linux/spinlock.h>
#include <linux/ktime.h>

/* One caller, zero-initialized permanent storage, all resources already
 * pinned. Both callbacks must be bounded, non-sleeping and IRQ safe.
 * A clear acknowledgement is NOT a drain indication. No release here.
 */
struct oct_cutoff {
	struct hrtimer timer;
	raw_spinlock_t lock;
	ktime_t deadline;
	int (*disable_verify)(void *);
	void *ctx;
	bool used, pending, expired, failed;
};

static inline void oct_try_disable(struct oct_cutoff *c)
{
	if (!c->pending)
		return;
	if (c->disable_verify(c->ctx))
		c->failed = true;
	else
		c->pending = false;
}

static enum hrtimer_restart oct_cutoff_irq(struct hrtimer *t)
{
	struct oct_cutoff *c = container_of(t, struct oct_cutoff, timer);
	unsigned long flags;

	raw_spin_lock_irqsave(&c->lock, flags);
	if (c->pending) {
		c->expired = true;
		oct_try_disable(c);
	}
	raw_spin_unlock_irqrestore(&c->lock, flags);
	return HRTIMER_NORESTART;
}

/* Caller serializes entry. Arm first, serialize the final start edge with
 * expiry. A failed start may already have reached the device. Always call
 * oct_cutoff_finish after an admitted attempt, including start failure.
 */
static inline int oct_cutoff_begin(struct oct_cutoff *c, void *ctx,
				   int (*edge)(void *), int (*off)(void *))
{
	unsigned long flags;
	int ret;

	if (!c || !edge || !off || !IS_ENABLED(CONFIG_HIGH_RES_TIMERS))
		return -EINVAL;
	if (c->used)
		return -ESHUTDOWN;
	c->used = true;
	c->disable_verify = off;
	c->ctx = ctx;
	raw_spin_lock_init(&c->lock);
	hrtimer_setup(&c->timer, oct_cutoff_irq, CLOCK_MONOTONIC, HRTIMER_MODE_ABS_HARD);
	raw_spin_lock_irqsave(&c->lock, flags);
	c->deadline = ktime_add_ms(ktime_get(), 20);
	c->pending = true;
	hrtimer_start(&c->timer, c->deadline, HRTIMER_MODE_ABS_HARD);
	ret = ktime_before(ktime_get(), c->deadline) ? edge(ctx) : -ETIMEDOUT;
	if (!ktime_before(ktime_get(), c->deadline)) {
		c->expired = true;
		ret = -ETIMEDOUT;
	}
	if (ret) {
		c->failed = true;
		oct_try_disable(c);
	}
	raw_spin_unlock_irqrestore(&c->lock, flags);
	return ret;
}

static inline int oct_cutoff_finish(struct oct_cutoff *c)
{
	unsigned long flags;
	bool pending;

	if (!c || !c->used)
		return -EINVAL;
	raw_spin_lock_irqsave(&c->lock, flags);
	if (c->pending) {
		oct_try_disable(c);
		if (!ktime_before(ktime_get(), c->deadline))
			c->expired = true;
	}
	pending = c->pending;
	raw_spin_unlock_irqrestore(&c->lock, flags);
	/* A failed foreground clear must not cancel the fallback. Storage
	 * and all callback resources stay pinned even after this returns. */
	if (pending)
		return -EUCLEAN;
	hrtimer_cancel(&c->timer);
	return c->failed ? -EUCLEAN : c->expired ? -ETIMEDOUT : 0;
}
#endif
