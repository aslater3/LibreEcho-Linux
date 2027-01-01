// SPDX-License-Identifier: GPL-2.0-only
#include <errno.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "serial-only.h"
#ifdef NDEBUG
#error assertions required
#endif
struct sim {
	unsigned int reg[1024], count, lost, pulses;
	int observation;
};
static unsigned int rd(void *ctx, unsigned int reg)
{
	struct sim *s = ctx;
	assert(!(reg & 3) && reg < sizeof(s->reg));
	return s->reg[reg / 4];
}
static void wr(void *ctx, unsigned int reg, unsigned int value)
{
	struct sim *s = ctx;
	assert(reg == 0 || reg == 12 || reg == OCT_TDM_CON1 || reg == OCT_TDM_CON2);
	if (!reg) assert(!((value ^ rd(ctx, 0)) & ~OCT_SERIAL_GATES));
	if (reg == OCT_TDM_CON1 && (value & 1)) assert(value == (OCT_SERIAL_FMT | 1));
	if (++s->count != s->lost) s->reg[reg / 4] = value;
}
static int pulse(struct oct_mmio *io)
{
	struct sim *s = io->ctx;
	int rc = serial_edge(io);

	s->pulses++;
	if (!rc) {
		assert(rd(s, 12) == 0x6000000c && rd(s, 0x548) == 0x1f00221d);
		assert(!rd(s, 0x370) && !rd(s, 0x10) && !rd(s, 0x1f8));
		rc = s->observation;
	}
	return serial_off(io) ? -EUCLEAN : rc;
}
static void test(unsigned int lost, int observation, int expected, unsigned int busy)
{
	struct sim s = { .lost = lost, .observation = observation };
	struct oct_mmio io = { &s, rd, wr };
	unsigned int old[1024];

	s.reg[0] = OCT_SERIAL_GATES | 0x100;
	s.reg[3] = 0x60000004;
	if (busy) s.reg[busy / 4] = ~0U;
	memcpy(old, s.reg, sizeof(old));
	assert(serial_cycle(&io, pulse) == expected);
	if (expected != -EUCLEAN) assert(!memcmp(s.reg, old, sizeof(old)));
	if (!lost && !busy) assert(s.count == 10 && s.pulses == 1);
	if (busy) assert(!s.count && !s.pulses);
}
int main(void)
{
	test(0, 0, 0, 0);
	test(0, -EAGAIN, -EAGAIN, 0);
	test(0, -ETIMEDOUT, -ETIMEDOUT, 0);
	for (unsigned int i = 1; i <= 10; i++)
		test(i, 0, i <= 5 ? -EIO : -EUCLEAN, 0);
	unsigned int regs[] = {0x10, 0x370, 0x548, 0x1f8, 0x3a4};
	for (unsigned int i = 0; i < 5; i++) test(0, 0, -EBUSY, regs[i]);
	puts("PASS serial-only: no DMA writes, busy refusal, 10 lost writes and sampling faults");
}
