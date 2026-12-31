# OCTAVE PRQ persistent development overlay

This is an alternative to the adjacent read-only sandbox, not a patch on top
of that sandbox. Apply `prq.patch` only to a disposable export of this Linux
branch, then copy `octave-cs42526.c` into `sound/drivers/`. Never apply to a
shared source tree. This board-specific build changes the MMC policy globally.
Use the parent `wifi.dtsi` and `octave-keys.dtsi` beside this directory's
`octave.dts` and `audio.dtsi`. Run configure.sh after mt8167_arm64_defconfig
from a directory containing src/, out/ and a private root.cpio, then run
olddefconfig and build Image.gz. Do not enable ALSA loopback on the board.

The v13 changes expose raw ADC counts, read-only off-state woofer warning
inputs and a powered-down codec guard. No playback, amp power, dynamic
voltage changes or thermal trip policy. The write window applies only to
normal writes wholly within the verified PRQ filesystem sectors
[6966272,15273560) and cache flushes; this is not a generic installer.
The machine must match the original geometry and volume gate. No firmware,
calibration, user volume or boot binaries are supplied here.

## Dormant PRQ radio reset worker (offline only)

`radio-reset.c` has no trigger, Kbuild integration, pin acquisition or board
provider. The worker, not a listener FD, owns assertion through release. It
only requests low then input, never high. After verified assertion it requests
100 ms sleep. The 5 ms setup and 110 ms total checks are lab rejection
thresholds, not stock timing specifications or hard scheduling guarantees.
An assertion error still requires cleanup. Up to three input attempts are
allowed; unverified release returns `-EUCLEAN` and requires recovery. A
failed attempt stays failed even when a later cleanup succeeds.

Before any hardware integration, independently review the actual reset net,
external bias and release behavior. Require an exclusive controller/line check,
a non-sleeping or bounded pad readback provider, stable SWCLK and a safe
recovery plan. No callback may drive SWCLK. A future owner must serialize
arming, keep work and descriptors alive across listener exit, prevent suspend
and removal while pending, flush rather than cancel work and retain ownership
on unconfirmed release. This code cannot recover a stalled kernel or guarantee
an electrical pulse. It is not authorization to reset the radio.

Run `OCTAVE_KERNEL_OUT=/path/to/out OCTAVE_TOOLS=/path/to/tools python3 -B
check_radio_reset.py` for sanitized mock tests and isolated ARM64 compilation.
