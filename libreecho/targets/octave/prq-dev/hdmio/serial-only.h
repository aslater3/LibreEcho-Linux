/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_SERIAL_ONLY_H
#define OCT_SERIAL_ONLY_H
#include "prepare.h"
/* AFE bus and source clocks held. Never touch DMA, IRQ, generator or AFE_ON.
 * Top gates active low: HDMI, 24M, AFE. Only the serializer is started. */
#define OCT_SERIAL_FMT 0x1f00221cU
#define OCT_SERIAL_GATES 0x100204U
static inline int serial_off(void *ctx)
{
	const struct oct_mmio *io = ctx;

	io->write(io->ctx, OCT_TDM_CON1, OCT_SERIAL_FMT);
	return io->read(io->ctx, OCT_TDM_CON1) == OCT_SERIAL_FMT ? 0 : -EIO;
}
static inline int serial_edge(void *ctx)
{
	const struct oct_mmio *io = ctx;

	if (!oct_idle(io) || io->read(io->ctx, OCT_TDM_CON1) != OCT_SERIAL_FMT ||
	    io->read(io->ctx, OCT_TDM_CON2) != 0x4210 ||
	    (io->read(io->ctx, 0) & OCT_SERIAL_GATES))
		return -EBUSY;
	io->write(io->ctx, OCT_TDM_CON1, OCT_SERIAL_FMT | 1);
	return io->read(io->ctx, OCT_TDM_CON1) == (OCT_SERIAL_FMT | 1) ? 0 : -EIO;
}
static inline int serial_cycle(struct oct_mmio *io, int (*pulse)(struct oct_mmio *))
{
	static const unsigned int regs[] = {0, 0xc, 0x34, OCT_TDM_CON2, OCT_TDM_CON1};
	unsigned int old[5], set[5], i, n = 0, v;
	int rc = 0;

	if (!pulse || !oct_idle(io))
		return -EBUSY;
	for (i = 0; i < 5; i++) {
		old[i] = io->read(io->ctx, regs[i]);
		if (old[i] == ~0U || old[i] != io->read(io->ctx, regs[i]))
			return -EIO;
	}
	if (old[1] != 0x60000004 || old[2] || old[3] || old[4])
		return -EBUSY;
	set[0] = old[0] & ~OCT_SERIAL_GATES;
	set[1] = old[1] | 8;
	set[2] = old[2];
	set[3] = 0x4210;
	set[4] = OCT_SERIAL_FMT;
	for (i = 0; i < 5; i++) {
		if (!oct_idle(io) || io->read(io->ctx, regs[i]) != old[i])
			return -EUCLEAN;
		n++;
		if (old[i] != set[i])
			io->write(io->ctx, regs[i], set[i]);
		if (io->read(io->ctx, regs[i]) != set[i]) {
			rc = -EIO;
			break;
		}
	}
	if (!rc) {
		if (!oct_idle(io))
			return -EUCLEAN;
		for (i = 0; i < 5; i++)
			if (io->read(io->ctx, regs[i]) != set[i])
				return -EUCLEAN;
		rc = pulse(io);
	}
	if (rc == -EUCLEAN || !oct_idle(io))
		return -EUCLEAN;
	while (n) {
		i = --n;
		v = io->read(io->ctx, regs[i]);
		if (!oct_idle(io) || (v != old[i] && v != set[i]))
			return -EUCLEAN;
		if (v != old[i])
			io->write(io->ctx, regs[i], old[i]);
		if (io->read(io->ctx, regs[i]) != old[i])
			return -EUCLEAN;
	}
	for (i = 0; i < 5; i++)
		if (io->read(io->ctx, regs[i]) != old[i])
			return -EUCLEAN;
	return oct_idle(io) ? rc : -EUCLEAN;
}
#endif
