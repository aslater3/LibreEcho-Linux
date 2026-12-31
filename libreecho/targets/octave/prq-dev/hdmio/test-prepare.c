// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "prepare.h"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned int regs[1024], original[1024], writes, lost, reads, corrupt, active;
static unsigned int rd(void *ctx, unsigned int off)
{
	assert(ctx == regs && off < 4096 && !(off & 3));
	if (active && writes == active && off == OCT_HDMI_CON0)
		return 1;
	return regs[off/4] ^ (++reads == corrupt ? 1U : 0U);
}
static void wr(void *ctx, unsigned int off, unsigned int val)
{
	assert(ctx == regs && (off == OCT_HDMI_BASE || off == OCT_HDMI_END || off == OCT_PBUF));
	if (off == OCT_PBUF)
		assert(!((val ^ original[off/4]) & ~0x30000000U));
	if (++writes != lost)
		regs[off/4] = val;
}
static struct oct_mmio io = { regs, rd, wr };
static struct oct_layout l;
static void reset(void)
{
	regs[OCT_HDMI_BASE/4] = 0x44000000;
	regs[OCT_HDMI_END/4] = 0x44000fff;
	regs[OCT_PBUF/4] = 0xb5454234;
	memcpy(original, regs, sizeof(regs));
	writes = lost = reads = corrupt = active = 0;
}
int main(void)
{
	static unsigned char zeros[OCT_BYTES];
	const unsigned int off[] = {0x10, OCT_HDMI_CON0, OCT_TDM_CON1, 0x1f8, 0x3a4};
	unsigned int count;

	assert(!oct_silent_layout(&l, zeros, sizeof(zeros), 0x42000000, 12288000, 1536000, 48000));
	reset();
	assert(!oct_prepare_cycle(&io, &l) && writes == 6 && !memcmp(regs, original, sizeof(regs)));
	count = reads;
	for (unsigned int i = 0; i < sizeof(off)/sizeof(*off); ++i) {
		reset(); regs[off[i]/4] = ~0U;
		assert(oct_prepare_cycle(&io, &l) == -EBUSY && !writes);
		regs[off[i]/4] = 0;
	}
	for (unsigned int i = 1; i <= 6; ++i) {
		reset(); lost = i;
		assert(oct_prepare_cycle(&io, &l) == (i <= 3 ? -EIO : -EUCLEAN));
		if (i <= 3) assert(!memcmp(regs, original, sizeof(regs)));
	}
	for (unsigned int i = 1; i <= count; ++i) {
		reset(); corrupt = i;
		if (oct_prepare_cycle(&io, &l) != -EUCLEAN)
			assert(!memcmp(regs, original, sizeof(regs)));
	}
	for (unsigned int i = 1; i <= 6; ++i) {
		reset(); active = i;
		assert(oct_prepare_cycle(&io, &l) == -EUCLEAN && writes == i);
	}
	reset(); l.end++;
	assert(oct_prepare_cycle(&io, &l) == -EINVAL && !writes);
	printf("PASS prepare/restore: %u read fault sites, all dropped writes, busy and activation interlocks\n", count);
}
