/* SPDX-License-Identifier: GPL-2.0-only */
#include "sgen.h"
static struct oct_generator generator;
static struct oct_pad_stats phases[3];

static int change_source(int on)
{
	struct oct_cutoff *c = &serial_timer;
	unsigned long flags;
	int rc = -ETIMEDOUT;

	raw_spin_lock_irqsave(&c->lock, flags);
	if (c->pending && !c->expired && !c->failed &&
	    ktime_before(ktime_get(), c->deadline))
		rc = generator_change(&generator, on);
	raw_spin_unlock_irqrestore(&c->lock, flags);
	return rc;
}

static int serial_pulse(struct oct_mmio *io)
{
	int rc, stop, active_rc = 0, count = 0;

	if ((serial_stats.ies & OCT_DIN_MASK) != OCT_DIN_MASK)
		return -ENODATA;
	rc = generator_init(&generator, io);
	if (rc)
		return rc;
	rc = oct_cutoff_begin(&serial_timer, &generator, generator_start, generator_stop);
	for (int phase = 0; !rc && phase < 3; phase++) {
		if (phase) {
			rc = change_source(phase == 1);
			if (rc)
				break;
			usleep_range(100, 150);
		}
		rc = octave_sample_pads(serial_pins, &serial_stats, false);
		phases[count++] = serial_stats;
		if (!rc) {
			if (phase == 1)
				active_rc = generator_window(&serial_stats, 1);
			else
				rc = generator_window(&serial_stats, 0);
		}
	}
	stop = oct_cutoff_finish(&serial_timer);
	if (stop == -EUCLEAN && serial_timer.used) {
		while (ktime_before(ktime_get(), serial_timer.deadline) &&
		       READ_ONCE(serial_timer.pending))
			usleep_range(200, 400);
		hrtimer_cancel(&serial_timer.timer);
		if (serial_timer.pending)
			generator_stop(&generator);
	}
	for (int i = 0; i < count; i++) {
		const struct oct_pad_stats *s = &phases[i];

		dev_info(&owner->dev, "muted-sgen phase=%d edges=%u span_ns=%llu changes=%03x do1=%u do2=%u do3=%u gaps=%u\n",
			 i, s->edges, s->last_edge - s->first_edge, s->changes,
			 s->transitions[0], s->transitions[1], s->transitions[2], s->gaps);
	}
	if (stop == -EUCLEAN || rc == -EUCLEAN || io->read(io->ctx, OCT_SGEN) != generator.saved)
		return -EUCLEAN;
	return stop ? stop : rc ? rc : active_rc;
}
