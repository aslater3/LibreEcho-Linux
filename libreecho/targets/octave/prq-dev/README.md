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
