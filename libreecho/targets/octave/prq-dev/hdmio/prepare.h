/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_PREPARE_H
#define OCT_PREPARE_H
#include "contract.h"
/* The caller holds exclusive AFE ownership, codec mutex, bus clock and a
 * boot-lifetime pin on the silent coherent ring. No enable or IRQ writes. */
struct oct_mmio {
	void *ctx;
	unsigned int (*read)(void *, unsigned int);
	void (*write)(void *, unsigned int, unsigned int);
};
static inline int oct_idle(const struct oct_mmio *io)
{
	return !(io->read(io->ctx, 0x10) & 1) &&
	       !(io->read(io->ctx, OCT_HDMI_CON0) & 1) &&
	       !(io->read(io->ctx, OCT_TDM_CON1) & 1) &&
	       !(io->read(io->ctx, 0x1f8) & (1U << 28)) &&
	       !(io->read(io->ctx, 0x3a4) & (1U << 4));
}
static inline int oct_prepare_cycle(const struct oct_mmio *io,
				    const struct oct_layout *l)
{
	const unsigned int reg[] = { OCT_HDMI_BASE, OCT_HDMI_END, OCT_PBUF };
	unsigned int old[3], next[3], i, done = 0;
	int rc = 0;

	if (!l || !l->base || (l->base & 15) || l->end < l->base ||
	    l->end - l->base != OCT_BYTES - 1 || l->frame_bytes != 12 ||
	    l->frames_per_period != 128)
		return -EINVAL;
	if (!oct_idle(io))
		return -EBUSY;
	for (i = 0; i < 3; i++) {
		old[i] = io->read(io->ctx, reg[i]);
		if (old[i] == ~0U || old[i] != io->read(io->ctx, reg[i]))
			return -EIO;
	}
	next[0] = l->base;
	next[1] = l->end;
	next[2] = old[2] & ~(3U << 28);
	for (i = 0; i < 3; i++) {
		if (!oct_idle(io) || io->read(io->ctx, reg[i]) != old[i])
			return -EUCLEAN;
		done++;
		io->write(io->ctx, reg[i], next[i]);
		if (io->read(io->ctx, reg[i]) != next[i]) {
			rc = -EIO;
			break;
		}
	}
	while (done) {
		i = --done;
		if (!oct_idle(io))
			return -EUCLEAN;
		io->write(io->ctx, reg[i], old[i]);
		if (io->read(io->ctx, reg[i]) != old[i])
			rc = -EUCLEAN;
	}
	return oct_idle(io) ? rc : -EUCLEAN;
}
#endif
