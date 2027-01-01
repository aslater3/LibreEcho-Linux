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
static u8 output[3072], packet[OCT_PACKET];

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
				memcpy(row + 3*j + 1, output + i*24 + 4*j, 2);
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
#include <linux/platform_device.h>
#include "silent-ring.h"

static int __init ring_test(void)
{
	const struct platform_device_info info = {
		.name = "octave-test-dma", .id = PLATFORM_DEVID_NONE,
		.dma_mask = DMA_BIT_MASK(32),
	};
	static struct oct_ring ring;
	struct oct_layout l;
	struct platform_device *pdev = platform_device_register_full(&info);
	int rc = -EINVAL;

	if (IS_ERR(pdev))
		return PTR_ERR(pdev);
	if (oct_ring_alloc(&ring, &pdev->dev) || oct_ring_discard(&ring) ||
	    oct_ring_alloc(&ring, &pdev->dev) || oct_ring_alloc(&ring, &pdev->dev) != -EBUSY)
		goto out;
	((u8 *)ring.cpu)[OCT_BYTES - 1] = 1;
	if (oct_ring_pin(&ring, &l, 12288000, 1536000, 48000) != -EILSEQ || l.base)
		goto out;
	((u8 *)ring.cpu)[OCT_BYTES - 1] = 0;
	if (oct_ring_pin(&ring, &l, 12288000, 3072000, 48000) != -ERANGE || l.base ||
	    oct_ring_pin(&ring, &l, 12288000, 1536000, 48000) ||
	    l.base != ring.addr || l.end != ring.addr + OCT_BYTES - 1 ||
	    l.frames_per_period != 128 || oct_ring_discard(&ring) != -EBUSY ||
	    oct_ring_pin(&ring, &l, 12288000, 1536000, 48000) != -EBUSY || l.base)
		goto out;
	pr_info("OCTAVE coherent ring PASS: %u bytes pinned, no device submission\n", OCT_BYTES);
	rc = 0;
out:
	/* Fixture only: no address has ever been submitted to a device. */
	ring.pinned = false;
	if (ring.cpu)
		oct_ring_discard(&ring);
	platform_device_unregister(pdev);
	return rc;
}

#include "tone.h"
static struct oct_pcm speaker;
static struct delayed_work sink;
static unsigned int block, slot;
static bool playing;

static void consume(struct work_struct *unused)
{
	static int words[128][6];

	if (!READ_ONCE(playing) || oct_pcm_output(&speaker, words, sizeof(words)))
		return;
	if (!block)
		for (unsigned int j = 1; j <= 4; j++)
			if (words[1][j])
				slot = j;
	if (!slot)
		return;
	for (unsigned int i = 0; i < 128; i++)
		for (unsigned int j = 0; j < 6; j++)
			if (words[i][j] != tone_word(slot, block * 128 + i, j)) {
				pr_err("bad tone payload\n");
				return;
			}
	if (++block == TONE_FRAMES / 128)
		pr_info("verified tone slot %u\n", slot);
	else if (READ_ONCE(playing))
		schedule_delayed_work(&sink, 1);
}
static int prime(void *ctx, int dir)
{
	block = slot = 0;
	return 0;
}
static int run(void *ctx, int dir, bool on)
{
	WRITE_ONCE(playing, on);
	if (on)
		schedule_delayed_work(&sink, 1);
	return 0;
}
static int fence(void *ctx, int dir)
{
	cancel_delayed_work_sync(&sink);
	return 0;
}
static const struct oct_pcm_ops speaker_ops = {
	.prepare = prime, .trigger = run, .sync_stop = fence, .ready = ready,
};

static int __init fixture_init(void)
{
	struct snd_card *card;
	struct device *parent;
	int rc;

	if (!strstr(init_utsname()->release, "-octave-pcm-test-only"))
		return -ENODEV;
	rc = ring_test();
	if (rc)
		return rc;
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
	INIT_DELAYED_WORK(&sink, consume);
	rc = oct_pcm_new(card, &test, NULL, &fixture_ops, 0);
	if (!rc)
		rc = oct_playback_new(card, &speaker, NULL, &speaker_ops, 1);
	if (!rc)
		rc = snd_card_register(card);
	if (rc) {
		snd_card_free(card);
		root_device_unregister(parent);
	}
	return rc;
}
late_initcall(fixture_init);