# OCTAVE duplex PCM

`octave_pcm.c` is an ALSA front end, not a card auto-probe. The board owner
must supply real operations and register the card only when the selected transports
are available. Use `oct_playback_new` for playback alone; it exposes no capture node. No fixture belongs in the physical build. Do not attach this
to the control-only codec as a stand-in for those transports.

* Playback is six interleaved S32_LE words at 48 kHz, 128 frames per period.
  The caller must supply protected, pre-rendered driver data, not surround
  content. Slot six must be zero. Successful copies represent consumption by
  the transport, not a measured converter clock. Never submit a period after
  error. The owner must mute before stopping, fence DMA before reuse, and
  separately enforce output limits. This file never touches amplifier controls.
* Capture is nine packed S24_3LE words at 16 kHz. Pass complete v209 packets
  from one serialized worker. The status header and unused tail never enter
  ALSA. Partial 160-frame periods are retained until complete and cleared on
  synchronized stop. Polling idle returns -EAGAIN; the owner must enforce a
  deadline and stop on lost continuity. The board must confirm the real rate
  and channel map; these are not nine verified physical microphones.
* Hardware prepare cannot start asynchronous traffic. Only schedule work on
  successful start; ready must be atomic and false on loss of authorization.
  Stop cancels further scheduling, sync_stop joins all pending work before
  reuse, and removal must disconnect and quiesce workers before freeing ALSA.
  On a fault discard downstream queues as well. No clock enabling, device
  transfers, power sequencing or pin driving is provided by this layer.

## One-slot diagnostics

`cc -O2 octave-tone.c -o octave-tone` builds a raw stream generator. It accepts
`tweeter`, `right`, `top`, or `left` only. These are stock software indices,
not a verified wiring diagram. All use the same 4 kHz burst with fades and a
1/256 full-scale peak. No low-frequency tone, woofer or padding signal is
provided. Run `python3 check_tone.py` for an isolated aplay file/null test.
Do not downmix, normalize, or send to the default device. This tool neither
sets analog gain nor authorizes amplifier activation.

The QEMU-only second device tests a playback-only open, write and ALSA drain
for each burst. Its worker checks all 32 bits of every word. This is not a
hardware DMA drain indication. The separate 3072-byte pinned ring test still
covers the old S16 diagnostic, not a 6144-byte I2S64 DMA transfer.

## Isolated test

`ZIG=/path/to/zig bash virt_check.sh /path/to/disposable-build` expects a
prepared ARM64 Linux build with `src`, `out`, `tools` and `qemu` directories,
PL011 console, ALSA PCM, no built-in initramfs, localversion
`-octave-pcm-test-only` and `console=ttyAMA0 rdinit=/init panic=1`. It edits
only that disposable kernel tree and boots `Image` on QEMU virt with no disk,
network or external audio device. The fixture deliberately connects the two
streams at synthetic timing, not real time. The PID 1 client checks both
format constraints, ordered tags and repeated capture ring wraps through
ALSA read/write, playback slot rejection, capture overrun and close/reopen.
The fixture tests neither acoustic playback nor microphone sensitivity.