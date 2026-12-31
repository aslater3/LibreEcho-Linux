/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_V209_PCM_H
#define OCTAVE_V209_PCM_H
#include "octave_v209.h"

/* Input is one completed SPI transfer, not the optional ALSA status stream.
 * Caller must gate capture independently. No lane-role or rate assumptions.
 */
struct oct_pcm_stats {
	unsigned int frames;
	unsigned int peak[9], clips[9];
	long long sum[9];
	unsigned long long energy[9];
};

static inline int oct_pcm_summary(const unsigned char *packet, size_t length,
				  struct oct_pcm_stats *stats)
{
	struct oct_packet_info info;
	unsigned int frame, lane;

	if (!stats)
		return -1;
	memset(stats, 0, sizeof(*stats));
	if (oct_packet(packet, length, &info) != OCT_OK || info.revision != 209)
		return -1;
	for (frame = 0; frame < info.frames; frame++) {
		const unsigned char *row = packet + (frame + 1) * OCT_STRIDE;

		for (lane = 0; lane < 9; lane++) {
			const unsigned char *p = row + lane * 3;
			int raw = p[0] | (p[1] << 8) | (p[2] << 16);
			int sample = (raw ^ 0x800000) - 0x800000;
			unsigned int mag = sample < 0 ? -sample : sample;

			stats->sum[lane] += sample;
			stats->energy[lane] += (unsigned long long)mag * mag;
			if (mag > stats->peak[lane])
				stats->peak[lane] = mag;
			if (sample == -8388608 || sample == 8388607)
				stats->clips[lane]++;
		}
	}
	stats->frames = info.frames;
	return 0;
}
#endif
