/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_HDMIO_CONTRACT_H
#define OCTAVE_HDMIO_CONTRACT_H
/* Stock descriptor facts; these are NOT a programming sequence. */
#define OCT_HDMI_CON0 0x370
#define OCT_HDMI_BASE 0x374
#define OCT_HDMI_CUR  0x378
#define OCT_HDMI_END  0x37c
#define OCT_HDMI_CONN 0x390
#define OCT_IRQ_CNT5  0x3bc
#define OCT_PBUF      0x3d8
#define OCT_TDM_CON1  0x548
#define OCT_TDM_CON2  0x54c
#define OCT_RATE 48000U
#define OCT_CHANNELS 6U
#define OCT_FRAMES 256U
#define OCT_BYTES (OCT_FRAMES * OCT_CHANNELS * 2U)
#define OCT_MAX_MS 100U
#define OCT_MAX_POLLS 100U
/* The only entry policy in this revision. No parameter can override it. */
static inline int oct_activation_gate(void) { return -EPERM; }
struct oct_observer {
	unsigned int base, last, samples, moved, terminal;
};
/* Fixed S16_LE zero ring, 16-byte alignment, wholly inside 32-bit DMA. */
static inline int oct_ring_valid(const unsigned char *p, unsigned int bytes,
				unsigned long long dma)
{
	unsigned int i;
	if (!p || bytes != OCT_BYTES || (dma & 15U) ||
	    dma > 0xffffffffULL - (OCT_BYTES - 1U))
		return -EINVAL;
	for (i = 0; i < bytes; ++i)
		if (p[i])
			return -EILSEQ;
	return 0;
}
/* Pure snapshot observer, not a timer and not a hardware stop mechanism.
 * Caller must supply elapsed monotonic time since activation and a fresh
 * independently verified board safety state on EVERY observation.
 */
static inline int oct_observe(struct oct_observer *s, unsigned int cur,
		unsigned int elapsed_ms, int safety_fresh_and_safe)
{
	if (s->terminal)
		return -ESHUTDOWN;
	if (!safety_fresh_and_safe) {
		s->terminal = 1;
		return -EPERM;
	}
	if (elapsed_ms >= OCT_MAX_MS || s->samples >= OCT_MAX_POLLS) {
		s->terminal = 1;
		return -ETIMEDOUT;
	}
	if ((s->base & 15U) || s->base > 0xffffffffU - (OCT_BYTES - 1U) ||
	    cur < s->base || cur - s->base >= OCT_BYTES ||
	    ((cur - s->base) % (OCT_CHANNELS * 2U))) {
		s->terminal = 1;
		return -ERANGE;
	}
	if (s->samples && cur != s->last)
		s->moved = 1;
	s->last = cur;
	++s->samples;
	return 0;
}
#endif
