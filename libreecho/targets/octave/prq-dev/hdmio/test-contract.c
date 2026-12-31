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
	struct oct_layout l;
	unsigned int i;
	assert(oct_activation_gate() == -EPERM);
	assert(!oct_silent_layout(&l, ring, sizeof(ring), 0xfffff400ULL,
				  12288000, 1536000, 48000));
	assert(l.base == 0xfffff400U && l.end == 0xffffffffU);
	assert(l.frame_bytes == 12 && l.frames_per_period == 128);
	assert(l.lane_pairs[0] == 0 && l.lane_pairs[1] == 1 &&
	       l.lane_pairs[2] == 2 && l.lane_pairs[3] == 4);
	assert(oct_silent_layout(&l, ring, sizeof(ring), 0x1000,
				 12288000, 4608000, 48000) == -ERANGE);
	assert(!l.base && !l.end && !l.frame_bytes && !l.frames_per_period);
	assert(oct_silent_layout(&l, ring, sizeof(ring), 0x1000,
				 11289600, 1536000, 48000) == -ERANGE);
	assert(oct_silent_layout(&l, ring, sizeof(ring), 0x1000,
				 12288000, 1536000, 44100) == -ERANGE);
	assert(oct_silent_layout(&l, ring, sizeof(ring), 0,
				 12288000, 1536000, 48000) == -ERANGE);
	puts("PASS: three stereo lanes, clock mismatch rejection, inclusive DMA end");
	assert(!oct_ring_valid(ring, sizeof(ring), 0x1000));
	assert(oct_ring_valid(0, sizeof(ring), 0x1000) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring)-1, 0x1000) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring), 0x1001) == -EINVAL);
	assert(oct_ring_valid(ring, sizeof(ring), 0xfffffff0ULL) == -EINVAL);
	for (i = 0; i < sizeof(ring); ++i) {
		ring[i] = 1;
		assert(oct_silent_layout(&l, ring, sizeof(ring), 0x1000,
					 12288000, 1536000, 48000) == -EILSEQ);
		assert(oct_ring_valid(ring, sizeof(ring), 0x1000) == -EILSEQ);
		ring[i] = 0;
	}
	assert(oct_observe(&s, 0x1000, 0, -EIO) == -EPERM);
	assert(oct_observe(&s, 0x1000, 0, 1) == -ESHUTDOWN);
	s = (struct oct_observer){ .base = 0x1000 };
	assert(!oct_observe(&s, 0x1000, 3, 1));
	assert(oct_observe(&s, 0x100c, 2, 1) == -ETIMEDOUT && !s.moved);
	s = (struct oct_observer){ .base = 0x1000 };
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
