/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_SGEN_H
#define OCT_SGEN_H
#include "serial-only.h"
#include "padclock.h"
/* MT8167 mt8167_afe_tdm_out_sgen_put. Diagnostic digital source only.
 * No assumptions about level, pitch or DAC routing. Caller keeps PDN. */
#define OCT_SGEN 0x1f8U
#define OCT_SGEN_ON 0x11071071U
struct oct_generator {
	struct oct_mmio *io;
	unsigned int saved;
};
static inline int generator_init(struct oct_generator *g, struct oct_mmio *io)
{
	g->io = io;
	g->saved = io->read(io->ctx, OCT_SGEN);
	if ((g->saved & (1U << 28)) || g->saved != io->read(io->ctx, OCT_SGEN))
		return -EBUSY;
	return 0;
}
static inline int generator_start(void *ctx)
{
	struct oct_generator *g = ctx;

	return serial_edge(g->io);
}
/* Only under cutoff lock. The generator must not be re-enabled after expiry. */
static inline int generator_change(struct oct_generator *g, int on)
{
	struct oct_mmio *io = g->io;
	unsigned int target = on ? OCT_SGEN_ON : g->saved;

	if (io->read(io->ctx, OCT_TDM_CON1) != (OCT_SERIAL_FMT | 1) ||
	    (io->read(io->ctx, OCT_HDMI_CON0) & 1) || (io->read(io->ctx, 0x10) & 1) ||
	    (io->read(io->ctx, 0x3a4) & 16) ||
	    io->read(io->ctx, OCT_SGEN) != (on ? g->saved : OCT_SGEN_ON))
		return -EUCLEAN;
	io->write(io->ctx, OCT_SGEN, target);
	return io->read(io->ctx, OCT_SGEN) == target ? 0 : -EUCLEAN;
}
static inline int generator_stop(void *ctx)
{
	struct oct_generator *g = ctx;
	struct oct_mmio *io = g->io;
	int failed;

	/* Never skip the TDM stop, even if source restore fails. */
	io->write(io->ctx, OCT_SGEN, g->saved);
	failed = io->read(io->ctx, OCT_SGEN) != g->saved;
	if (serial_off(io) || failed)
		return -EUCLEAN;
	return 0;
}
static inline int generator_window(const struct oct_pad_stats *s, int active)
{
	if ((s->ies & OCT_DIN_MASK) != OCT_DIN_MASK || s->edges != 97 ||
	    (s->changes & 0x308) != 0x308)
		return -ENODATA;
	if (!active && (s->changes & 0xe0))
		return -EBUSY;
	if (active && (s->transitions[0] < 8 || s->transitions[1] < 8 ||
		       s->transitions[2] < 8))
		return -ENODATA;
	return 0;
}
#endif
