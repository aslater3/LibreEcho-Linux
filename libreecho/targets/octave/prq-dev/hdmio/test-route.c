// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "route.h"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned int regs[1024], saved[1024], writes, drop, busy, reads, fault;
static unsigned int rd(void *ctx, unsigned int reg)
{
	assert(ctx == regs && reg < 4096 && !(reg & 3));
	if (busy && writes >= busy && reg == OCT_HDMI_CON0)
		return 1;
	return regs[reg/4] ^ (++reads == fault ? 1U : 0U);
}
static void wr(void *ctx, unsigned int reg, unsigned int val)
{
	assert(ctx == regs && writes < 8);
	assert(reg == 0x548 || reg == 0x54c || reg == 0x370 || reg == 0x390);
	if (reg == 0x548 || reg == 0x370) assert(!(val & 1));
	if (++writes != drop) regs[reg/4] = val;
}
static struct oct_mmio io = {regs, rd, wr};
static struct oct_route_log logbuf;
static void reset(void)
{
	memset(regs, 0, sizeof(regs));
	regs[0x390/4] = 0xaafac4c8;
	regs[0x370/4] = 0x80000000;
	regs[0x548/4] = 0x80000000;
	regs[0x54c/4] = 0x81000000;
	memcpy(saved, regs, sizeof(regs));
	writes = drop = busy = reads = fault = 0;
}
int main(void)
{
	unsigned int n, i;
	reset();
	assert(!oct_route_cycle(&io, &logbuf));
	assert(writes == 8 && logbuf.undone == 4 && !memcmp(regs,saved,sizeof(regs)));
	assert(logbuf.seen[0] == 0x8f00011c && logbuf.seen[1] == 0x81004210);
	assert(logbuf.seen[2] == 0x80000060 && logbuf.seen[3] == 0xaafac688);
	for (i = 0; i < 8; i++) assert(((logbuf.seen[3] >> (3*i)) & 7) == i);
	n = reads;
	for (i = 1; i <= n; i++) {
		reset(); fault = i;
		if (oct_route_cycle(&io, &logbuf) != -EUCLEAN)
			assert(!memcmp(regs, saved, sizeof(regs)));
	}
	for (i = 1; i <= 8; i++) {
		reset(); drop = i;
		assert(oct_route_cycle(&io, &logbuf) == (i <= 4 ? -EIO : -EUCLEAN));
		reset(); busy = i;
		assert(oct_route_cycle(&io, &logbuf) == -EUCLEAN && writes == i);
	}
	reset(); regs[0x548/4] |= 1;
	assert(oct_route_cycle(&io, &logbuf) == -EBUSY && !writes);
	printf("PASS PRQ lane order, S16, restore, %u read sites, lost writes, activation refusal\n", n);
}
