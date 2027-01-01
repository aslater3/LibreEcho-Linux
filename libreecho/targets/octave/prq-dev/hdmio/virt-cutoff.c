// SPDX-License-Identifier: GPL-2.0-only
/* QEMU only: simulated register, real kernel timer. */
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/completion.h>
#include "cutoff.h"

struct sim {
	struct oct_cutoff cut;
	struct completion fired;
	bool enabled, reject, irq;
	ktime_t irq_at;
	int failures, clears;
};
static struct sim cases[5];
static int edge(void *ctx)
{
	struct sim *s = ctx;
	s->enabled = true;
	return s->reject ? -EIO : 0;
}
static int off(void *ctx)
{
	struct sim *s = ctx;
	s->clears++;
	if (s->clears > s->failures)
		s->enabled = false;
	if (in_hardirq()) {
		s->irq_at = ktime_get();
		s->irq = true;
		complete(&s->fired);
	}
	return s->enabled ? -EIO : 0;
}
#define CHECK(x) do { if (!(x)) { pr_err("cutoff FAIL line %d\n", __LINE__); return -EINVAL; } } while (0)
static int __init test_cutoff(void)
{
	int i;

	if (!of_machine_is_compatible("linux,dummy-virt"))
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(cases); i++) {
		struct sim *s = &cases[i];
		struct oct_cutoff *c = &s->cut;

		init_completion(&s->fired);
		s->reject = i == 2;
		s->failures = i == 3 ? 1 : i == 4 ? 3 : 0;
		CHECK(oct_cutoff_begin(c, s, edge, off) == (s->reject ? -EIO : 0));
		if (i == 1 || i >= 3) {
			if (i >= 3)
				CHECK(oct_cutoff_finish(c) == -EUCLEAN);
			CHECK(wait_for_completion_timeout(&s->fired, msecs_to_jiffies(500)));
			hrtimer_cancel(&c->timer);
			CHECK(!ktime_before(s->irq_at, c->deadline));
			pr_info("OCTAVE cutoff case=%d late_us=%lld\n", i,
				ktime_us_delta(s->irq_at, c->deadline));
			CHECK(s->irq && c->expired && s->clears == (i == 1 ? 1 : 2));
		}
		CHECK(oct_cutoff_finish(c) == (i == 0 ? 0 : i == 1 ? -ETIMEDOUT : -EUCLEAN));
		CHECK(s->enabled == (i == 4) && c->pending == (i == 4));
		CHECK(oct_cutoff_begin(c, s, edge, off) == -ESHUTDOWN);
	}
	pr_info("OCTAVE cutoff PASS: normal, worker stall, partial start, lost clear, stuck enable\n");
	return 0;
}
late_initcall(test_cutoff);
