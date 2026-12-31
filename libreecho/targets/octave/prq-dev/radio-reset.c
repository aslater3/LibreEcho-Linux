// SPDX-License-Identifier: GPL-2.0-only
/* Dormant PRQ worker. No binding, line acquisition, trigger or Kbuild entry. */
#ifdef __KERNEL__
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/ktime.h>
#include <linux/workqueue.h>
#endif

enum prq_phase { PRQ_OFF, PRQ_ARMED, PRQ_FAILED, PRQ_RELEASED };
struct prq_reset {
	struct work_struct work;
	struct gpio_desc *reset;
	/* Read actual pads, not the GPIO descriptor's cached direction.
	 * Require PRQ mux/IES, SWCLK input high, RESET latch low,
	 * RESET direction and sampled DIN matching the requested phase.
	 */
	int (*verify)(struct prq_reset *job, bool asserted);
	enum prq_phase phase;
	int result;
};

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
	if (!job->reset || !job->verify || job->verify(job, false))
		return;
	start = ktime_to_us(ktime_get());
	rc = gpiod_direction_output_raw(job->reset, 0);
	/* Even a failed direction change can have partially asserted RESET. */
	if (!rc)
		rc = job->verify(job, true);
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
		if (!job->verify(job, false)) {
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
