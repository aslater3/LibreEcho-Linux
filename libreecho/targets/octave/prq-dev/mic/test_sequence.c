// SPDX-License-Identifier: GPL-2.0-only
#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include "v209_sequence.h"

struct trial {
	int calls, fail, rev, early, delay, polls, reads, downloads, reset, spi, high, pre, post;
};
static int simulate(void *ctx, enum oct_action action)
{
	struct trial *t = ctx;
	if (++t->calls == t->fail)
		return -EIO;
	switch (action) {
	case HOLD: t->reset = 1; break;
	case SELECT_LOW: assert(t->pre == (t->reset ? 1 : 2)); t->high = 0; break;
	case RELEASE: assert(t->reset && !t->spi && !t->high); t->reset = 0; break;
	case SELECT_HIGH: t->high = 1; break;
	case PRE_CLOCKS: assert(t->high && !t->spi && !t->downloads); t->pre++; break;
	case POST_CLOCKS: assert(t->high && !t->spi && t->polls > t->delay); t->post++; break;
	case SELECT_SPI: t->spi = 1; break;
	case DONE: return t->downloads ? ++t->polls > t->delay : t->early;
	case DOWNLOAD: assert(!t->spi && !t->high && !t->reset && t->pre == 2); t->downloads++; break;
	case REV: assert(t->post == 1 && t->downloads == 1 && t->spi && !t->reset); t->reads++; return t->rev;
	case WAIT_ONE: case SETTLE: break;
	}
	return 0;
}
int main(void)
{
	struct trial t = { .rev = 209, .delay = 4 };
	int i, calls;
	assert(oct_identify(&t, simulate) == 209);
	assert(t.reset && t.spi && t.downloads == 1 && t.reads == 1);
	calls = t.calls;
	for (i = 1; i <= calls; ++i) {
		t = (struct trial){ .rev = 209, .delay = 4, .fail = i };
		assert(oct_identify(&t, simulate) == -EIO);
		assert(t.downloads <= 1 && t.reads <= 1);
		if (i < calls-1)
			assert(t.reset && t.spi);
	}
	t = (struct trial){ .early = 1 };
	assert(oct_identify(&t, simulate) == -EIO && !t.downloads && t.reset);
	t = (struct trial){ .delay = 5 };
	assert(oct_identify(&t, simulate) == -ETIMEDOUT && t.polls == 5 && !t.reads && t.reset);
	t = (struct trial){ .rev = 34 };
	assert(oct_identify(&t, simulate) == -ENODEV && t.reset && t.spi);
	printf("PASS modeled v209 identification: %d injected step failures, stale/high, timeout, sibling rejection\n", calls);
	return 0;
}
