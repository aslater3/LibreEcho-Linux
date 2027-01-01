/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_PCM_H
#define OCTAVE_PCM_H
#include <sound/core.h>
#include <sound/pcm.h>

/* prepare and sync_stop can sleep. trigger and ready are atomic; never
 * re-enter ALSA from them. Stop must invalidate pending completions and
 * sync_stop must join workers before returning, even on hardware failure.
 * The ALSA ring is CPU-only. No device can DMA into it or retain its address.
 */
struct oct_pcm_ops {
	int (*prepare)(void *ctx, int dir);
	int (*trigger)(void *ctx, int dir, bool run);
	int (*sync_stop)(void *ctx, int dir);
	bool (*ready)(void *ctx, int dir);
};
struct oct_pcm {
	struct snd_pcm *pcm;
	const struct oct_pcm_ops *ops;
	void *ctx;
	unsigned int pos[2];
	bool running[2];
	unsigned int pending;
	u8 tail[160 * 27];
};
int oct_playback_new(struct snd_card *card, struct oct_pcm *o, void *ctx,
		     const struct oct_pcm_ops *ops, unsigned int device);
int oct_pcm_new(struct snd_card *card, struct oct_pcm *o, void *ctx,
		const struct oct_pcm_ops *ops, unsigned int device);
/* Worker context only. Caller owns a separate 3072-byte output period;
 * never submit it on error. Capture accepts a complete SPI transaction. */
int oct_pcm_output(struct oct_pcm *o, void *period, size_t bytes);
int oct_pcm_input(struct oct_pcm *o, const u8 *packet, size_t bytes);
#endif