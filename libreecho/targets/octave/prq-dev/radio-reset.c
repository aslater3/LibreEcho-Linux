// SPDX-License-Identifier: GPL-2.0-only
/* Dormant PRQ worker. No binding, line acquisition, trigger or Kbuild entry. */
#ifdef __KERNEL__
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/ktime.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>
#endif

enum prq_phase { PRQ_OFF, PRQ_ARMED, PRQ_FAILED, PRQ_RELEASED };
struct prq_reset {
	struct work_struct work;
	struct gpio_desc *reset;
	struct regmap *pads; /* MT8167 pinctrl regmap1, supplied by future owner */
	enum prq_phase phase;
	int result;
};

/* PRQ GPIO1 (SWCLK) and GPIO13 (RESET) share port 0. Read only base
 * registers, not SET/CLR aliases. The samples are not an atomic snapshot.
 */
static int prq_verify(struct prq_reset *job, bool asserted)
{
	const unsigned int sw = BIT(1), rst = BIT(13), pins = sw | rst;
	const unsigned int ies_mask = BIT(2) | BIT(12);
	unsigned int mode0, mode2, en, sel, ies, out, dir, in;
	struct regmap *map = job->pads;

	if (regmap_read_bypassed(map, 0x300, &mode0) ||
	    regmap_read_bypassed(map, 0x320, &mode2) ||
	    regmap_read_bypassed(map, 0x500, &en) ||
	    regmap_read_bypassed(map, 0x600, &sel) ||
	    regmap_read_bypassed(map, 0x900, &ies) ||
	    regmap_read_bypassed(map, 0x100, &out) ||
	    regmap_read_bypassed(map, 0x000, &dir) ||
	    regmap_read_bypassed(map, 0x200, &in))
		return -EIO;
	/* Five three-bit mux fields per register. Preserve the previously
	 * observed pull-up on SWCLK and pull-down on RESET in every phase.
	 */
	if ((mode0 & (7U << 3)) || (mode2 & (7U << 9)) ||
	    (en & pins) != pins || (sel & pins) != sw ||
	    (ies & ies_mask) != ies_mask || (out & pins) ||
	    (dir & pins) != (asserted ? rst : 0) ||
	    (in & pins) != (asserted ? sw : pins))
		return -EIO;
	return 0;
}

/* One private non-requeueable work item. Caller owns all resources until
 * flush_work(), even on listener death. Never drive a high output.
 */
void prq_reset_work(struct work_struct *work);
void prq_reset_work(struct work_struct *work)
{
	struct prq_reset *job = container_of(work, struct prq_reset, work);
	s64 start, asserted_at, elapsed;
	int rc, attempt;

	if (job->phase != PRQ_ARMED)
		return;
	job->phase = PRQ_FAILED;
	job->result = -EPERM;
	if (!job->reset || !job->pads || prq_verify(job, false))
		return;
	start = ktime_to_us(ktime_get());
	rc = gpiod_direction_output_raw(job->reset, 0);
	/* Even a failed direction change can have partially asserted RESET. */
	if (!rc)
		rc = prq_verify(job, true);
	if (!rc) {
		asserted_at = ktime_to_us(ktime_get());
		elapsed = asserted_at - start;
		if (elapsed < 0 || elapsed > 5000) {
			rc = -ETIMEDOUT;
		} else {
			usleep_range(100000, 101000);
			if (ktime_to_us(ktime_get()) - asserted_at < 100000)
				rc = -ETIMEDOUT;
		}
	}
	for (attempt = 0; attempt < 3; attempt++) {
		int release = gpiod_direction_input(job->reset);

		if (release && !rc)
			rc = -EIO;
		usleep_range(100, 200);
		if (!prq_verify(job, false)) {
			elapsed = ktime_to_us(ktime_get()) - start;
			if (!rc && (elapsed < 100000 || elapsed > 110000))
				rc = -ETIMEDOUT;
			job->result = rc;
			if (!rc)
				job->phase = PRQ_RELEASED;
			return;
		}
		if (!rc)
			rc = -EIO;
	}
	/* Unconfirmed release overrides the original failure. Retain ownership. */
	job->result = -EUCLEAN;
}
