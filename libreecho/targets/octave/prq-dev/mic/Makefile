# SPDX-License-Identifier: MIT
CC ?= cc
DTC ?= dtc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Werror
.PHONY: all test overlay
all: mic_stats.host
mic_stats.host: mic_stats.c
	$(CC) $(CFLAGS) $< -lm -o $@
test: mic_stats.host
	env -u QEMU_USER python3 -B test_mic_stats.py ./mic_stats.host
	@set -e; t=$$(mktemp); trap 'rm -f "$$t"' EXIT; \
	  $(CC) $(CFLAGS) -D_GNU_SOURCE test_adc_idle.c -o "$$t"; "$$t"
	@set -e; t=$$(mktemp); trap 'rm -f "$$t"' EXIT; \
	  $(CC) $(CFLAGS) test_adc_supply.c -o "$$t"; "$$t"
	@set -e; t=$$(mktemp); trap 'rm -f "$$t"' EXIT; \
	  $(CC) $(CFLAGS) test_v209_pcm.c -o "$$t"; "$$t"
overlay: octave-mic-quarantine.dtbo
octave-mic-quarantine.dtbo: octave-mic-quarantine.dtso
	$(DTC) -I dts -O dtb -o $@ $<
