/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_V209_H
#define OCTAVE_V209_H
#ifdef __KERNEL__
#include <linux/string.h>
#else
#include <string.h>
#endif

#define OCT_FW_BYTES 104177U
#define OCT_FW_TRANSFER 105472U
#define OCT_STRIDE 27U
#define OCT_MAX_FRAMES 512U
#define OCT_PACKET (OCT_STRIDE * (1U + OCT_MAX_FRAMES))

/* Caller must verify firmware identity first. Never read beyond the blob. */
static inline int oct_pad_fw(unsigned char *dst, size_t capacity,
                             const unsigned char *src, size_t bytes)
{
    if (!dst || !src || capacity < OCT_FW_TRANSFER || bytes != OCT_FW_BYTES)
        return -1;
    memcpy(dst, src, bytes);
    memset(dst + bytes, 0, OCT_FW_TRANSFER - bytes);
    return 0;
}

struct oct_packet_info {
    unsigned int ticks, frames, bytes;
    unsigned char mode, dac_off, adc_off, revision;
};

enum oct_packet_result {
    OCT_OK, OCT_BAD_SIZE, OCT_BAD_REV, OCT_OVERRUN, OCT_BAD_COUNT,
    OCT_IDLE, OCT_ADC_OFF
};

/* Metadata only. A valid packet does not assert privacy or permit capture. */
static inline enum oct_packet_result oct_packet(const unsigned char *p, size_t n,
                                                struct oct_packet_info *out)
{
    unsigned int count;

    if (!out)
        return OCT_BAD_SIZE;
    memset(out, 0, sizeof(*out));
    if (!p || n != OCT_PACKET)
        return OCT_BAD_SIZE;
    if (p[26] < 30 || p[26] > 251)
        return OCT_BAD_REV;
    if (p[25])
        return OCT_OVERRUN;
    count = p[19] | ((unsigned int)p[20] << 8);
    if (count > OCT_MAX_FRAMES)
        return OCT_BAD_COUNT;
    if (!count)
        return OCT_IDLE;
    if (p[24])
        return OCT_ADC_OFF;
    out->ticks = p[15] | ((unsigned int)p[16] << 8) |
                 ((unsigned int)p[17] << 16) | ((unsigned int)p[18] << 24);
    out->frames = count;
    out->bytes = count * OCT_STRIDE;
    out->mode = p[22];
    out->dac_off = p[23];
    out->adc_off = p[24];
    out->revision = p[26];
    return OCT_OK;
}
#endif
