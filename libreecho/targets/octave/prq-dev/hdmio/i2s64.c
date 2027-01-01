// SPDX-License-Identifier: GPL-2.0-only
/* Passive compatibility check, NOT permission to start the engine. */
#ifdef __KERNEL__
#include <linux/errno.h>
#else
#include <errno.h>
#endif
#include "contract.h"

struct oct_wire {
	unsigned int rate, mclk, bclk, div, tdm1, tdm2, hdmi, conn, pbuf;
	unsigned int top3, pad, mode, fmt, misc, clock;
};
#define OCT_WIDE_FRAME (OCT_CHANNELS * 4U)
#define OCT_WIDE_BYTES (OCT_FRAMES * OCT_WIDE_FRAME)

int oct_i2s64_validate(const struct oct_wire *w, const unsigned char *ring,
		       unsigned int bytes, unsigned long long dma);
int oct_i2s64_validate(const struct oct_wire *w, const unsigned char *ring,
		       unsigned int bytes, unsigned long long dma)
{
	unsigned int i;

	if (!w || !ring || bytes != OCT_WIDE_BYTES || !dma || (dma & 15) ||
	    dma > 0xffffffffULL - (OCT_WIDE_BYTES - 1))
		return -EINVAL;
	/* DS585F3 fig. 10, tables 11/12. Single speed, standard I2S,
	 * no DAC one-line, slave, not frozen, manual OMCK at 12.288 MHz.
	 * Reject failed SMBus reads cast to unsigned, never mask them away. */
	if ((w->mode | w->fmt | w->misc | w->clock) > 255 ||
	    (w->mode & 0xc0) || (w->fmt & 0xcc) != 0x40 ||
	    (w->misc & 0x12) || (w->clock & 0x3f) != 2)
		return -EPROTO;
	if (w->rate != OCT_RATE || w->mclk != OCT_RATE * 256U ||
	    w->bclk != OCT_RATE * 64U || (w->div & 0xffff) != 0x030f)
		return -ERANGE;
	/* Inactive mode-1 format. S32_LE container, not packed S24_3LE.
	 * Check the pad mux and BCK polarity separately from lane order. */
	if (w->tdm1 != 0x1f00221c || (w->tdm2 & 0x7fff) != 0x4210 ||
	    (w->hdmi & 0xf1) != 0x60 || (w->conn & 0xffffff) != 0xfac688 ||
	    (w->pbuf & 0x30000000) != 0x30000000 || !(w->top3 & 8) ||
	    (w->pad & 0x40000))
		return -EPROTO;
	for (i = 0; i < bytes; i++)
		if (ring[i])
			return -EILSEQ;
	return 0;
}
