// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <errno.h>
#include <stdio.h>
#ifdef NDEBUG
#error assertions required
#endif
struct work_struct { int unused; };
struct gpio_desc { bool low; };
typedef long long s64;
#define container_of(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define ktime_to_us(x) (x)
static struct gpio_desc line;
static s64 now;
static int drives, releases, checks, fail_check, fail_drive, stuck, late;
static s64 ktime_get(void) { return now; }
static void usleep_range(unsigned lo, unsigned hi)
{
	assert(lo <= hi && hi <= 101000);
	now += lo + late;
}
static int gpiod_direction_output_raw(struct gpio_desc *d, int v)
{
	assert(d == &line && !v && !drives && !releases && checks == 1);
	drives++;
	d->low = true;
	return fail_drive ? -EIO : 0;
}
static int gpiod_direction_input(struct gpio_desc *d)
{
	assert(d == &line && drives == 1 && releases < 3);
	if (++releases <= stuck)
		return -EIO;
	d->low = false;
	return 0;
}
#define BIT(n) (1U << (n))
struct regmap { int unused; };
static struct regmap pads;
static unsigned int inject_reg, flip;
static int regmap_read_bypassed(struct regmap *map, unsigned int reg, unsigned int *v)
{
	assert(map == &pads);
	switch (reg) {
	case 0x300: checks++; *v = 0; break;
	case 0x320: *v = 0; break;
	case 0x500: *v = 0x2002; break;
	case 0x600: *v = 2; break;
	case 0x900: *v = 0x1004; break;
	case 0x100: *v = 0; break;
	case 0x000: *v = line.low ? 0x2000 : 0; break;
	case 0x200:
		if (line.low && fail_check == -1) now += 6000;
		*v = line.low ? 2 : 0x2002;
		break;
	default: assert(0); return -EIO;
	}
	if (checks == fail_check && reg == inject_reg) {
		if (!flip) return -EIO;
		*v ^= flip;
	}
	return 0;
}
#include "radio-reset.c"
static void run(int bad_check, int drive_err, int failures, int delay,
		int expected, int tries)
{
	struct prq_reset job = {.reset=&line, .pads=&pads, .phase=PRQ_ARMED};
	line.low = false;
	now = drives = releases = checks = 0;
	fail_check = bad_check;
	fail_drive = drive_err;
	stuck = failures;
	late = delay;
	prq_reset_work(&job.work);
	assert(job.result == expected && releases == tries);
	assert(job.phase == (expected ? PRQ_FAILED : PRQ_RELEASED));
	assert(line.low == (expected == -EUCLEAN));
	assert(drives == !!tries);
	if (bad_check == 2 || drive_err) assert(now < 1000);
	if (!expected) assert(now == 100100);
	prq_reset_work(&job.work);
	assert(drives == !!tries && releases == tries && job.result == expected);
}
int main(void)
{
	static const unsigned int cases[][2] = {
		{0x300,0x38}, {0x320,0xe00}, {0x500,0x2002}, {0x600,0x2002},
		{0x900,0x1004}, {0x100,0x2002}, {0,0x2002}, {0x200,0x2002}
	};
	unsigned int count = 0;
	for (unsigned int i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
		inject_reg = cases[i][0];
		for (flip = 0; flip <= 0x8000; flip = flip ? flip << 1 : 1) {
			if (flip && !(flip & cases[i][1])) continue;
			run(1,0,0,0,-EPERM,0);
			run(2,0,0,0,-EIO,1);
			run(3,0,0,0,-EIO,2);
			count += 3;
		}
	}
	printf("PASS %u PRQ register faults across three phases\n", count);
	flip = 0;
	run(0,0,0,0,0,1);
	run(1,0,0,0,-EPERM,0);
	run(2,0,0,0,-EIO,1);
	run(3,0,0,0,-EIO,2);
	run(0,1,0,0,-EIO,1);
	run(0,0,1,0,-EIO,2);
	run(0,0,2,0,-EIO,3);
	run(0,0,3,0,-EUCLEAN,3);
	run(0,1,3,0,-EUCLEAN,3);
	run(0,0,0,12000,-ETIMEDOUT,1);
	run(-1,0,0,0,-ETIMEDOUT,1);
	puts("PASS modeled PRQ release: preflight, partial drive, retries, stuck, late, no reassertion");
}
