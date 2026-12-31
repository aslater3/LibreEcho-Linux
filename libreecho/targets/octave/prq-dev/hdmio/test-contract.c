/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "contract.h"
int main(void)
{
	unsigned char ring[OCT_BYTES] = {0};
	struct oct_observer s = { .base = 0x1000 };
	unsigned int i;
	assert(oct_activation_gate() == -EPERM);
	assert(!oct_ring_valid(ring, sizeof(ring), 0x1000));
	assert(oct_ring_valid(0, sizeof(ring), 0x1000) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring)-1, 0x1000) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring), 0x1001) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring), 0xfffffff0ULL) == -EINVAL);
	for (i = 0; i < sizeof(ring); ++i) {
		ring[i] = 1;
		assert(oct_ring_valid(ring, sizeof(ring), 0x1000) == -EILSEQ);
		ring[i] = 0;
	}
	assert(!oct_observe(&s, 0x1000, 0, 1));
	assert(!oct_observe(&s, 0x100c, 1, 1) && s.moved);
	assert(!oct_observe(&s, 0x1000, 2, 1)); /* ring wrap */
	assert(oct_observe(&s, 0x1000, 100, 1) == -ETIMEDOUT);
	assert(oct_observe(&s, 0x1000, 0, 1) == -ESHUTDOWN);
	memset(&s, 0, sizeof(s)); s.base = 0x1000;
	assert(oct_observe(&s, 0x1000, 0, 0) == -EPERM);
	assert(oct_observe(&s, 0x1000, 0, 1) == -ESHUTDOWN);
	memset(&s, 0, sizeof(s)); s.base = 0x1000;
	assert(oct_observe(&s, 0x1001, 0, 1) == -ERANGE);
	memset(&s, 0, sizeof(s)); s.base = 0x1000;
	assert(oct_observe(&s, 0x1000 + OCT_BYTES, 0, 1) == -ERANGE);
	memset(&s, 0, sizeof(s)); s.base = 0x1000;
	for (i = 0; i < OCT_MAX_POLLS; ++i)
		assert(!oct_observe(&s, 0x1000, 0, 1));
	assert(!s.moved);
	assert(oct_observe(&s, 0x1000, 0, 1) == -ETIMEDOUT);
	puts("PASS: zero ring, every-byte corruption, DMA bounds, cursor/wrap, stale safety, latched faults, deadlines, admission blocked");
	return 0;
}
