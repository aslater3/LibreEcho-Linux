# OCTAVE PRQ microphone boundary — development diagnostics

Status: **FPGA identification verified; microphone capture unproven.** No
recordings or proprietary assets are included. The earlier offline findings
below describe the initial analysis, not a production capture driver.

## Physical PRQ observations (ID12)

With the 12 MHz request and manual configuration CS, the one-shot test saw
CDONE and revision 209, then asserted reset. Five SPI transactions completed
without controller errors. The requested frequency is not a scope measurement.

`adc_idle.c --idle` (compile as a standalone program) checks the PRQ board,
kernel, controller path and mute guard. Run only with exclusive access and no
other ADC clients. It checks GPIO metadata and the PRQ pad snapshot. It targets only
I2C0 0x4c/0x4d with register-pointer plus single-byte reads, never changes the
page or requests a GPIO, and returns nonzero for incomplete reads. Do not use
I2C1 0x4c: it belongs to the speaker codec.

Both page-select reads returned ENXIO with the FPGA reset. This does not prove
missing converters. Stock board15.dts lines 1816–1834 and 2677–2684 tie both
converters to one active-high GPIO2 supply with a 10000 us startup delay.
Linux reported GPIO2 as unclaimed output, GPIO87 as unclaimed input, and GPIO14
owned by the mute key. Key state is not the privacy latch. Establish the actual
GPIO2 level and privacy status before any separately reviewed power test.

The idle reader vetoes bus access unless GPIO2 and GPIO15 are GPIO outputs
latched and sampled high, and GPIO87 is a GPIO input sampled high with its
observed low latch. A low latch on an input is not the input level. Missing,
malformed or unexpected snapshots fail closed. Recheck before each transfer;
abort the pair on first error. This is not continuous privacy enforcement:
state may change between the check and ioctl. Never power or capture based
on this snapshot. `test_adc_idle.c` substitutes the bus open and pad source;
pass a saved blocked pad snapshot to replay without accessing a device.

## Source-grounded hardware map

Reviewed base: `52300e0a1df6f5184ce891d5337109cc27634d0e`, branch
`feature/octave-v14-audio`.

Stock input: `~/evidence/libreecho/octave-kernel-survey/board15.dts`:

* Lines 1893–1917: SPI controller 0x1100c000, child CS0,
  `amzn-mtk,spi-audio-pltfm`, maximum clock 100 MHz (a ceiling, not proof of
  operational capture clock), GPIO18 flags=0 and FPGA CDONE GPIO99 flags=0.
* Lines 999–1045: SPI pinmux GPIO48–51 function 1; pre-download and CS-state
  sequences are distinct. Do not collapse them to a normal SPI transfer.
* Lines 2916–2920: privacy state GPIO87 active-low and enable GPIO15 active-low.
  These are hardware facts, NOT permission to change GPIO15 or bypass privacy.
* Lines 2922–2943: `mediatek,mt8516-soc-octave-card`, capture-config=3;
  `tdm-mic-off` puts GPIO100–103 into GPIO inputs (lines 1070–1078).
  capture-config=3 does not by itself establish channels, PCM alignment or rate.

Lidar's `arch/arm64/boot/dts/mediatek/libreecho-lidar-audio.dtsi` and
`sound/soc/mediatek/mt8516/mt8516-amazon-lidar.c:319–367` instead describe four
TLV320ADC3101 devices, shared reset GPIO2, DSP_B, eight 32-bit slots and S32_LE.
**Do not copy that capture topology into OCTAVE.**

The repository's existing MT8163 SPI implementation matches the stock generic
compatible but requests `i2s_to_spi_v34.bin` unconditionally
(`sound/soc/mediatek/mt8163-amzn-spi/amzn-mt-spi-pcm.h:8`). Its firmware loading,
clock pinctrl and framing are Radar-derived, not proven OCTAVE-compatible.
No such firmware or recovered tail data is copied here.

## Overlay scope

`octave-mic-quarantine.dtso` is a fail-closed overlay for the **stock board15
path only**. It disables the SPI audio child while retaining all base resources.
It deliberately does not instantiate the Radar loader or Lidar card. It is not
an activation overlay for the modern PRQ dev DTS, whose SPI path has not been
established here. An overlay compiler pass proves syntax only, not compatibility,
privacy enforcement, schema validation, driver probe, or useful audio.

Before enabling a real port, establish a board-specific permitted firmware
source, exact reset/CDONE/CS sequence, clock owner/lifetime, SPI wire framing,
physical/status/reference lane map, PCM contract, and privacy-state enforcement
in open/start/ongoing capture plus fail-closed error/teardown. Do not infer those
from the matching generic compatible. This requires additional source evidence;
no fabricated working driver or firmware substitute is supplied.

## Aggregate utility

`mic_stats.c` is independently authored offline code, not an ALSA/SPI driver.
It accepts decoded interleaved PCM on stdin and emits one JSON aggregate report:
per-lane normalized mean/RMS/peak and clipping counts, with frame count. It opens
no files/devices, writes no raw samples, disables core dumps, and has no network,
ASR, waveform, FFT or per-window output. Lane identities remain unknown; energy
is not a microphone or privacy verdict. Aggregates are not differential privacy
and repeated externally driven runs can reveal activity; do not expose this as
an unattended endpoint.

Arguments: `CHANNELS FRAMES {s16le|s24le|s32le}`. Bounds are 1–16 channels and
1024–480000 frames. S24 means packed signed 24-bit little endian; an unknown
FPGA transport must be decoded and its valid-bit alignment established first.
No sample-rate assumption or channel mapping is baked in. Short input fails with
no JSON. It consumes exactly the requested frame bound; extra bytes are ignored.
Blocking stdin is not wall-time bounded; use an external timeout if the offline
producer might stall. Do not connect it to a live capture without separate consent.

Append `--lane-check` to select schema 2. `ac_rms_fs` is normalized RMS
with each lane's own DC mean removed (not a frequency filter). Bit j of
`duplicate_mask` means lane j matched this lane byte-for-byte throughout
all requested frames, excluding itself. Shared silence also matches. A stuck
nonzero word can have high ordinary RMS but zero AC RMS. Neither variation
nor uniqueness proves a physical microphone. Default schema 1 is unchanged.

## Reproduce the offline gate

Run `make -f Makefile -C libreecho/targets/octave/prq-dev/mic test` from the
kernel root. No live input or stored PCM fixture is needed. All test samples
exist only in subprocess memory. Set `DTC` to the supplied toolchain's dtc to
build the overlay using `make ... overlay`.

For the AArch64 test use Zig's musl sysroot, not the kernel-only compiler:
`zig cc -target aarch64-linux-musl -O2 -static -s mic_stats.c -o "$TMPDIR/mic-stats"`
then `QEMU_USER=qemu-aarch64 python3 -B test_mic_stats.py "$TMPDIR/mic-stats"`.
Unset QEMU_USER for native builds. Both suites use synthetic inputs only.
PRQ also declares two enabled ADC5140s at I2C0 0x4c and 0x4d with a shared
GPIO2 reset rail. The 0x4c codec on I2C2 is a different device. The stock selection is now resolved below.

## Stock PRQ capture selection (static, not live)

`board15.dts` sets `amzn,capture-config = <3>`. In the pinned boot_b
uncompressed ARM64 Image, `octave_dev_probe` reads that property at
0x5b0be0–0x5b0bf0, finds the `TDM Capture` placeholder, then copies
168 bytes from 0x822180 + (config - 1) * 168 at 0x5b0c88–0x5b0cac.
Entry 2 uses TDM_IN; entry 3 (0x8222d0) names amzn-mt-spi-pcm as both
CPU DAI and platform. Both use ADC5140 A/B at 0xb3f720. The placeholder
name does not identify the selected transport. The firmware request name
at 0x99e91e matches the built-in firmware descriptor at 0x9c0b78.

Run `python3 -B check_stock_capture.py /path/to/private/mmcblk0.img`.
`stock_capture.py --emmc /path/to/private/mmcblk0.img` verifies without
exporting; `--private-dir` opts into private local staging. Never commit
or distribute this blob. The 104177-byte v209 payload exceeds the MT8163
v34 driver's 40960-byte bound. Do not substitute the v34 driver or just
raise its buffer limit. Verify SPI sequencing, revision and packet layout,
privacy state and clock ownership before live use. No FPGA upload here.

## Dormant supply-only trial

`adc_supply.c` is not in Kbuild and has no board binding or trigger. It models
one shared, initially off, exclusively owned fixed rail on PRQ I2C0. It takes
one enable reference, not one per ADC. Provider startup delay, short locked
wait and longer unlocked wait are distinct. Upper timing limits are lab
rejection criteria, not hard deadlines or measured rail timing. No transfer,
converter configuration, FPGA upload or capture is performed.

A future owner must verify the physical adapter and fixed-regulator topology
(including no recursive bus dependency), retain resources across cancellation,
and independently establish continuous privacy enforcement. Guard callbacks
are checkpoints only. GPIO87 did not track lamp changes; no safe provider is
available yet. Never infer an inactive rail from regulator bookkeeping alone.
On failed enable do not drop an unowned reference. On disable failure or
unverified shutdown retain ownership for recovery, never retry the trial.

`make test` runs the mock lifecycle. Set `OCTAVE_KERNEL_OUT` and `OCTAVE_TOOLS`
to prepared kernel and tool roots then run `python3 -B check_adc_supply.py`
for sanitizer and isolated ARM64 object checks.

## PRQ ADC supply ordering (offline)

`python3 -B check_stock_adc.py /private/mmcblk0.img` uses Unicorn 2.1.4
and the same pinned stock backup. The I2C probe at Image offset 0x5a00ec
looks up `reset-adc-regulator`, locks the adapter, calls regulator enable,
requests 1000–1100 us, unlocks, then requests 10000–11000 us before reading
`adc-num` and selecting the codec DAI. The DT startup delay belongs to the
regulator provider; the two driver waits are separate. Neither elapsed time
nor physical supply transitions are measured. Shared regulator references
need not produce a second GPIO edge.

With a failed lookup, selection and registration are still attempted. A
failed enable unlocks but skips `adc-num`: the zero-initialized object selects
A even on the B trial. Registration is mocked successful, not evidence of a
responsive ADC. Do not copy these failure paths. Require valid supply, privacy,
unique converter identity and readback before accepting either device. No
physical GPIO, privacy, I2C or capture operations occur in this test.

## PRQ privacy readback (offline)

Run `python3 -B check_stock_privacy.py /private/mmcblk0.img` with Unicorn
2.1.4. The pinned stock kernel and MT8167 port have the same 46 input-enable
rows; both skip GPIO74–99. This does not prove GPIO87 is electrically valid.
The stock `state` show path uses the active-low flag: raw low reports 1 and
raw high reports 0. A simulated negative GPIO read also reports 0 because
this path tests nonzero. Do not copy that behavior: a failed read is unknown
and must block capture. No physical read error was established.

The modeled stock probe runs from Image offset 0x497350 to sysfs creation
at 0x49764c with the PRQ DT values supplied by mocks. It requests GPIO87 as
input then GPIO15 as output initially high (inactive). A busy state or enable
line takes the error path. No GPIO2 supply request occurs in this segment.
The observed pad directions and GPIO15 level already match these requests.
The model does not execute pin-controller callbacks, establish electrical
levels or cover other drivers. The stock attribute is named `state`; do not
assume the presence of a `privacy_state` interface on this board.

The PRQ lamp-on and lamp-off snapshots both showed GPIO87 low and GPIO2
low. Do not infer privacy release from a lamp or use the separate GPIO119
high-Z pinctrl group as a substitute for the state signal. No capture,
state change or GPIO request is performed by the verifier.

## SPI capture transport versus microphone identity

Run `python3 -B check_stock_pcm.py /private/mmcblk0.img` with Unicorn 2.1.4.
The pinned SPI PCM open callback (0x5a7330, not the stereo callback at
0x5a6be0) selects nine packed S24_3LE channels, matching the SPI Capture DAI.
The hardware mask permits 16/48/96 kHz, not the additional 8 kHz in the
constraint list. No actual rate, useful bit depth, lane role or electrical
activity is established. At the 12 MHz identification ceiling even ideal full
packets at 96 kHz would exceed capacity (20,776,500 bit/s). Do not infer a
streaming clock from successful configuration.

`v209_pcm.h` reduces a complete SPI packet to internal per-lane statistics.
It excludes the status prefix and padding, requires revision 209, and clears
results on invalid input. Never expose packet-level statistics directly:
single-frame sums would disclose samples. No driver or user-facing interface
is attached. `make test` covers each payload length and signed extremes.

## SPI transfer contract (stock Image offsets, not live MMIO)

The stock helper at 0x5a7758 requests 8 bits and 100 MHz, not proof of
the measured clock. At 0x5a7c70 the transfer size is round_up(size,1024)
plus 1024, capped at 105472. `oct_pad_fw` copies only the 104177 verified
bytes and zeroes the tail rather than reading beyond the input. Padding
has not been tested electrically. CDONE polling at 0x5a7d04 is bounded;
a new implementation must fail closed on timeout. Revision read and worker
transfers at 0x5a7db8 and 0x5a8154 both request 13851 bytes. The worker
checks byte 26 (30 through 251, not a guarantee of 209), overrun at 25,
and LE16 count at 19 <= 512. At 0x5a8378 timestamp is LE32 at 15, and
the copy length is count times 27 with optional status prefix. Status
bytes 22/23/24 are mode/DAC-off/ADC-off per the overrun diagnostic.
Do not equate the inferred nine packed 24-bit words with the eight ADC
slots: channel roles and actual format still require independent evidence.

`test_v209.c` uses synthetic bytes only. Compile with `cc -O1 -Wall -Wextra
-Werror -fsanitize=address,undefined test_v209.c -o "$TMPDIR/test-v209"`
and run the result. The metadata parser does not enable capture, establish
privacy state, authenticate firmware, or accept a revision as proof of identity.
