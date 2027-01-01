/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/delay.h>
#include "serial-only.h"
#include "cutoff.h"
#include "padclock.h"

static struct oct_cutoff serial_timer;
static struct oct_mmio serial_io = { NULL, oct_read, oct_write };
static struct device *serial_pins;
static struct oct_pad_stats serial_stats;
static int serial_pulse(struct oct_mmio *io)
{
	int rc, stop;

	rc = oct_cutoff_begin(&serial_timer, io, serial_edge, serial_off);
	if (!rc)
		rc = octave_sample_pads(serial_pins, &serial_stats, false);
	stop = oct_cutoff_finish(&serial_timer);
	/* No pending timer may outlive the MMIO mapping. Join the hard
	 * fallback before releasing ownership even if foreground clear failed. */
	if (stop == -EUCLEAN && serial_timer.used) {
		while (ktime_before(ktime_get(), serial_timer.deadline) &&
		       READ_ONCE(serial_timer.pending))
			usleep_range(200, 400);
		hrtimer_cancel(&serial_timer.timer);
		if (serial_timer.pending)
			serial_off(io);
	}
	return stop ? stop : rc;
}

static int wide_visit(struct oct_trial *t, void *ctx)
{
	struct i2c_client *c = ctx;
	struct clk *eng;
	struct device *pins;
	unsigned int mux, div;
	int rc = -EBUSY;

	if (wide_match(t) || !oct_idle(&serial_io) ||
	    i2c_smbus_read_byte_data(c, 2) != 0x81 ||
	    i2c_smbus_read_byte_data(c, 14) != 63)
		return -EIO;
	eng = devm_clk_get(&owner->dev, "engen2");
	if (IS_ERR_OR_NULL(eng) || strcmp(__clk_get_name(eng), "rg_aud_engen2") ||
	    __clk_is_enabled(eng) || clk_hw_is_prepared(__clk_get_hw(eng)))
		return -EBUSY;
	pins = bus_find_device_by_name(&platform_bus_type, NULL, "1000b000.pinctrl");
	if (!pins)
		return -ENODEV;
	if (!device_trylock(pins))
		goto put;
	if (!pins->driver || strcmp(pins->driver->name, "mediatek-mt8167-pinctrl"))
		goto unlock;
	serial_pins = pins;
	/* A quiet preflight checks IES and mux without driving anything. */
	rc = octave_sample_pads(pins, &serial_stats, true);
	dev_info(&owner->dev, "quiet rc=%d reads=%u gaps=%u rejected_ns=%llu longest_ns=%u\n",
		 rc, serial_stats.reads, serial_stats.gaps, serial_stats.rejected_ns,
		 serial_stats.longest_ns);
	if (rc)
		goto unlock;
	rc = clk_prepare_enable(t->b);
	if (rc)
		goto unlock;
	rc = clk_prepare_enable(eng);
	if (rc)
		goto gate;
	if (regmap_read(t->top, 0x44, &mux) || regmap_read(t->top, 0x4c, &div) ||
	    (mux & 0x10030) != 0x10000 || (div & 0xffff) != 0x030f ||
	    !__clk_is_enabled(eng) || !__clk_is_enabled(t->b) || !__clk_is_enabled(t->m) ||
	    clk_get_rate(t->b) != 3072000 || clk_get_rate(t->m) != 12288000)
		rc = -ERANGE;
	else
		rc = serial_cycle(&serial_io, serial_pulse);
	if (rc == -EUCLEAN)
		goto unlock;
	clk_disable_unprepare(eng);
gate:
	clk_disable_unprepare(t->b);
	if (__clk_is_enabled(eng) || clk_hw_is_prepared(__clk_get_hw(eng)) || wide_match(t))
		rc = -EUCLEAN;
unlock:
	serial_pins = NULL;
	device_unlock(pins);
put:
	put_device(pins);
	dev_info(&owner->dev, "serial-only rc=%d armed=%u ies=%03x reads=%u changes=%03x edges=%u span_ns=%llu max_gap_ns=%u gaps=%u rejected_ns=%llu longest_ns=%u expired=%u\n",
		 rc, serial_timer.used, serial_stats.ies, serial_stats.reads,
		 serial_stats.changes, serial_stats.edges, serial_stats.last_edge - serial_stats.first_edge,
		 serial_stats.max_gap_ns, serial_stats.gaps, serial_stats.rejected_ns,
		 serial_stats.longest_ns, serial_timer.expired);
	return rc;
}