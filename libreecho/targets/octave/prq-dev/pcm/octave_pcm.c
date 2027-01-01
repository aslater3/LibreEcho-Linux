// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include "octave_pcm.h"
#include "../mic/octave_v209.h"

#define OUT_FRAMES 128U
#define OUT_BYTES (OUT_FRAMES * 6 * 4)
#define IN_PERIOD (160U * OCT_STRIDE)
#define PLAY SNDRV_PCM_STREAM_PLAYBACK
#define REC SNDRV_PCM_STREAM_CAPTURE

static int oct_open(struct snd_pcm_substream *s)
{
	bool rec = s->stream == REC;
	unsigned int period = rec ? IN_PERIOD : OUT_BYTES;
	struct snd_pcm_runtime *r = s->runtime;

	r->hw = (struct snd_pcm_hardware) {
		.info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER,
		.formats = rec ? SNDRV_PCM_FMTBIT_S24_3LE : SNDRV_PCM_FMTBIT_S32_LE,
		.rates = rec ? SNDRV_PCM_RATE_16000 : SNDRV_PCM_RATE_48000,
		.rate_min = rec ? 16000 : 48000, .rate_max = rec ? 16000 : 48000,
		.channels_min = rec ? 9 : 6, .channels_max = rec ? 9 : 6,
		.period_bytes_min = period, .period_bytes_max = period,
		.periods_min = 8, .periods_max = 32, .buffer_bytes_max = period * 32,
	};
	return snd_pcm_hw_constraint_integer(r, SNDRV_PCM_HW_PARAM_PERIODS);
}

static int oct_close(struct snd_pcm_substream *s)
{
	return 0;
}

static int oct_prepare(struct snd_pcm_substream *s)
{
	struct oct_pcm *o = snd_pcm_substream_chip(s);

	o->pos[s->stream] = 0;
	memset(s->runtime->dma_area, 0, snd_pcm_lib_buffer_bytes(s));
	return o->ops->prepare(o->ctx, s->stream);
}

static int oct_trigger(struct snd_pcm_substream *s, int cmd)
{
	struct oct_pcm *o = snd_pcm_substream_chip(s);
	int dir = s->stream, rc;

	if (cmd == SNDRV_PCM_TRIGGER_STOP) {
		WRITE_ONCE(o->running[dir], false);
		return o->ops->trigger(o->ctx, dir, false);
	}
	if (cmd != SNDRV_PCM_TRIGGER_START)
		return -EINVAL;
	if (!o->ops->ready(o->ctx, dir))
		return -EACCES;
	rc = o->ops->trigger(o->ctx, dir, true);
	WRITE_ONCE(o->running[dir], !rc);
	return rc;
}

static int oct_sync(struct snd_pcm_substream *s)
{
	struct oct_pcm *o = snd_pcm_substream_chip(s);
	int rc = o->ops->sync_stop(o->ctx, s->stream);

	if (s->stream == REC) {
		o->pending = 0;
		memzero_explicit(o->tail, sizeof(o->tail));
	}
	if (s->stream == REC && s->runtime->dma_area)
		memzero_explicit(s->runtime->dma_area, snd_pcm_lib_buffer_bytes(s));
	return rc;
}

static snd_pcm_uframes_t oct_pointer(struct snd_pcm_substream *s)
{
	struct oct_pcm *o = snd_pcm_substream_chip(s);

	return o->pos[s->stream];
}

static const struct snd_pcm_ops pcm_ops = {
	.open = oct_open, .close = oct_close, .prepare = oct_prepare,
	.trigger = oct_trigger, .pointer = oct_pointer, .sync_stop = oct_sync,
};

static int new_pcm(struct snd_card *card, struct oct_pcm *o, void *ctx,
		const struct oct_pcm_ops *ops, unsigned int device, bool capture)
{
	int rc;

	if (!o || !ops || !ops->prepare || !ops->trigger || !ops->sync_stop || !ops->ready)
		return -EINVAL;
	*o = (struct oct_pcm){ .ctx = ctx, .ops = ops };
	rc = snd_pcm_new(card, "OCTAVE", device, 1, capture, &o->pcm);
	if (rc < 0)
		return rc;
	o->pcm->private_data = o;
	strscpy(o->pcm->name, capture ? "OCTAVE HDMIO and v209" : "OCTAVE HDMIO");
	snd_pcm_set_ops(o->pcm, PLAY, &pcm_ops);
	if (capture)
		snd_pcm_set_ops(o->pcm, REC, &pcm_ops);
	return snd_pcm_set_managed_buffer_all(o->pcm, SNDRV_DMA_TYPE_VMALLOC,
					      NULL, 0, IN_PERIOD * 32);
}

int oct_playback_new(struct snd_card *card, struct oct_pcm *o, void *ctx,
                     const struct oct_pcm_ops *ops, unsigned int device)
{
	return new_pcm(card, o, ctx, ops, device, false);
}

int oct_pcm_new(struct snd_card *card, struct oct_pcm *o, void *ctx,
                const struct oct_pcm_ops *ops, unsigned int device)
{
	return new_pcm(card, o, ctx, ops, device, true);
}

/* Only worker-owned copies cross the hardware boundary. The ALSA cursor
 * advances by frames accepted, never by elapsed wall time. */
static int transfer(struct oct_pcm *o, int dir, u8 *out, const u8 *in, unsigned int frames)
{
	struct snd_pcm_substream *s = o->pcm->streams[dir].substream;
	struct snd_pcm_runtime *r;
	unsigned long flags;
	unsigned int pos, first;
	int rc = -ESHUTDOWN;

	snd_pcm_stream_lock_irqsave(s, flags);
	r = s->runtime;
	if (!o->running[dir] || !r || !snd_pcm_running(s))
		goto unlock;
	rc = -EPIPE;
	if (!frames || !o->ops->ready(o->ctx, dir))
		goto unlock;
	pos = o->pos[dir];
	if (dir == REC) {
		if (snd_pcm_capture_hw_avail(r) < (snd_pcm_sframes_t)frames)
			goto unlock;
		first = min_t(unsigned int, frames, r->buffer_size - pos);
		memcpy(r->dma_area + pos * OCT_STRIDE, in, first * OCT_STRIDE);
		memcpy(r->dma_area, in + first * OCT_STRIDE, (frames - first) * OCT_STRIDE);
	} else {
		if (snd_pcm_playback_hw_avail(r) < (snd_pcm_sframes_t)frames)
			goto unlock;
		memcpy(out, r->dma_area + pos * 24, OUT_BYTES);
		for (unsigned int i = 20; i < OUT_BYTES; i += 24)
			if (out[i] || out[i + 1] || out[i + 2] || out[i + 3])
				goto unlock;
		/* Playback-only bring-up: disconnected woofer, reject rather
		 * than silently dropping a misrouted channel. */
		if (!o->pcm->streams[REC].substream_count)
			for (unsigned int i = 0; i < OUT_BYTES; i += 24)
				if (out[i] || out[i + 1] || out[i + 2] || out[i + 3])
					goto unlock;
	}
	o->pos[dir] = (pos + frames) % r->buffer_size;
	snd_pcm_period_elapsed_under_stream_lock(s);
	rc = 0;
unlock:
	snd_pcm_stream_unlock_irqrestore(s, flags);
	if (rc == -EPIPE)
		snd_pcm_stop_xrun(s);
	return rc;
}

int oct_pcm_output(struct oct_pcm *o, void *period, size_t bytes)
{
	int rc;

	if (!period || bytes != OUT_BYTES)
		return -EINVAL;
	rc = transfer(o, PLAY, period, NULL, OUT_FRAMES);
	if (rc)
		memzero_explicit(period, bytes);
	return rc;
}

int oct_pcm_input(struct oct_pcm *o, const u8 *packet, size_t bytes)
{
	struct oct_packet_info info;
	enum oct_packet_result result = oct_packet(packet, bytes, &info);

	if (!READ_ONCE(o->running[REC]))
		return -ESHUTDOWN;
	if (!o->ops->ready(o->ctx, REC))
		return transfer(o, REC, NULL, NULL, 0);
	if (result == OCT_IDLE && packet[26] == 209 && !packet[24])
		return -EAGAIN;
	if (result != OCT_OK || info.revision != 209)
		return transfer(o, REC, NULL, NULL, 0);
	/* A single serialized producer owns the tail until sync_stop joins it. */
	packet += OCT_STRIDE;
	while (info.frames) {
		unsigned int take = min(info.frames, 160U - o->pending);
		int rc;

		memcpy(o->tail + o->pending * OCT_STRIDE, packet, take * OCT_STRIDE);
		o->pending += take;
		info.frames -= take;
		packet += take * OCT_STRIDE;
		if (o->pending < 160)
			break;
		rc = transfer(o, REC, NULL, o->tail, 160);
		o->pending = 0;
		memzero_explicit(o->tail, sizeof(o->tail));
		if (rc)
			return rc;
	}
	return 0;
}