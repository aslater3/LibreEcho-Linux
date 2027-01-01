// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "padclock.h"

static int sample(unsigned int hz, unsigned int pause, int quiet)
{
	struct oct_pad_stats s = { .quiet = quiet };
	int rc = 0;

	for (unsigned int t = 0; !rc && t < 2100000; t += 375) {
		unsigned int lr = ((unsigned long long)t * hz * 2 / 1000000000) & 1;
		unsigned int value = (lr ? OCT_LR : 0) | ((t & 1) ? 0xfc17 : 0);

		if (t == 37500 && pause > 150) {
			rc = oct_pad_feed(&s, value, t, t + pause);
			t += pause;
		} else {
			rc = oct_pad_feed(&s, value, t, t + 150);
		}
	}
	assert(!(s.changes & ~OCT_LR));
	if (rc == 1 && !quiet)
		assert(s.edges == 97 && s.max_gap_ns <= 4000);
	if (rc == 1 && pause > 150)
		assert(s.gaps && s.rejected_ns == pause + 525 &&
		       (quiet || s.first_edge > 37500 + pause));
	return rc;
}
/* Match the PADCLK1 accepted read count before synthetic interference.
 * A gap may invalidate observations, never extend the absolute deadline. */
static void fragment(unsigned int repeat, unsigned int quiet, int expected)
{
	struct oct_pad_stats s = { .quiet = quiet };
	unsigned int t = 0;
	int rc = 0;

	while (!rc && t < 2100000) {
		unsigned int lr = ((unsigned long long)t * 96000 / 1000000000) & 1;
		unsigned int delay = s.reads == 522 || (repeat && s.reads % 522 == 521 &&
						      s.reads > 522) ? 6200 : 150;

		rc = oct_pad_feed(&s, !quiet && lr ? OCT_LR : 0, t, t + delay);
		t += delay + 250;
	}
	assert(rc == expected && s.gaps && s.rejected_ns == 6600);
	if (repeat)
		assert(s.gaps > 2 && s.longest_ns < 1000000 && s.edges < 97);
	else if (!quiet)
		assert(s.edges == 97 && s.first_edge > 522 * 400 + 6200);
}
int main(void)
{
	struct oct_pad_stats s = {0};

	assert(!oct_pad_feed(&s, 0, 100, 200));
	assert(oct_pad_feed(&s, OCT_LR, 150, 250) == -ETIMEDOUT);
	assert(sample(48000, 150, 0) == 1);
	assert(sample(44100, 150, 0) == -ERANGE);
	assert(sample(96000, 150, 0) == -ERANGE);
	assert(sample(24000, 150, 0) == -ERANGE);
	assert(sample(0, 150, 0) == -ETIMEDOUT);
	assert(sample(48000, 5000, 0) == 1);
	assert(sample(48000, 1100000, 0) == -ETIMEDOUT);
	assert(sample(0, 5000, 1) == 1);
	assert(sample(0, 1100000, 1) == -ETIMEDOUT);
	assert(sample(48000, 150, 1) == -EBUSY);
	s = (struct oct_pad_stats){ .quiet = 1 };
	assert(!oct_pad_feed(&s, 0, 0, 100));
	assert(oct_pad_feed(&s, OCT_LR, 6000, 6100) == -EBUSY);
	for (unsigned int quiet = 0; quiet < 2; quiet++) {
		fragment(0, quiet, 1);
		fragment(1, quiet, -ETIMEDOUT);
	}
	puts("PASS LRCK quiet/active gap recovery at read 522, fragmented rejection, wrong rates and deadlines");
}