/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OCTAVE_V209_WAKE_H
#define OCTAVE_V209_WAKE_H
#include "octave_v209.h"
#include "voice_dsp.h"
#include "voice_aec.h"

/* One verified microphone, no implicit Radar mapping. Owner serializes calls,
 * confirms 16 kHz/top-bit alignment and invalidates generation on any gap.
 * Permit and delivery callbacks return exactly 1 on success. Delivery must
 * check the privacy generation atomically with accepting a complete block.
 */
struct oct_wake {
    struct le_voice_calibration cal;
    unsigned lane, used, generation;
    int16_t block[LE_VOICE_AEC_FRAME_SAMPLES];
};
_Static_assert(LE_VOICE_AEC_RATE == 16000 && LE_VOICE_AEC_FRAME_SAMPLES == 160 &&
               LE_VOICE_RAW_FRAME_BYTES == OCT_STRIDE, "voice ABI changed");

static inline int oct_wake_stop(struct oct_wake *s)
{
    volatile unsigned char *p = (volatile unsigned char *)s;
    for (size_t i = 0; i < sizeof(*s); ++i)
        p[i] = 0;
    return -1;
}

static inline int oct_wake_start(struct oct_wake *s, unsigned rate, unsigned lane,
                                 unsigned q14, unsigned generation)
{
    int gains[LE_VOICE_LOGICAL_CHANNELS] = {0};
    oct_wake_stop(s);
    if (rate != LE_VOICE_AEC_RATE || lane >= 9 || !q14 || q14 > UINT16_MAX || !generation)
        return -1;
    gains[0] = q14;
    le_voice_calibration_init(&s->cal, gains, NULL, LE_VOICE_CALIBRATION_DIRECT_Q14);
    s->lane = lane;
    s->generation = generation;
    return 0;
}

static inline int oct_wake_push(struct oct_wake *s, const unsigned char *packet,
                                size_t bytes, void *arg, int (*permit)(void *, unsigned),
                                int (*deliver)(void *, unsigned, const int16_t *))
{
    struct oct_packet_info info;
    if (!s->generation || !permit || !deliver || permit(arg, s->generation) != 1 ||
        oct_packet(packet, bytes, &info) != OCT_OK || info.revision != 209)
        return oct_wake_stop(s);
    for (unsigned i = 0; i < info.frames; ++i) {
        uint8_t row[OCT_STRIDE] = {0};
        int16_t logical[LE_VOICE_LOGICAL_CHANNELS];
        memcpy(row, packet + (i + 1) * OCT_STRIDE + s->lane * 3, 3);
        le_voice_decode_calibrated(row, &s->cal, logical);
        s->block[s->used++] = logical[0];
        if (s->used == LE_VOICE_AEC_FRAME_SAMPLES) {
            if (permit(arg, s->generation) != 1 || deliver(arg, s->generation, s->block) != 1)
                return oct_wake_stop(s);
            memset(s->block, 0, sizeof(s->block));
            s->used = 0;
        }
    }
    return permit(arg, s->generation) == 1 ? 0 : oct_wake_stop(s);
}
#endif
