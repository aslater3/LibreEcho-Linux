# OCTAVE PRQ HDMIO diagnostic — DISABLED / OFFLINE ONLY

## Wire compatibility supersedes the S16 lab fixtures

The previous 32-Fs clock and inactive S16 register trials are **not** a
CS42526 I²S playback profile. Cirrus [DS585F3](https://statics.cirrus.com/pubs/proDatasheet/CS42526_F3.pdf)
Table 3 lists several ratios, but Figure 10 restricts single-speed I²S slave
to 48/64/128 Fs. Figure 11 permits 32 Fs for 16-bit left-justified data.
Do not silently change the interface mode. Sections 6.5–6.7 also distinguish
reset defaults from the intended external OMCK clock source.

`i2s64.c` is a passive preflight for one proposed mode-1 tuple. At 48 kHz
use 12.288 MHz OMCK, 3.072 MHz BCLK and two 32-bit slots per lane. The
MT8167 HDMI hw_params S32_LE format selector is 3, not S24_LE selector 1.
The silent 256-frame ring needs 6144 bytes. Do not reuse the old 3072-byte
allocator, cursor modulus, rate model, or DIV4B /8 path with this profile.
The existing activation refusal remains in force. Run `check.py` and
`stock_route.py` separately. The stock trace supplies width and format; it
does not establish a negotiated stock format or prove wiring, clock presence,
codec lock, DMA drain or audibility. No new hardware write is enabled here.

## Delivered state

This is a quarantined kernel diagnostic entry point and tested software contract,
**not an operational silicon DMA driver**. Hardware activation cannot currently
be proven safe. Module initialization always returns `-EPERM`, before platform
registration, resource acquisition or pinctrl selection. There is no parameter,
DT property, sysfs/debugfs control, PCM device or other way to enable it. Do not
flash, load or integrate it into a boot image. No hardware was accessed.

Keeping an ordinary platform probe disabled is weaker: the driver core can
select a default pinctrl state before probe. Accordingly this revision does not
register a platform driver at all. It does not claim to assert mute on hardware
already running; it leaves all hardware untouched.

`contract.h` supplies a fixed 48 kHz, six-channel, 256-frame S16_LE silent-ring
validator and a pure bounded cursor observer. It rejects every nonzero ring byte,
wrong size/alignment, DMA address overflow, invalid cursor, missing safety,
and observations at/after 100 ms or after 100 polls. Faults latch. An unchanged
cursor never sets `moved`; movement alone is not success. The observer's caller
would have to provide genuinely fresh safety and monotonic time; these are
synthetic inputs in the host test, not an actual safety interlock or watchdog.
There is no DMA allocation, programming, IRQ handler or hardware timer here.

## Disabled baseline and proposed geometry

Run `python3 -B check_afe.py stock-prq.dtb packed.dtb` against the PRQ
reference and the extracted diagnostic tree. The 0.15 flow build has a
disabled MT8516 AFE node, no SRAM resource there and no ALSA PCM. The
checker validates the primary window, interrupt and named clock references
using the modern topckgen IDs, not the stock numeric IDs. Passing does not
prove clock rates, power domains, exclusive ownership or runtime binding.

`oct_silent_layout` models the MT8167 comparison driver's mode 1 for S16:
three parallel pairs, fourth lane zero, 256fs MCLK and 32fs BCLK per lane.
Two 128-frame periods are a lab choice. The inclusive end and 32-bit bounds
are geometry checks, not proof that memory belongs to the device. No register
programming or activation path consumes these values. The renderer's 24-bit
internal codes are not valid input to this silent-only model.

`clock-audit.c` is a separate opt-in built-in compile target, not linked
by the HDMIO Makefile. Its late initcall uses `of_clk_get_by_name` on the
disabled PRQ node; no platform device is needed. It logs CCF-reported rates
and whether the I2S4 parent matches AUD2, even for a rate mismatch. Missing
clocks produce a failure code, not an invented measurement. The snapshot
does not reserve clocks or establish electrical output. `check.py` exercises that routine
with fake providers and compiles it against the staged kernel. It never
enables, reparents or retunes clocks. A rate mismatch (including rounding)
is a hold for analysis, not an instruction to change a shared PLL.

The disabled AFE node also assigns rates to both audio PLLs and parents to
four muxes. Enabling it for a supposedly passive test can change clocks via
`of_clk_set_defaults` before driver probe. Do not enable it for inspection.
The I2S4 selector's current parent is not established by those assignments.

## Separate gated clock experiment (not in the default build)

`clock-trial.inc` is an opt-in lab fragment for the muted CS42526 driver,
not the HDMIO module. In a disposable reviewed tree only, place it beside
the codec source, include it after `DEVICE_ATTR_RO(octave_guard)` and add
`&dev_attr_octave_clock_trial.attr` before the attribute list terminator.
It never runs at boot. The one-shot requires a privileged manual request,
zero level, codec power-down, amp off, mute and no reported thermal/fault
condition. Keep the AFE disabled and exclude other clock users. The local
codec lock does not reserve shared clocks against other drivers.

The initial configuration must match the PRQ snapshot and both DIV4 gates
must be off. DIV4 changes from /8 to /16 **before** selecting AUD2, keeping
DIV4B at /8. The test checks TOPCKGEN fields and CCF rates, then restores
AUD1 before returning DIV4 to /8. No output clock, DMA or PCM is enabled.
On any error stop; `-EUCLEAN` means restoration or safety is not confirmed.
Do not retry. Preserve logs and use the reviewed rollback if required.
`test-trial.c` injects failures in the transaction, not the physical gates.

## Independent worker cutoff (ARM64 virt only)

`cutoff.h` arms an absolute 20 ms hard hrtimer before the serialized
start edge. `virt-cutoff.c` exercises the real timer with a simulated
register in `../pcm/virt_check.sh`. No physical enable callback is supplied.
A failed foreground disable leaves the timer armed, and neither a later
successful clear nor an expired timer authorizes resource release. Keep the
callback context, mapping, clocks and ring pinned. The timer covers a stalled
worker, **not** a hung MMIO access, masked interrupts or a stopped CPU.
Lateness in the guest is diagnostic, not a board timing guarantee.

The MT8167 HDMI DAI stop path clears bit 0 at 0x370. That is not a documented
outstanding-read fence. Do not substitute a readback, stationary cursor,
period IRQ, delay or undocumented MEMIF monitor bit for transfer completion.
The physical entry remains blocked until an independent drain is established.

## SGEN1: muted data activity, no PCM transport

`stage_sgen.py` takes an unpackaged PADCLK2 copy. The one-shot
`sample-muted-sgen` replaces `sample-muted-lrck`. In one serializer pulse,
require clock activity without data, sample the internal source and then
require the return to idle data with clocks still running. The comparator is
[mt8167_afe_tdm_out_sgen_put](https://github.com/SmileTabLabo/TAB-A05-SA_Source/blob/master/kernel-4.14/sound/soc/mediatek/mt8167/mt8167-afe-controls.c#L549-L566).
Save and restore the original disabled value instead of assuming a reset word.
Keep the DAC powered down and amplifier off. This generator has no verified
pitch, level, driver mapping or subwoofer exclusion; never unmute it.

The three phase records show DO1/2/3 **sampled changes**, not decoded bits.
Require 97 consecutive LRCK edges in each phase, at least eight sampled changes
per line in phase 1 and none in phases 0 or 2. Missing transitions do not prove
an electrical fault. An incomplete run, expiry or failed restore is not a pass.
`-EUCLEAN` may leave clocks pinned and codec reset asserted. Do not retry.
No stimulus is sourced from ALSA or DMA, and the DMA drain gate is unchanged.

## PADCLK2 sampling change

Same one-shot request as PADCLK1; verify the full image digest before use.
A gap above 4000 ns discards the affected window, never the absolute 2 ms
budget or 32768-read limit. Quiet preflight requires at least one continuous
millisecond and rejects any observed LR change, even across a gap. Active
sampling requires 97 consecutive edges in one window. Wrong cadence fails
immediately. `rejected_ns` records the largest discarded interval separately
from `max_gap_ns`. Quiet and active logs are separate. The serializer is
never restarted to collect a new window. The 20 ms cutoff is unchanged.

## PADCLK1 one-shot (not an ALSA endpoint)

`stage_serial.py` targets an unpackaged private copy of WIDE1. It replaces
`check-gated-i2s64` with `sample-muted-lrck`, never an automatic boot action.
It leaves the DAC in global power-down, does not submit a buffer, and never
starts AFE_ON, the memory interface, sine generator or IRQ5. Only after an
idle input check does it enable output clocks and pulse the serializer under
the hard timer. Read `armed`, `ies`, `edges`, `span_ns`, `max_gap_ns`,
`expired` **and** the final return and guard. `armed=0` is not evidence
of an absent output clock. Do not retry on failure. `-EUCLEAN` can leave
resources pinned; keep the codec in reset and stop for recovery review.

## Local LRCK observation (not linked on WIDE1)

In a separate PRQ kernel tree, place `padclock.h` and `padclock.inc` beside
`pinctrl-mtk-common.c` and include `padclock.inc` immediately before the
`octave_audio_mux_show` definition. No automatic trigger or userspace entry.
A future board owner must hold the bound pinctrl device stable, the audio mux
and codec locks, and an independent cutoff throughout the call. Check the
caller return code before interpreting any counters. No IES or pin writes.

GPIO 72 is LRCK. MT8167 GPIO DIN 0x240 also contains the other five audio
pins. The sampler checks their mux and input enables before and after, and
only counts activity on enabled inputs. The 97 LRCK edges span 48 periods.
A successful result is *consistent with* nominal frame cadence, not proof of
wire timing. Aliasing remains possible. Do not infer BCLK/MCLK frequency,
SDIN values or DAC reception from the changes mask. Disabled input (-ENODATA),
flat DIN, scheduler gaps or wrong cadence need an external measurement, not
pad reconfiguration. The time limit bounds polling, not a hung register read.

## Passive I2S64 wire check (no board control)

`python3 -B wire_capture.py --hz 24000000 trace.bin` accepts a continuous
8-bit logic capture, one byte per sample, optionally with sigrok-cli 0.7.2's
META samplerate line. Supply the actual sample rate, at least 24 MS/s.
Use a stable interval of at least 256 complete frames, not start/stop edges.
Route D0 to CX_SCLK, D1 to CX_LRCK and D2..4 to CX_SDIN1..3 in order
(CS42526 DS585F3 pins 2, 3, 1, 64, 63). Prefer accessible test points;
never infer the PCB nets solely from the SoC mux (BCK 73, LRCK 72,
DO1..3 71/70/69). Verify voltage compatibility and connect with power off.
OMCK needs a separate faster measurement; 24 MS/s is insufficient for it.

Results are SDIN1 L/R, SDIN2 L/R, SDIN3 L/R, not confirmed driver labels.
Decode on rising SCLK with one bit of I2S delay. Crossing frequency is an
estimate for steady periodic signals, not a spectral purity test. A zero
or absent estimate does not authorize unmute. This checks digital payload,
not setup/hold margins, DMA retirement, analog gain or acoustic output.
`python3 -B test_wire_capture.py` uses synthetic traces only.

## I2S64 progress and drain qualification

`watch.c` shares the 6144-byte modulus and 24-byte frame with `i2s64.c`.
Expect 1152000 bytes/s, not the original S16 rate. The host fault matrix
also rejects a 3072-byte wrap with an otherwise correct byte rate. The
observer is a short muted trial monitor, not a continuous PCM pointer.

The [MT8516 comparison kernel](https://android.googlesource.com/platform/hardware/bsp/kernel/mediatek/mt8516-v4.4/+/refs/tags/android-o-mr1-iot-release-smart-clock-fcs/drivers/misc/mediatek/)
does not establish a read-retirement condition in the following paths:

* `base/power/mt8167/mtk_idle.c` derives CG_AUDIO from AUDIO_TOP_CON0
  (clock gates); `mtk_spm.h` identifies AUDIO_REQ as a wake source.
* `systracker/Kconfig` describes timeout diagnostics. Read-entry valid
  fields in `systracker_interface_v2.c` do not establish complete coverage
  of HDMIO requests or responses still in flight back to the AFE.
* `emi/submodule/elm_v1.c` reports latency violations, not an HDMIO fence.

Require a documented status or handshake covering the last accepted read
through response retirement, including internal buffering. Test with a
pending response after CON0 clears and require the fence to stay busy.
Do not port another SoC's bus protection bits by offset analogy.

## Stop transaction (unlinked, no hardware provider)

`shutdown.c` models only the HDMIO memory-interface stop. With exclusive
ownership and the ring and clocks already pinned, clear CON0 bit 0 even if
late, require disable readback, independent transfer drain and a second
readback before the absolute deadline. Recheck time after each status read and
independent drain check; expiry or a backwards step prevents further polls and
keeps resources quarantined. Callbacks must themselves be bounded: these checks
cannot interrupt a stalled register read. The caller must serialize all paths.
The poll cap bounds attempts even with a frozen clock, not callback duration.
Failure permanently quarantines the transaction: do not release the ring or
clocks. `OCT_DRAINED` alone does not authorize serializer or clock teardown.

The MT8167 comparison STOP/SUSPEND clears bit 0 but does not establish an
outstanding-read fence. No physical `drained` implementation is supplied.
Neither a stationary cursor nor the enable bit proves the last read retired.
Keep activation blocked. `check.py` exercises simulated faults and compiles
the same transaction against the ARM64 kernel without linking it.

## Evidence and unresolved safety gates

Reviewed local sources:

* `~/evidence/libreecho/octave-kernel-survey/board15.dts`: root compatible
  `amzn,octave-prq`, model `Amazon Octave PRQ`; audiodefault and amp pin states.
* `~/octave-v14-platform/tools/mt8167-arm64/targets/octave/dev/board-contract.py`
  and README: stock HDMI memory interface ID 6; BASE/CUR/END offsets
  `0x374/0x378/0x37c`; IRQ5 counter `0x3bc`, clear bit 4; PBUF `0x3d8`,
  format shift 28; 16-byte alignment. This session read the checker, but did not
  rerun its private-backup assertions. Register constants are documentary facts,
  not authority to write these registers.
* GPLv2-only comparison `~/octave-ram-v14/mt8167-afe-{pcm.c,regs.h,common.h}`:
  HDMI/HDMIO is separate from DL1, TDM configuration `0x548/0x54c`, six-channel
  routing across three two-slot data pins. Comparison startup/prepare has
  unchecked clock/regmap calls and must not be transplanted as a safe sequence.

PRQ pin contract: MCK 67, DO1/DO2/DO3 71/70/69, LRCK 72, BCK 73.
Do not use alternate serial pins 17 or 22: they are board mute/enable controls.
The stock amp-low state uses pin 22; the audiodefault DAC mux block contains
both output-high and output-low, so that block is not a sufficient safety proof.
Pinmux/software channel order is not physical DAC wiring evidence.

Before any future implementation may remove the hard block, independently
review and prove:

1. Exclusive AFE/memif/IRQ/clock ownership versus the existing sound driver;
   no parallel raw mapping, no shared IRQ clears, no global AFE reset.
2. Exact PRQ mute polarity, amp-off polarity, GPIO ownership and readable
   safe-state/fault signals, including codec power-down and no pre-probe pinmux
   side effect. Missing/stale/conflicting evidence must prevent activation.
3. CCF parents/rates, runtime-PM ordering, register masks, clock phase, slot
   width and data routing from board-specific evidence. No sibling defaults.
4. A private zeroed coherent DMA ring entirely in the proven DMA aperture;
   never user-writable/mappable, no refill, no userspace PCM, no capture,
   no signal generator and no nonzero stimulus. Never free before verified
   hardware quiescence; ambiguous stop must preserve the ring and fail closed.
5. A genuinely bounded activation and hardware-stop mechanism, including
   stall, suspend/remove and error paths; timer scheduling alone cannot prove
   a hardware deadline. Disable/readback before releasing clocks, retain mute
   and amp off throughout, and test every failure/unwind point.

Zero samples alone do not prove safety: stale DMA data, wrong routing, analog
transients or a failed stop are unresolved without those gates. No amp-power,
codec unmute or audible-test implementation is permitted in this diagnostic.

## Offline verification and integration

Run from any directory:

```sh
OCTAVE_KERNEL_OUT=/absolute/path/to/out OCTAVE_TOOLS=/absolute/path/to/tools \
  python3 libreecho/targets/octave/prq-dev/hdmio/check.py
```

`OCTAVE_KERNEL_OUT` and `OCTAVE_TOOLS` may override the prepared output/tool
roots. The checker replays the existing `certs/.system_keyring.o.cmd` compiler
flags against only this C file, relocating object/dependency outputs. It never
invokes make or modifies shared kernel source/output. It runs ASan/UBSan host
checks, compiles with `-Werror`, and inspects the actual ELF header and undefined
symbols. Temporary artifacts are removed from this directory afterward.

Observed verification against the supplied Linux **6.18.65** prepared tree:

* Sanitized host tests PASS: zero ring, corruption at every byte, address/size
  bounds, cursor/wrap, missing safety, latched faults and both observation bounds.
* ARM64 kernel object compile PASS with `-Werror`; ELF64 little-endian AArch64
  relocatable object. Its only undefined symbol is `_printk`, consistent with
  the intentionally blocked entry point and no hardware APIs.
* No module link/modpost, module insertion, kernel image, hardware DMA progress,
  electrical output or hardware fail-safe behavior was tested or established.

The local `Makefile` is external-module metadata only and is not sourced by the
parent Kbuild. `Kconfig` defaults to n and depends on BROKEN; it is also not
sourced. Do not add either to the parent integration. Any future enabled driver
requires a new safety review and actual bounded failure-injection evidence;
changing a configuration symbol alone cannot activate this revision.

All authored code is GPL-2.0-only. No stock firmware, DSP coefficients or protected
media are copied. No staging, commit, push, target access or shared-source edit
was performed.
