// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "i2s64.c"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned char zero[6144];
#define CHECK() oct_i2s64_validate(&w, zero, sizeof(zero), 0x42000000)
#define BAD(field, value, error) do { w = good; w.field = (value); assert(CHECK() == -(error)); } while (0)
int main(void)
{
	const struct oct_wire good = {
		.rate = 48000, .mclk = 12288000, .bclk = 3072000, .div = 0x030f,
		.tdm1 = 0x1f00221c, .tdm2 = 0x4210, .hdmi = 0x60, .conn = 0xfac688,
		.pbuf = 0x300003ff, .top3 = 8, .pad = 0,
		.mode = 0, .fmt = 0x40, .misc = 0, .clock = 2,
	};
	struct oct_wire w = good;
	unsigned int i;

	assert(!CHECK() && oct_activation_gate() == -EPERM);
	BAD(clock, 0, EPROTO); /* reset PLL selection */
	BAD(clock, 0x12, EPROTO);
	BAD(fmt, 0, EPROTO);
	BAD(fmt, 0x44, EPROTO);
	BAD(misc, 2, EPROTO);
	BAD(misc, 0x10, EPROTO);
	BAD(mode, 0x40, EPROTO);
	BAD(clock, (unsigned int)-EIO, EPROTO);
	BAD(bclk, 1536000, ERANGE);
	BAD(div, 0x070f, ERANGE);
	BAD(mclk, 11289600, ERANGE);
	BAD(rate, 44100, ERANGE);
	BAD(tdm1, 0x0f00011c, EPROTO);
	BAD(tdm1, 0x1f00221d, EPROTO);
	BAD(tdm2, 0x3210, EPROTO);
	BAD(conn, 0xfac4c8, EPROTO);
	BAD(hdmi, 0x61, EPROTO);
	BAD(top3, 0, EPROTO);
	BAD(pad, 0x40000, EPROTO);
	BAD(pbuf, 0x3ff, EPROTO);
	BAD(pbuf, 0x100003ff, EPROTO);
	w = good;
	assert(oct_i2s64_validate(&w, zero, 3072, 0x42000000) == -EINVAL);
	assert(oct_i2s64_validate(&w, zero, sizeof(zero), 0xfffff000) == -EINVAL);
	for (i = 0; i < sizeof(zero); i++) {
		zero[i] = 1;
		assert(CHECK() == -EILSEQ);
		zero[i] = 0;
	}
	printf("PASS I2S64 MCLK=%u BCLK=%u bytes=%zu; incompatible clock, format and dirty rings rejected\n",
	       w.mclk, w.bclk, sizeof(zero));
}
