// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "v209_pcm.h"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned char packet[OCT_PACKET];
static void reject(size_t n)
{
	struct oct_pcm_stats s;
	unsigned char zero[sizeof(s)] = {0};

	memset(&s, 0xff, sizeof(s));
	assert(oct_pcm_summary(packet, n, &s) != 0);
	assert(!memcmp(&s, zero, sizeof(s)));
}
int main(void)
{
	struct oct_pcm_stats s;
	unsigned int n, lane;

	/* Poison status and unused tail with nonzero words. */
	memset(packet, 0x55, sizeof(packet));
	packet[24] = packet[25] = 0;
	packet[26] = 209;
	for (n = 1; n <= 512; n++) {
		unsigned char *p = packet + 27*n;
		packet[19] = n & 255;
		packet[20] = n >> 8;
		for (lane = 0; lane < 9; lane++) {
			int v = lane == 0 ? -8388608 : lane == 8 ? 8388607 :
				(int)lane * (n & 1 ? -66051 : 66051);
			for (unsigned int i = 0; i < 3; i++)
				p[lane*3+i] = (unsigned int)v >> (8*i);
		}
		assert(!oct_pcm_summary(packet, sizeof(packet), &s));
		assert(s.frames == n && s.clips[0] == n && s.clips[8] == n);
		assert(s.energy[0] == (1ULL << 46)*n && s.sum[8] == 8388607LL*n);
		assert(s.sum[0] == -8388608LL*n && s.energy[8] == 8388607ULL*8388607*n);
		for (lane = 1; lane < 8; lane++) {
			long long v = lane * 66051;
			assert(s.sum[lane] == (n & 1 ? -v : 0));
			assert(s.energy[lane] == (unsigned long long)(v*v)*n);
			assert(s.peak[lane] == lane*66051 && !s.clips[lane]);
		}
	}
	reject(OCT_PACKET-1);
	for (n = 24; n <= 26; n++) {
		packet[n] ^= 1;
		reject(OCT_PACKET);
		packet[n] ^= 1;
	}
	packet[19] = 1;
	reject(OCT_PACKET);
	packet[19] = packet[20] = 0;
	reject(OCT_PACKET);
	puts("PASS v209: every 1-512 frame payload, signed nine-lane stats, invalid packets cleared");
}
