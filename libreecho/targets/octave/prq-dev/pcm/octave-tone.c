// SPDX-License-Identifier: GPL-2.0-only
/* Raw S32_LE; stdout only. Never select an audio device or touch a mixer. */
#include <stdio.h>
#include <string.h>
#include "tone.h"

int main(int argc, char **argv)
{
	static const char *const names[] = {"tweeter", "right", "top", "left"};
	unsigned int slot = 0;

	if (argc == 2)
		for (unsigned int i = 0; i < 4; i++)
			if (!strcmp(names[i], argv[1]))
				slot = i + 1;
	if (!slot) {
		fputs("usage: octave-tone tweeter|right|top|left > burst.raw\n", stderr);
		return 2;
	}
	for (unsigned int i = 0; i < TONE_FRAMES; i++) {
		for (unsigned int j = 0; j < 6; j++) {
			unsigned int word = tone_word(slot, i, j);

			for (unsigned int k = 0; k < 32; k += 8)
				if (putchar((word >> k) & 255) == EOF)
					return 1;
		}
	}
	return fflush(stdout) != 0;
}
