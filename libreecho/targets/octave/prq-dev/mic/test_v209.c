// SPDX-License-Identifier: GPL-2.0-only
// Synthetic data only. No device nodes, firmware inputs or raw sample output.
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "octave_v209.h"

static unsigned char fake[104177], tx[105473], packet[13851];
static struct oct_packet_info info;

static void reject(size_t n, enum oct_packet_result expected)
{
    memset(&info, 0xff, sizeof(info));
    assert(oct_packet(packet, n, &info) == expected);
    assert(!info.bytes && !info.frames && !info.ticks && !info.revision);
}

int main(void)
{
    unsigned int i;

    memset(fake, 0xa5, sizeof(fake));
    memset(tx, 0x55, sizeof(tx));
    assert(oct_pad_fw(tx, 105471, fake, sizeof(fake)) != 0);
    assert(oct_pad_fw(tx, sizeof(tx), fake, sizeof(fake)-1) != 0);
    assert(tx[0] == 0x55);
    assert(!oct_pad_fw(tx, 105472, fake, sizeof(fake)));
    assert(!memcmp(tx, fake, sizeof(fake)) && tx[105472] == 0x55);
    for (i = sizeof(fake); i < 105472; i++)
        assert(!tx[i]);
    for (i = 0; i < sizeof(packet); i++)
        reject(i, OCT_BAD_SIZE);
    reject(sizeof(packet)+1, OCT_BAD_SIZE);
    packet[15] = 0x78; packet[16] = 0x56; packet[17] = 0x34; packet[18] = 0xf2;
    packet[19] = 1; packet[22] = 0x81; packet[23] = 1;
    for (i = 0; i < 256; i++) {
        packet[26] = i;
        if (i < 30 || i > 251)
            reject(sizeof(packet), OCT_BAD_REV);
        else
            assert(oct_packet(packet, sizeof(packet), &info) == OCT_OK);
    }
    packet[26] = 209;
    for (i = 0; i <= 65535; i++) {
        packet[19] = i & 255; packet[20] = i >> 8;
        if (!i || i > 512) {
            reject(sizeof(packet), i ? OCT_BAD_COUNT : OCT_IDLE);
            continue;
        }
        assert(oct_packet(packet, sizeof(packet), &info) == OCT_OK);
        assert(info.frames == i && info.bytes == 27*i && info.bytes+27 <= sizeof(packet));
        assert(info.ticks == 0xf2345678 && info.mode == 0x81 && info.dac_off == 1);
    }
    packet[19] = 0; packet[20] = 2;
    packet[25] = 1; reject(sizeof(packet), OCT_OVERRUN);
    packet[25] = 0; packet[24] = 1; reject(sizeof(packet), OCT_ADC_OFF);
    puts("PASS synthetic v209: firmware padding, all lengths below 13851, 256 revisions, 65536 counts, overrun and inactive ADC");
    return 0;
}
