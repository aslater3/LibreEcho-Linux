// SPDX-License-Identifier: GPL-2.0-only
/* Post-start observer only. No start operation or hardware provider. */
#include "shutdown.c"
#include "wide-layout.h"

struct oct_watch {
	unsigned int base, samples, last, bytes, wraps;
	unsigned long long start_us, last_us;
	enum oct_stop_state stop;
	int progress_rc, stop_rc;
};

/* Observation policy, not an assertion about the physical burst size.
 * At 1152000 B/s a 2 ms gap cannot conceal a wrap at nominal rate.
 * Compare total progress against the first sample with a bounded allowance
 * for prefetch and sampling jitter, not a whole-frame alignment constraint.
 */
#define OCT_GAP_US 2000U
#define OCT_ALLOW_BYTES 256U
#define OCT_WATCH_US 16000U
#define OCT_STOP_US 20000U

static int oct_watch_progress(struct oct_watch *w, const struct oct_stop_ops *ops,
			      int (*safe)(void *), void *ctx)
{
	unsigned long long first = 0, prev = w->start_us, now, before;
	unsigned int i, cur, delta, expected, control;

	if (!ops->read || !ops->now_us || !ops->drained || !safe ||
	    !w->base || (w->base & 15) || w->base > ~0U - (OCT_WIDE_BYTES - 1))
		return -EINVAL;
	for (i = 0; i < OCT_MAX_POLLS; i++) {
		before = ops->now_us(ctx);
		if (before < prev || before - prev >= OCT_GAP_US ||
		    before - w->start_us >= OCT_WATCH_US)
			return -ETIMEDOUT;
		if (safe(ctx) != 1)
			return -EPERM;
		control = cur = 0;
		if (ops->read(ctx, OCT_HDMI_CON0, &control) || !(control & 1) ||
		    ops->read(ctx, OCT_HDMI_CUR, &cur))
			return -EIO;
		now = ops->now_us(ctx);
		if (now < before || now - prev >= OCT_GAP_US ||
		    now - w->start_us >= OCT_WATCH_US)
			return -ETIMEDOUT;
		if (cur < w->base || cur - w->base >= OCT_WIDE_BYTES)
			return -ERANGE;
		if (!i) {
			first = now;
		} else {
			delta = cur >= w->last ? cur - w->last : OCT_WIDE_BYTES - (w->last - cur);
			expected = (now - prev) * OCT_WIDE_BPS / 1000000U;
			if (delta > expected + OCT_ALLOW_BYTES)
				return -ERANGE;
			w->wraps += cur < w->last;
			w->bytes += delta;
		}
		w->last = cur;
		w->samples++;
		w->last_us = now;
		prev = now;
		expected = (now - first) * OCT_WIDE_BPS / 1000000U;
		if (w->bytes > expected + OCT_ALLOW_BYTES ||
		    expected > w->bytes + OCT_ALLOW_BYTES)
			return -ERANGE;
		if (w->wraps && w->bytes >= OCT_WIDE_BYTES && now - first >= 8000)
			return 0;
	}
	return -ETIMEDOUT;
}

/* Caller owns a fresh zeroed record with base and start_us set, a pinned
 * ring, clocks and an independent cutoff. Never release on observation alone.
 * The stop deadline is absolute, not restarted after a failed observation.
 */
int oct_watch_stop(struct oct_watch *w, const struct oct_stop_ops *ops,
		   int (*safe)(void *), void *ctx);
int oct_watch_stop(struct oct_watch *w, const struct oct_stop_ops *ops,
		   int (*safe)(void *), void *ctx)
{
	if (!w || w->stop != OCT_RETAIN)
		return -ESHUTDOWN;
	w->progress_rc = -EINVAL;
	if (ops && ops->clear_bits && !w->samples && !w->wraps && !w->bytes &&
	    w->start_us <= ~0ULL - OCT_STOP_US)
		w->progress_rc = oct_watch_progress(w, ops, safe, ctx);
	w->stop_rc = oct_stop(&w->stop, ops, ctx, w->start_us + OCT_STOP_US);
	if (!w->stop_rc) {
		unsigned long long end = ops->now_us(ctx);

		if (end < w->start_us || end < w->last_us ||
		    end - w->start_us >= OCT_STOP_US) {
			w->stop = OCT_QUARANTINE;
			w->stop_rc = -ETIMEDOUT;
		}
	}
	return w->stop_rc ? w->stop_rc : w->progress_rc;
}