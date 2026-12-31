// SPDX-License-Identifier: GPL-2.0-only
/* Offline transaction. No hardware provider or activation path. */
#ifdef __KERNEL__
#include <linux/errno.h>
#else
#include <errno.h>
#endif
#include "contract.h"

struct oct_stop_ops {
	int (*clear_bits)(void *ctx, unsigned int reg, unsigned int mask);
	int (*read)(void *ctx, unsigned int reg, unsigned int *value);
	/* Independent, fresh outstanding-transfer fence, NOT cursor stability. */
	int (*drained)(void *ctx);
	unsigned long long (*now_us)(void *ctx);
};

static int oct_expired(const struct oct_stop_ops *ops, void *ctx,
		       unsigned long long *last, unsigned long long deadline)
{
	unsigned long long now = ops->now_us(ctx);

	if (now < *last || now >= deadline)
		return 1;
	*last = now;
	return 0;
}

/* Zero initializes to retain. Caller serializes and pins the ring and clocks
 * before any possible activation. A failed stop cannot be retried into success.
 */
enum oct_stop_state { OCT_RETAIN, OCT_QUARANTINE, OCT_DRAINED };
int oct_stop(enum oct_stop_state *state, const struct oct_stop_ops *ops,
	     void *ctx, unsigned long long deadline_us);

int oct_stop(enum oct_stop_state *state, const struct oct_stop_ops *ops,
	     void *ctx, unsigned long long deadline_us)
{
	unsigned long long last;
	unsigned int i, value;
	int idle, rc;

	if (!state || *state != OCT_RETAIN)
		return -ESHUTDOWN;
	*state = OCT_QUARANTINE;
	if (!ops || !ops->clear_bits)
		return -EINVAL;
	/* Attempt disable even on deadline expiry or missing drain support. */
	rc = ops->clear_bits(ctx, OCT_HDMI_CON0, 1U);
	if (rc)
		return -EIO;
	if (!ops->read || !ops->now_us || !ops->drained)
		return -EOPNOTSUPP;
	last = ops->now_us(ctx);
	for (i = 0; i < OCT_MAX_POLLS && last < deadline_us; ++i) {
		value = ~0U;
		if (ops->read(ctx, OCT_HDMI_CON0, &value))
			return -EIO;
		if (oct_expired(ops, ctx, &last, deadline_us))
			return -ETIMEDOUT;
		if (value & 1U)
			continue;
		idle = ops->drained(ctx);
		if (idle != 0 && idle != 1)
			return -EIO;
		if (oct_expired(ops, ctx, &last, deadline_us))
			return -ETIMEDOUT;
		if (!idle)
			continue;
		value = ~0U;
		if (ops->read(ctx, OCT_HDMI_CON0, &value) || (value & 1U))
			return -EIO;
		if (oct_expired(ops, ctx, &last, deadline_us))
			return -ETIMEDOUT;
		*state = OCT_DRAINED;
		return 0;
	}
	return -ETIMEDOUT;
}
