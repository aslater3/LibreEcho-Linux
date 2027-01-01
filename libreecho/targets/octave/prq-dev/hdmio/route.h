/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCT_ROUTE_H
#define OCT_ROUTE_H
#include "prepare.h"

/* PRQ mode 1, candidate S16 I2S. Exercise only format and lane mapping.
 * No serializer, clock polarity, global enable, memory or IRQ changes.
 * Caller holds the AFE and codec locks, with the amplifier off.
 */
#ifdef OCT_WIDE_TEST
#include "i2s64.c"
#define OCT_ROUTE_N 9
#else
#define OCT_ROUTE_N 4
#endif
struct oct_route_log {
	unsigned int old[OCT_ROUTE_N], set[OCT_ROUTE_N];
	unsigned int seen[OCT_ROUTE_N], restored[OCT_ROUTE_N];
	unsigned int attempted, undone;
};
static const unsigned int oct_route_reg[] = {
	OCT_TDM_CON1, OCT_TDM_CON2, OCT_HDMI_CON0, OCT_HDMI_CONN,
#ifdef OCT_WIDE_TEST
	OCT_PBUF, OCT_HDMI_BASE, OCT_HDMI_END, 0x0c, 0x34,
#endif
};
#ifdef OCT_WIDE_TEST
static inline int oct_wide_cycle(const struct oct_mmio *io, struct oct_route_log *log,
				 struct oct_wire *w, const unsigned char *ring,
				 unsigned long long dma)
{
	const unsigned int masks[] = { 0x1f003f1c, 0x7fff, 0xf0, 0xffffff,
		0x30000000, ~0U, ~0U, 8, 0x40000 };
	const unsigned int vals[] = { 0x1f00221c, 0x4210, 0x60, 0xfac688,
		0x30000000, (unsigned int)dma, (unsigned int)(dma + OCT_WIDE_BYTES - 1), 8, 0 };
#else
static inline int oct_route_cycle(const struct oct_mmio *io, struct oct_route_log *log)
{
	const unsigned int masks[] = { 0x1f003f1c, 0x7fff, 0xf0, 0xffffff };
	const unsigned int vals[] = { 0x0f00011c, 0x4210, 0x60, 0xfac688 };
#endif
	unsigned int i, j, r, v;
	int rc = 0;

	*log = (struct oct_route_log){0};
	#ifdef OCT_WIDE_TEST
	if (!w || !ring || !dma || (dma & 15) || dma > 0xffffffffULL - (OCT_WIDE_BYTES - 1))
		return -EINVAL;
	for (i = 0; i < OCT_WIDE_BYTES; i++)
		if (ring[i])
			return -EILSEQ;
#endif
	if (!oct_idle(io))
		return -EBUSY;
	for (i = 0; i < OCT_ROUTE_N; i++) {
		r = oct_route_reg[i];
		v = io->read(io->ctx, r);
		if (v == ~0U || v != io->read(io->ctx, r))
			return -EIO;
		if ((r == OCT_TDM_CON1 || r == OCT_HDMI_CON0) && (v & 1))
			return -EBUSY;
		log->old[i] = v;
		log->set[i] = (v & ~masks[i]) | vals[i];
	}
	for (i = 0; i < OCT_ROUTE_N; i++) {
		r = oct_route_reg[i];
		if (!oct_idle(io) || io->read(io->ctx, r) != log->old[i]) {
			rc = -EUCLEAN;
			break;
		}
		log->attempted++;
		io->write(io->ctx, r, log->set[i]);
		log->seen[i] = io->read(io->ctx, r);
		if (log->seen[i] != log->set[i]) {
			rc = -EIO;
			break;
		}
	}
	/* Check the complete tuple while all fields coexist. */
	if (!rc)
		for (j = 0; j < OCT_ROUTE_N; j++)
			if (io->read(io->ctx, oct_route_reg[j]) != log->set[j])
				rc = -EIO;
	#ifdef OCT_WIDE_TEST
	if (!rc) {
		w->tdm1 = log->seen[0]; w->tdm2 = log->seen[1];
		w->hdmi = log->seen[2]; w->conn = log->seen[3];
		w->pbuf = log->seen[4]; w->top3 = log->seen[7]; w->pad = log->seen[8];
		rc = oct_i2s64_validate(w, ring, OCT_WIDE_BYTES, dma);
	}
#endif
	for (j = log->attempted; j; j--) {
		i = j - 1;
		r = oct_route_reg[i];
		if (!oct_idle(io))
			return -EUCLEAN;
		v = io->read(io->ctx, r);
		if (v != log->set[i] && v != log->old[i])
			return -EUCLEAN;
		io->write(io->ctx, r, log->old[i]);
		log->restored[i] = io->read(io->ctx, r);
		if (log->restored[i] != log->old[i])
			rc = -EUCLEAN;
		else
			log->undone++;
	}
	for (i = 0; i < OCT_ROUTE_N; i++)
		if (io->read(io->ctx, oct_route_reg[i]) != log->old[i])
			return -EUCLEAN;
	return oct_idle(io) ? rc : -EUCLEAN;
}
#endif
