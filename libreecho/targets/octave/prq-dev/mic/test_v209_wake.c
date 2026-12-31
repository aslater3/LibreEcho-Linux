// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include "v209_wake.h"
#ifdef NDEBUG
#error assertions required
#endif
static unsigned char packet[OCT_PACKET];
static unsigned checks, deny, blocks, fail;
static int permit(void *arg, unsigned generation)
{
    assert(!arg && generation == 7);
    return ++checks == deny ? -1 : 1;
}
static int deliver(void *arg, unsigned generation, const int16_t *pcm)
{
    assert(!arg && generation == 7);
    if (fail) return 0;
    for (int i = 0; i < 160; i++)
        assert(pcm[i] == (int)blocks * 160 + i - 320);
    blocks++;
    return 1;
}
static void fill(unsigned lane, unsigned start, unsigned n)
{
    memset(packet, 0x55, sizeof(packet));
    packet[19] = n & 255;
    packet[20] = n >> 8;
    packet[24] = packet[25] = 0;
    packet[26] = 209;
    for (unsigned i = 0; i < n; i++) {
        unsigned value = 2 * (start + i - 320);
        unsigned char *p = packet + (i+1)*27 + lane*3;
        p[1] = value;
        p[2] = value >> 8;
    }
}
int main(void)
{
    struct oct_wake s;
    unsigned char zero[sizeof(s)] = {0};
    assert(oct_wake_start(&s, 48000, 0, 8192, 7));
    assert(oct_wake_start(&s, 16000, 9, 8192, 7));
    assert(oct_wake_start(&s, 16000, 0, 0, 7));
    for (unsigned lane = 0; lane < 9; lane++) {
        for (unsigned split = 128; split <= 512; split++) {
            blocks = 0;
            assert(!oct_wake_start(&s, 16000, lane, 8192, 7));
            fill(lane, 0, split);
            assert(!oct_wake_push(&s, packet, sizeof(packet), NULL, permit, deliver));
            fill(lane, split, 640-split);
            assert(!oct_wake_push(&s, packet, sizeof(packet), NULL, permit, deliver));
            assert(blocks == 4 && !s.used);
        }
    }
    for (unsigned fault = 0; fault < 6; fault++) {
        blocks = checks = deny = fail = 0;
        assert(!oct_wake_start(&s, 16000, 8, 8192, 7));
        fill(8, 0, 159);
        assert(!oct_wake_push(&s, packet, sizeof(packet), NULL, permit, deliver));
        fill(8, 159, 1);
        if (fault < 2) deny = checks + 1 + fault;
        if (fault == 2) fail = 1;
        if (fault == 3) packet[25] = 1;
        if (fault == 4) packet[24] = 1;
        if (fault == 5) packet[26] = 210;
        assert(oct_wake_push(&s, packet, sizeof(packet), NULL, permit, deliver));
        assert(!blocks && !memcmp(&s, zero, sizeof(s)));
        assert(oct_wake_push(&s, packet, sizeof(packet), NULL, permit, deliver));
    }
    puts("PASS wake mono: nine lane choices, all two-packet splits of 640 frames, veto and reset");
}
