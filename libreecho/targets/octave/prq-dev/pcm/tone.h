/* SPDX-License-Identifier: GPL-2.0-only */
/* Fixed diagnostic burst: 48 kHz, 4 kHz, peak 128/32768, 256-frame fades.
 * Software slots only. Not a substitute for board-level speaker protection. */
#define TONE_FRAMES (20U * 128U)
static inline int tone_word(unsigned int slot, unsigned int frame, unsigned int lane)
{
	static const int wave[] = {0,64,111,128,111,64,0,-64,-111,-128,-111,-64};
	unsigned int ramp;

	if (slot < 1 || slot > 4 || slot != lane || frame >= TONE_FRAMES)
		return 0;
	ramp = frame < TONE_FRAMES / 2 ? frame : TONE_FRAMES - 1 - frame;
	if (ramp > 256)
		ramp = 256;
	return wave[frame % 12] * (int)ramp * 256;
}
