// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#ifdef NDEBUG
#error assertions required
#endif
#define I2C_LOCK_ROOT_ADAPTER 1
#define IS_ERR_OR_NULL(p) (!(p) || (uintptr_t)(p) >= (uintptr_t)-4095)
#define ktime_to_us(t) (t)
typedef long long s64;
struct regulator { int on; };
struct i2c_adapter { int nr; };
static struct regulator rail;
static struct i2c_adapter bus;
static int locked, enables, disables, guards, reads, waits, off_checks;
static s64 now;
enum fault { NONE, BUSY, ENABLE, PARTIAL, DISABLE, EARLY, LATE, STALE,
             WRONG_BUS, BAD_RAIL, ALREADY_ON, MISSING_GUARD, OVERRUN };
static enum fault fault;
static int veto, read_fail;
static s64 ktime_get(void) { return now; }
static int i2c_trylock_bus(struct i2c_adapter *b, int flags)
{
	assert(b == &bus && !locked && flags == 1);
	locked = fault != BUSY;
	return locked;
}
static void i2c_unlock_bus(struct i2c_adapter *b, int flags)
{
	assert(b == &bus && locked && flags == 1);
	locked = 0;
}
static int regulator_enable(struct regulator *r)
{
	assert(r == &rail && !r->on && locked && guards == 2 && !enables);
	enables++;
	r->on = fault != ENABLE;
	now += fault == EARLY ? 9999 : fault == LATE ? 20001 : 10000;
	return fault == ENABLE || fault == PARTIAL ? -EIO : 0;
}
static int regulator_disable(struct regulator *r)
{
	assert(r == &rail && r->on && !locked && !disables && fault != PARTIAL);
	disables++;
	r->on = fault == DISABLE;
	return r->on ? -EIO : 0;
}
static int regulator_is_enabled(struct regulator *r)
{
	assert(r == &rail);
	return ++reads == read_fail ? -EIO : r->on;
}
static void usleep_range(unsigned lo, unsigned hi)
{
	assert(rail.on && waits < 2);
	if (!waits) assert(locked && lo == 1000 && hi == 1100);
	else assert(!locked && lo == 10000 && hi == 11000);
	now += lo + (fault == OVERRUN ? 10000 : 0);
	waits++;
}
#include "adc_supply.c"
static int safe(struct adc_trial *t, bool on)
{
	assert(t->phase == ADC_FAILED && (rail.on == on || fault == ALREADY_ON));
	return ++guards == veto ? -EACCES : 0;
}
static int off(struct adc_trial *t)
{
	assert(t->phase == ADC_FAILED);
	off_checks++;
	return rail.on || (fault == STALE && disables);
}
static void run(enum fault f, int deny, int read_error, int want, int votes, int drops)
{
	struct adc_trial t = {&rail, &bus, safe, off, ADC_ARMED};
	fault = f; veto = deny; read_fail = read_error;
	enables = disables = guards = reads = waits = off_checks = 0;
	now = 0;
	rail.on = 0;
	bus.nr = f == WRONG_BUS;
	if (f == BAD_RAIL) t.rail = (struct regulator *)(intptr_t)-19;
	if (f == MISSING_GUARD) t.safe = NULL;
	if (f == ALREADY_ON) { rail.on = 1; }
	assert(prq_adc_supply_trial(&t) == want);
	assert(t.phase == (!want ? ADC_RESTORED : want == -EUCLEAN ? ADC_RECOVERY : ADC_FAILED));
	assert(prq_adc_supply_trial(&t) == -ESHUTDOWN);
	assert(!locked && enables == votes && disables == drops);
	if (votes) assert(off_checks == 3);
	if (!want) assert(now == 21000 && waits == 2 && !rail.on);
	if (deny) assert(guards == deny && waits == (deny > 3 ? deny - 3 : 0));
}
int main(void)
{
	run(NONE,0,0,0,1,1);
	for (int i = 1; i <= 5; i++) {
		run(NONE,i,0,-EPERM,i > 2,i > 2);
		run(NONE,0,i,i == 5 ? -EUCLEAN : -EPERM,i > 2,i > 2);
	}
	run(WRONG_BUS,0,0,-EINVAL,0,0);
	run(BAD_RAIL,0,0,-EINVAL,0,0);
	run(MISSING_GUARD,0,0,-EINVAL,0,0);
	run(ALREADY_ON,0,0,-EPERM,0,0);
	run(BUSY,0,0,-EBUSY,0,0);
	run(ENABLE,0,0,-EIO,1,0);
	run(PARTIAL,0,0,-EUCLEAN,1,0);
	run(DISABLE,0,0,-EUCLEAN,1,1);
	run(STALE,0,0,-EUCLEAN,1,1);
	run(EARLY,0,0,-ETIMEDOUT,1,1);
	run(LATE,0,0,-ETIMEDOUT,1,1);
	run(OVERRUN,0,0,-ETIMEDOUT,1,1);
	puts("PASS modeled PRQ supply: locking, delays, vetoes, reference balance, recovery");
}
