// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "padclock.h"

static int sample(unsigned int hz, unsigned int pause)
{
	struct oct_pad_stats s = {0};
	int rc = 0;

	for (unsigned int t = 0; !rc && t < 2100000; t += 375) {
		unsigned int lr = ((unsigned long long)t * hz * 2 / 1000000000) & 1;
		unsigned int value = (lr ? OCT_LR : 0) | ((t & 1) ? 0xfc17 : 0);

		rc = oct_pad_feed(&s, value, t, t + (t == 37500 ? pause : 150));
	}
	assert(!(s.changes & ~OCT_LR));
	if (rc == 1)
		assert(s.edges == 97 && s.max_gap_ns == 525);
	return rc;
}
int main(void)
{
	struct oct_pad_stats s = {0};

	assert(!oct_pad_feed(&s, 0, 100, 200));
	assert(oct_pad_feed(&s, OCT_LR, 150, 250) == -ETIMEDOUT);
	assert(sample(48000, 150) == 1);
	assert(sample(44100, 150) == -ERANGE);
	assert(sample(96000, 150) == -ERANGE);
	assert(sample(24000, 150) == -ERANGE);
	assert(sample(0, 150) == -ETIMEDOUT);
	assert(sample(48000, 5000) == -EAGAIN);
	puts("PASS LRCK cadence, adjacent pin isolation, wrong rates, flat and stalled samples");
}
