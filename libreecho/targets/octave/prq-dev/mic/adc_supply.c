// SPDX-License-Identifier: GPL-2.0-only
/* Dormant PRQ supply-only trial. No probe, trigger, I2C transfers or capture. */
#ifdef __KERNEL__
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/ktime.h>
#include <linux/regulator/consumer.h>
#endif

enum supply_phase { ADC_OFF, ADC_ARMED, ADC_FAILED, ADC_RECOVERY, ADC_RESTORED };
struct adc_trial {
	struct regulator *rail;
	struct i2c_adapter *bus;
	/* Only a future validated owner may supply these. No I2C in callbacks.
	 * safe: zero only for fresh board, privacy and mute checks. off: zero
	 * only for independent physical off confirmation regardless of privacy.
	 */
	int (*safe)(struct adc_trial *t, bool powered);
	int (*off)(struct adc_trial *t);
	enum supply_phase phase;
};

static int adc_rail_off(struct adc_trial *t)
{
	int enabled = regulator_is_enabled(t->rail);
	int physical = t->off(t);

	return enabled == 0 && physical == 0;
}

/* Caller serializes this single use, pins both resources and excludes other
 * clients. Only a dedicated non-I2C fixed regulator can be used under lock.
 */
int prq_adc_supply_trial(struct adc_trial *t);
int prq_adc_supply_trial(struct adc_trial *t)
{
	s64 start, elapsed;
	int rc, disable = 0;

	if (!t || t->phase != ADC_ARMED)
		return -ESHUTDOWN;
	t->phase = ADC_FAILED;
	if (!t->safe || !t->off || IS_ERR_OR_NULL(t->bus) ||
	    IS_ERR_OR_NULL(t->rail) || t->bus->nr != 0)
		return -EINVAL;
	if (t->safe(t, false) || !adc_rail_off(t))
		return -EPERM;
	if (!i2c_trylock_bus(t->bus, I2C_LOCK_ROOT_ADAPTER))
		return -EBUSY;
	if (!adc_rail_off(t) || t->safe(t, false)) {
		i2c_unlock_bus(t->bus, I2C_LOCK_ROOT_ADAPTER);
		return -EPERM;
	}
	start = ktime_to_us(ktime_get());
	rc = regulator_enable(t->rail);
	if (rc) {
		/* No acquired reference: never disable another consumer's vote. */
		i2c_unlock_bus(t->bus, I2C_LOCK_ROOT_ADAPTER);
		goto verify_off;
	}
	/* Provider owns startup-delay-us. Reject a missing delay or overrun. */
	elapsed = ktime_to_us(ktime_get()) - start;
	if (elapsed < 10000 || elapsed > 20000)
		rc = -ETIMEDOUT;
	else if (t->safe(t, true) || regulator_is_enabled(t->rail) != 1)
		rc = -EPERM;
	if (!rc) {
		usleep_range(1000, 1100);
		elapsed = ktime_to_us(ktime_get()) - start;
		if (elapsed < 11000 || elapsed > 25000)
			rc = -ETIMEDOUT;
		else if (t->safe(t, true))
			rc = -EPERM;
	}
	i2c_unlock_bus(t->bus, I2C_LOCK_ROOT_ADAPTER);
	if (!rc) {
		usleep_range(10000, 11000);
		if (t->safe(t, true) || regulator_is_enabled(t->rail) != 1)
			rc = -EPERM;
		elapsed = ktime_to_us(ktime_get()) - start;
		if (!rc && (elapsed < 21000 || elapsed > 35000))
			rc = -ETIMEDOUT;
	}
	disable = regulator_disable(t->rail);
verify_off:
	if (!adc_rail_off(t) || disable) {
		t->phase = ADC_RECOVERY;
		return -EUCLEAN;
	}
	if (!rc)
		t->phase = ADC_RESTORED;
	return rc;
}
