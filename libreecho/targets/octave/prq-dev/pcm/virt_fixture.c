// SPDX-License-Identifier: GPL-2.0-only
/* QEMU ONLY. No physical hardware, timer-generated silence or board init. */
#include <linux/module.h>
#include <linux/utsname.h>
#include <linux/workqueue.h>
#include "octave_pcm.h"
#include "../mic/octave_v209.h"

static struct oct_pcm test;
static struct delayed_work task;
static unsigned long active;
static unsigned int period;
static u8 output[1536], packet[OCT_PACKET];

static void tick(struct work_struct *unused)
{
	if (READ_ONCE(active) != 3)
		return;
	if (oct_pcm_output(&test, output, sizeof(output)))
		return;
	/* Mirror 128 playback frames into lanes 0..5, separate tags in 6..8.
	 * Non-sample regions are poisoned. This is not an acoustic model. */
	memset(packet, 0x55, sizeof(packet));
	packet[19] = 128;
	packet[20] = packet[24] = packet[25] = 0;
	packet[26] = 209;
	/* Synthetic overrun marker reserved for this isolated fixture. */
	if (output[0] == 0xad && output[1] == 0xde && !period)
		packet[25] = 1;
	for (unsigned int i = 0; i < 128; ++i) {
		u8 *row = packet + (i + 1) * 27;

		for (unsigned int j = 0; j < 9; ++j) {
			row[3*j] = j;
			if (j < 6)
				memcpy(row + 3*j + 1, output + i*12 + 2*j, 2);
			else {
				row[3*j + 1] = i;
				row[3*j + 2] = period;
			}
		}
	}
	if (oct_pcm_input(&test, packet, sizeof(packet)))
		return;
	if (++period < 20)
		schedule_delayed_work(&task, msecs_to_jiffies(6));
}

static int prepare(void *ctx, int dir)
{
	if (!READ_ONCE(active))
		period = 0;
	return 0;
}
static int trigger(void *ctx, int dir, bool on)
{
	if (on) {
		set_bit(dir, &active);
		if (READ_ONCE(active) == 3)
			schedule_delayed_work(&task, msecs_to_jiffies(10));
	} else {
		clear_bit(dir, &active);
	}
	return 0;
}
static int join(void *ctx, int dir)
{
	cancel_delayed_work_sync(&task);
	return 0;
}
static bool ready(void *ctx, int dir) { return true; }
static const struct oct_pcm_ops fixture_ops = {
	.prepare = prepare, .trigger = trigger, .sync_stop = join, .ready = ready,
};
static int __init fixture_init(void)
{
	struct snd_card *card;
	struct device *parent;
	int rc;

	if (!strstr(init_utsname()->release, "-octave-pcm-test-only"))
		return -ENODEV;
	INIT_DELAYED_WORK(&task, tick);
	parent = root_device_register("octave-test");
	if (IS_ERR(parent))
		return PTR_ERR(parent);
	rc = snd_card_new(parent, 0, "OctaveTest", THIS_MODULE, 0, &card);
	if (rc < 0) {
		root_device_unregister(parent);
		return rc;
	}
	strscpy(card->driver, "OctaveTest");
	strscpy(card->shortname, "OCTAVE virtual test only");
	strscpy(card->longname, "OCTAVE virtual test only");
	rc = oct_pcm_new(card, &test, NULL, &fixture_ops, 0);
	if (!rc)
		rc = snd_card_register(card);
	if (rc) {
		snd_card_free(card);
		root_device_unregister(parent);
	}
	return rc;
}
late_initcall(fixture_init);
