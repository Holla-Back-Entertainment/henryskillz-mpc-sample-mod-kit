# M0–M2 implementation and verification

Worktree `~/Projects/mpc-sample/hs-clock-m0-m2` on `codex/hs-clock-m0-m2`, based on kit `origin/main` at `c80c8ad08515e16550faec3b6480dd0cdd5c98a2`. The [source audit](AUDIT.md) records source, SDK and firmware revisions, the registry paths and the capability matrix.

## Implementation

- `src/fx/hs_clock.{c,h}` is the canonical C99 clock. Caller-owned state provides rational musical divisions, sample-based phase, a modulo-2³² cycle index, and block status. Free and manual modes are independent of the host. Injected snapshots exercise rate, phase, hold/re-anchor, missing-clock fallback and recovery. Local phase stays continuous across rate changes by default. Host phase follows verified beat while playing and holds its phase at stop. Optional reset-on-start applies to local host-rate phase with observed stop and start. Zero-frame calls leave the timeline alone.
- Configuration validation retains each last valid field. Defaults are 48 kHz if the first prepare rate is invalid, 120 BPM, 1 Hz and a quarter note. The core accepts sample rates 1–768,000 Hz, manual BPM 20–300, free rate zero or 1e-6–1000 Hz, and host BPM 1–1000. Host beat must be finite with magnitude at most 1e12 quarter notes. The reported Hertz and sample period are nominal during a host-phase hold. The host BPM range is a numerical guard for injected snapshots. A platform adapter must establish its own supported range and supply fresh snapshots or clear validity.
- `src/fx/hs_texture_017_orbit.{c,h}` processes a standalone gain target with sine, triangle or seeded smooth random. The same modulation value drives both channels. Depth ramps at a full-range rate of 5 ms and shape changes ramp through dry. The prototype limits free rate to 0.01–20 Hz with a zero-rate hold, and limits musical periods to 1/8–4 quarter notes per cycle. Zero depth at rest is bit-exact copy; moving to zero fades before returning to exact copy. The reference gain lies between 0.75 and 1.25 at full depth. Reset restarts phase and seeded sequence. The prototype has no persistent schema or production ID allocation.
- `tests/clock/` contains the test and benchmark runners. Kit CI invokes release and ASan/UBSan through the existing workflow. The clock and ORBIT source files are built only by the standalone checks.

## Reproduce and interpret the tests

Run these from the worktree root.

```sh
sh tests/clock/run.sh release
sh tests/clock/run.sh debug
sh tests/clock/run.sh bench
python3 -m unittest discover -s tests -v
node installer/test_installer.mjs
```

| Check | Result |
| --- | --- |
| Strict C99 release and ASan/UBSan | Passed on macOS ARM64 with Apple clang 21.0.0 and Linux AArch64 with GCC 12.2.0. |
| T01–T04 timing | All eight divisions matched their references at 44.1 and 48 kHz. Quarter note at 120 BPM was 22,050 and 24,000 samples respectively. Worst error over short partition tests was 1.75e-13 cycles. Worst error over one-hour-equivalent variable-block runs was 2.13e-10 cycles. |
| T05–T10 source and lifecycle | Passed manual change, host-rate fallback, negative beat, hold, restart, jump metadata, loss/recovery, invalid values, zero frames/rate, instance isolation and sample-rate reprepare checks. All host snapshots were test data. There is no production state-recall entry point in this prototype. |
| T11–T12 and M2 audio reference | Seeded output matched bit for bit for the tested single-block versus 127-frame partitions, mono versus stereo, and reset/in-place cases. Different seeds produced different output. Static bypass was bit exact. An automated constant-input test with clock/rate and waveform changes measured a maximum adjacent difference of 0.000520706 full scale against a 0.001 limit. This covers the bounded gain prototype. Listening and representative drum/sine continuity checks on the eventual full effect are pending. |
| T13 source and symbol audit | The processing path uses caller storage and bounded work, with no allocation, locks, system calls or I/O. Optimized ARM64 macOS object dependencies were clock functions and sine for ORBIT, with no undefined symbols in the clock object. C++17 compile/link smoke passed. ARM hard-float ELF32 release passed under QEMU, with only math, memset and clock API imports in the two optimized objects. |
| Existing kit regression checks | All eight Python tests and the six-file synthetic installer check passed. Existing C checks were run using the commands in `.github/workflows/test.yml`: warp/import, stems UI, HS Crush curves/timing/Auto Gain, LADSPA registry/recall and factory-preset ranges all passed on Linux AArch64. The macOS warp build lacked Linux's `elf.h`; the remaining C checks also passed on macOS. |
| Existing catalogue and Sample registry | Source diff is confined to standalone additions and the kit CI step. Released MPC plugin sources, IDs, defaults, presets, audio paths, Sample registries and boot scripts are outside that diff. No full sixteen-plugin audio rerecord or physical registry inspection was performed. |

Linux AArch64 used the existing `hs-flavor-tools:latest` image, ID prefix `b9884f849e45`, with the worktree mounted read-only and no network. These checks run user-space C only. The first ARM32 container launch failed with an unsupported executable format. Cross-compilation and explicit user-mode QEMU succeeded in a disposable Linux AArch64 container after installing `gcc-arm-linux-gnueabihf`, `libc6-dev-armhf-cross` and `qemu-user`:

```sh
arm-linux-gnueabihf-gcc -std=c99 -O2 -Wall -Wextra -Werror -pedantic -Isrc/fx \
  tests/clock/test_clock.c src/fx/hs_clock.c src/fx/hs_texture_017_orbit.c \
  -lm -o /tmp/check-clock-armhf
arm-linux-gnueabihf-readelf -h /tmp/check-clock-armhf
qemu-arm -L /usr/arm-linux-gnueabihf /tmp/check-clock-armhf
```

Readelf reported ARM ELF32, EABI5 hard-float. The release test returned the same phase and output-delta measurements as the native runs. ARM32 sanitizers and physical ARM32/ARM64 callback performance were outside these runs.

## Desktop performance

[BENCHMARK-macos-arm64.csv](BENCHMARK-macos-arm64.csv) is the raw result from Apple M2, macOS 26.7.4, Apple clang 21.0.0, `-O2`. At 48 kHz and 128 frames the nominal block deadline is 2.667 ms. Each reported percentile is over 201 means of 4,096 iterations, with the case order rotated. The p50 was 0.977 ns per block for the baseline, 7.812 ns for begin/end, and 142.090 ns for begin/end with 128 phase reads. The variants share a loop and observable checksum; the full-query variant also sums 128 phase reads. This is desktop microbenchmark evidence. Individual callback deadlines, xruns, memory/RSS, thermals and hardware headroom remain unmeasured.

## Integration blockers and rollback

- Effect 017 needs its actual DSP and reviewed product schema before connecting ORBIT to engine targets. The reference demonstrates depth, speed, waveform and smoothing on gain.
- Gen 1/Gen 2 need separate opt-in SDK diagnostic builds and qualified hardware data for BPM, beat position, playing state, discontinuities and block alignment. The SDK wrapper's fields and simulator data alone cannot qualify host timing.
- Sample needs separate 1.3/1.4 firmware and registry readback. The 1.4 trial hook is an owned timing lead. Its freshness, alignment, lifetime and concurrency contract need evidence before reuse.
- SDK vendoring needs a scoped refresh that preserves patched DSP and handles obsolete source paths. The prototype compiles the canonical sources in place.
- No release package, UI, user manual or card update was produced. The working changes are local and uncommitted. Rollback consists of discarding this worktree's patch and branch. Existing release and card workflows require no rollback. Any platform probe deployment or production registry change requires separate approval.

## M3 diagnostic build for review

An opt-in, unity audio pass-through probe is available in [diagnostics/mpc-clock/HS Clock Probe](../../diagnostics/mpc-clock/HS%20Clock%20Probe/README.md). It captures raw VST host time flags and fields on request with a bounded, per-instance lock-free handoff. It is separate from the core, Effect 017, SDK project tree and released products. The README documents build commands, capture procedure and hardware evidence required. The first review gate is device installation approval and verification that the host presents the diagnostic readouts. Gen 1 and Gen 2 host timing remain unverified. This checkpoint does not change Sample firmware or registry.

The final native, ARM32 and ARM64 builds passed SDK validation with zero errors or warnings. Both 32-frame and 512-frame simulator runs passed 20 checks each with zero warnings or failures. The synthetic ABI contract test passed ASan/UBSan, including capture reset and exact pass-through. The core release check remained green after the probe build.

| Binary | SHA-256 |
| --- | --- |
| ARM32 | `3609cd8e291c755840aec9fb1217af5b683ce24958f0ba25195c89fe59257393` |
| ARM64 | `156c069c1ed5e786e69b1c0f9ce5997fa1058d594a0557e51ea1ced7028db036` |

## First MPC One hardware capture

MPC OS 3.10.1.12, firmware `9a27d579`, ARMv7. The SDK deployment selected the existing internal external-plugin library at `/media/acvs-content/VST2 Plugins`. Both installed binaries matched the SHA-256 values above. After a user-initiated restart, the diagnostic appeared under Henry Skillz in the insert selector and loaded on Drum 001 in an untitled project.

| Capture | MPC tempo | Host BPM | PPQ | Playing | Changed | Sample position | Rate | Frames | Meter | Loop start/end | Raw flags |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1, stopped at 1:1:00 | 90 | 90 | 0 | 0 | 0 | 0 | 44100 | 128 | 4/4 | 0 / 16 | `0x00003fc4` |
| 2, stopped at 1:1:00 | 180 | 180 | 0 | 0 | 0 | 0 | 44100 | 128 | 4/4 | 0 / 16 | `0x00003fc4` |
| 4, playing | 180 | 180 | 14.6616326531 | 1 | 0 | 215526 | 44100 | 128 | 4/4 | 0 / 16 | `0x00003fc6` |
| 5, playing | 180 | 180 | 15.5865986395 | 1 | 0 | 229123 | 44100 | 128 | 4/4 | 0 / 16 | `0x00003fc6` |

The display strings refreshed after closing and reopening the insert editor. Changing the MPC tempo from 90 to 180 changed the probe BPM accordingly on the next capture while stopped. Two captures with the physical PLAY button engaged returned Playing=1. PPQ and sample position moved together, and both pairs matched `PPQ = sample position × 180 / (60 × 44100)` within readout precision. This confirms tempo changes at rest and position reporting while playing on this specific MPC One. The comparison uses two fields from the same host snapshot. Independent alignment, tempo change during playback, loop/seek edges, multiple instances and rendering remain unqualified.

### Stopped locate, loop metadata and second instance

- Insert 1, capture 6, confirmed Playing=0 after playback. The MPC Locate screen showed 4:1:82. Moving the stopped locator to 2:1:0 and taking capture 7 still yielded PPQ=0 and Sample Pos=0 with flags `0x00003fc4`. Returning to Locate confirmed 2:1:0. Stopped PPQ on this tested host does not reflect the front-panel locator, even when the validity bit is set.
- Changing Loop Start from bar 1 to bar 2 in the 4/4 test sequence changed the raw loop start from 0 to 4 quarter notes on a subsequent capture (insert 1, capture 9). Loop end stayed at 16 quarter notes. Playing remained 0. This tests configured bounds, not the playback wrap edge.
- A second instance on Drum 001 insert 2 reported the same stopped BPM (180), PPQ and sample position (0), flags (`0x00003fc4`), audio rate (44,100), frames (128) and loop range (4–16). Its capture number reached 2 independently while insert 1 retained capture 9. Playback alignment between instances has not been measured.

### Looping playback and live tempo change

| Insert / capture | BPM | PPQ | Sample position | Playing | Changed | Flags |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| 1 / 10 | 180 | 10.3631292517 | 152338 | 1 | 0 | `0x00003fc6` |
| 1 / 11 | 180 | 7.41959183673 | 109068 | 1 | 0 | `0x00003fc6` |
| 2 / 3 | 180 | 12.5900680272 | 185074 | 1 | 0 | `0x00003fc6` |
| 2 / 4 | 90 | 13.6494557823 | 401294 | 1 | 0 | `0x00003fc6` |

All four were captured at 44,100 Hz, 128 frames, 4/4 and loop bounds 4–16 quarter notes. During uninterrupted looping, insert 1's PPQ and sample position were lower at the second capture, consistent with a wrap. The manual snapshots do not expose the exact boundary or the state of the Changed bit at that boundary. Both inserts reported consistent tempo and position units in separate callbacks. The final capture followed the tempo edit from 180 to 90 during playback and still reported Playing=1. Playing seek, same-block cross-instance comparison, and independently measured phase alignment require a short block trace.

Insert 2 capture 5, immediately after user-confirmed stop, reported 90 BPM, Playing=0, PPQ=0, sample position=0 and flags `0x00003fc4`. The 4–16 quarter-note loop bounds remained available. Compared with the prior capture from the same insert, the Playing bit cleared and both position fields returned to zero.

### v1.1.0 bounded block trace

The probe retains 4,096 raw timing rows and exposes the first playing PPQ backstep and a selectable row view. A per-block audio fingerprint lets serial inserts match the same nonrepeating audio block independently of host-reported PPQ. Trace data stays in per-instance memory. The existing 14 parameters keep their order and IDs, and the 10 trace controls are appended.

Native, ARM32 and ARM64 builds passed SDK validation with zero errors and warnings. Both simulator runs passed 20 checks. The ABI test passed ASan/UBSan with synthetic backstep, tempo change, missing timing, capture row selection, capacity, and reset tests. The v1.0.0 install was exported to a verified local rollback archive under the probe's `build/rollback-v1.0.0`. The v1.1.0 files were installed and verified in the existing MPC One plugin library, with restart and real trace capture pending.

| Binary | SHA-256 |
| --- | --- |
| ARM32 | `d83de1a1fc508df04b7a4a807946a86749f6848c9e0e49ad71da660d79d7498a` |
| ARM64 | `93cdb5f5b23d27c72edfddc36c940178cb39440203a318cf89200ee55677857b` |

On the 13:46 AEDT restart, the physical MPC loaded v1.1.0 and displayed the TRACE tab. In a fresh untitled Drum 001 insert, a stopped trace showed 1,477 rows during capture and stopped at its 4,096-row capacity. Row 0 showed 90 BPM, 128 frames, flags `0x00003fc4`, PPQ/sample position 0, and silence fingerprint `e6a1d1c5`. No playing PPQ backstep was reported in this trace.

### Physical loop backstep from consecutive blocks

Insert 2 filled all 4,096 trace rows during looping at 90 BPM and reported its first backward PPQ transition at zero-based row **1927** (comparison of rows 1926 and 1927). Three readouts from the same trace:

| Trace row | PPQ | Sample position | Flags | Frames |
| --- | ---: | ---: | --- | ---: |
| 0 | 7.61098639456 | 223763 | `0x00003fc6` | 128 |
| 1904 | 15.9011564626 | 467494 | `0x00003fc6` | 128 |
| 1949 | 0.097925170068 | 2879 | `0x00003fc6` | 128 |

The two rows bracketing the observed backstep are consistent with wrapping a four-bar loop from PPQ 16 to 0. The probe located the exact callback pair internally. The on-device touch knob advanced roughly 45 rows per pixel, so Remote Screen did not expose the raw rows 1926 and 1927 in this run. Their exact PPQ, sample positions and Changed flags remain uncaptured. The audio fingerprint was `e6a1d1c5` in all visible rows (silent project), so these rows cannot match an audio block between instances. Precise row access and a nonrepeating audio signal are needed for the remaining tests.

### v1.2.0 exact event readouts

After the first physical trace showed that remote knob gestures skipped individual rows, v1.2.0 added direct selectors for the before/after backstep pair and the first positive audio marker above 0.125 with block-relative sample offset. The 24 existing controls retain their order and IDs. Native and both ARM builds passed SDK validation with zero warnings or errors, the expanded ABI test passed ASan/UBSan, and both simulator runs passed 20 checks. v1.1.0 was exported and its ARM32 rollback hash verified. v1.2.0 and the generated 90 BPM reference WAV were installed in the existing MPC One plugin folder with matching binary and WAV hashes. Restart and hardware validation of the new readouts remain pending.

### Exact wrap pair on MPC One

After restart, v1.2.0 produced a 4,096-row trace on Drum 001 insert 1 at 90 BPM and 128 frames. The direct event selectors displayed the first playing PPQ backstep at zero-based row 3.

| Selector | Row | PPQ | Sample position | Raw flags |
| --- | ---: | ---: | ---: | --- |
| Before | 2 | 15.9970408163 | 470313 | `0x00003fc6` |
| After | 3 | 0.00210884353741 | 62 | `0x00003fc6` |

Playing stayed set and the Transport Changed bit was clear on both callbacks. Use the observed backward position jump as evidence of this wrap. A naive modulo of the prior sample position plus 128 across the 470,400-sample loop predicts 41 after wrapping, 21 samples lower than the reported 62. The PPQ and sample-position fields agree with each other. This difference is between host-reported values and a nominal calculation, so it does not measure audible phase error. The two blocks had the silence fingerprint; same-audio-block cross-instance alignment, playing seek, and an independent waveform comparison remain pending.

The MPC Browser exposed the generated fixture under User → VST2 Plugins → Henry Skillz - VST - HS Clock Probe → Content. The WAV was loaded into the untitled project and the Sample Assign screen confirmed it on Drum 001 pad A01. A sequenced trigger at bar 1 and a second probe insert are needed before recording the reference run.

Drum 001 now has two serial HS Clock Probe v1.2.0 inserts in the same untitled project. The reference sample remains assigned to A01. No trigger or recorded alignment result has been added.

### Sequenced WAV marker alignment

List Edit verified a single Drum 001 A01 event at 001:01:00 and velocity 127. The 90 BPM four-bar sequence played the reference through both serial probes. Each probe found a marker in its own trace.

| Insert | Trace row | Raw flags | Host PPQ at block start | Sample position | Marker offset | Marker position | Nearest fixture grid sample | Difference | Audio hash |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | 76 | `0x00003fc6` | 14.9991496599 | 440975 | 0 | 440975 | 441000 | −25 samples | `febaa358` |
| 2 | 120 | `0x00003fc6` | 11.9961564626 | 352687 | 94 | 352781 | 352800 | −19 samples | `d9271e7e` |

Both report 90 BPM and 128 frames. Marker position is reported host block start plus the observed offset of the waveform peak in the audio input. The resulting deviations are −0.567 ms and −0.431 ms at 44.1 kHz, within one measured block for these two markers. This is a comparison to the sequence's rendered sample grid at the plugin input. It does not measure output converter latency. The hashes identify different marker blocks, so the six-sample difference between deviations is not a measured offset between instances. Same-block matching, a playing seek and broader host qualification remain open.

### v1.3.0 synchronized trace triggers

An optional Play trigger arms without consuming trace rows, then starts on the first block where the SDK observes playing after an observed stop. Backstep starts on decreasing valid PPQ while playing. These modes let both serial probes capture from the same transport event without timing two UI gestures. The 27 v1.2.0 parameter IDs retain their order. The ARM32/ARM64 SDK build passed with zero warnings and errors, both simulator runs passed 20 checks, and the ASan/UBSan test passed stopped arm, missing timing, first playing block, and playing backstep cases. Physical capture remains pending.

A Locate attempt during ongoing playback did not yield an isolated seek trace. The first captured backstep was again at the normal loop edge. A pre-wrap readout with the reference playing on insert 1 showed sample position 470313, PPQ 15.9970408163, and hash `c75c4c17`; an earlier pass on insert 2 showed sample position 470311, PPQ 15.9969727891, and hash `a75be927`. Both reported 128 frames and flags `0x00003fc6`. These captures came from separate loop passes with different hashes and cannot be used to infer a timing offset between inserts.

### Same-block, two-insert playback start

The disposable project was saved as `[User] MPC Documents/Projects/hs clock trace.xpj` and reopened after installing and restarting with v1.3.0 (ARM32 SHA-256 `222a3511c77d64bdb0a84fc06f045f0e2f02cb4e64cf59308be32a6943efc047`). Both serial inserts showed Armed before a single user playback start at 1:1:0. Both captured 4,096 rows and reported their first waveform marker on row 0.

| Insert | Row | Audio hash | Frames | BPM | PPQ | Sample position | Marker offset | Flags |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | 0 | `1fe59f50` | 128 | 90 | 0.00312925170068 | 92 | 1 | `0x00003fc7` |
| 2 | 0 | `1fe59f50` | 128 | 90 | 0.00312925170068 | 92 | 1 | `0x00003fc7` |

This is a matching audio block from the same playback start. The inserts agreed to displayed precision, including the marker sample and the Playing and Transport Changed bits. The audio marker was at host-relative sample 93, approximately 2.11 ms after the expected bar-one grid point at 44.1 kHz, within one 128-sample block. Together with the earlier playing and wrap observations, this verifies start, steady playback, and loop behaviour in the measured configuration. Playing seek remains open.

### Deliberate playing seek on MPC One

At 45 BPM, I armed an immediate trace on insert 1 while Sequence 01 was looping, opened Locate, and pressed the previous-bar control. The trace started at PPQ 4.64870748299 and ended at PPQ 12.0576360544. The following rows bracket the deliberate return to bar 3 (PPQ 8), away from the normal wrap at PPQ 16 → 0.

| Trace row | Host PPQ | Sample position | Raw flags | Frames |
| --- | ---: | ---: | --- | ---: |
| 0 | 4.64870748299 | 273344 | `0x00003fc6` | 128 |
| 2228, before seek | 9.49841836735 | 558507 | `0x00003fc6` | 128 |
| 2273, after seek | 8.09119047619 | 475762 | `0x00003fc6` | 128 |
| 4095 | 12.0576360544 | 708989 | `0x00003fc6` | 128 |

The host position moved backward during the running test, and the Playing bit was set on both bracketing readouts. The trace showed no First Backstep, which only detects a decrease in adjacent rows where both report playing and valid PPQ. The remote row selection skipped the intermediate callbacks, so the individual seek-edge flags and any brief validity or playing interruption remain unverified. A phase implementation must retain its last valid position across gaps and evaluate the reappearing position as a potential discontinuity. MPC One host BPM tracking is supported by this diagnostic evidence. Keep phase sync experimental on this firmware pending exact seek-edge qualification and broader audio and device validation.

### v1.4.0 seek gap visibility

The backstep display now compares consecutive valid playing positions across transient stopped or invalid rows. The added Gap Blocks and Edge Flags controls expose the size of an intervening gap and raw flags immediately before position recovers. Existing parameter IDs and order were preserved. A synthetic seek across a missing snapshot and a changed-only stopped snapshot passed ASan/UBSan. Native, ARM32 and ARM64 SDK validation passed, as did both 20-check simulator runs. The verified v1.3.0 device plugin was archived before installing v1.4.0. The MPC One ARM32 file read back as `a98b7d155c9a28af957ae42dc1d2dbf4b8f287bbfc4d9ab2fdfe17fec9be0b13`. A restart and a physical seek capture are still required.

### Exact playing-seek transition on MPC One

The v1.4.0 test reopened the saved project after restart. I slowed the disposable sequence to 22.5 BPM for the seek test, started an immediate trace with the sequence looping, and used Locate's previous-bar control away from the four-bar wrap. The 4,096-row trace captured a jump from inside bar 4 to the start of bar 3.

| Trace row | Meaning | PPQ | Sample position | Raw flags | Playing | Changed |
| --- | --- | ---: | ---: | --- | ---: | ---: |
| 2223 | Last valid playing block before seek | 12.3065816327 | 1447254 | `0x00003fc6` | 1 | 0 |
| 2224 | One intervening callback | — | — | `0x00003fc5` | 0 | 1 |
| 2225 | First valid playing block after seek | 8 | 940800 | `0x00003fc7` | 1 | 1 |

The outer rows had 128 frames at 44.1 kHz. Gap Blocks reported 1 and Edge Flags showed `0x00003fc5`. The table leaves the intermediate position fields unreported because only the flags were exposed by the edge selector. This confirms the exact playing seek signal for the test path on MPC One, MPC OS 3.10.1.12. The normal loop wrap, by comparison, kept Playing set and did not set Changed. A future phase adapter needs separate handling for an ordinary wrap and invalidation/re-anchor on a seek. Samples 1447254 and 940800 agree with the corresponding PPQ at 22.5 BPM.

MPC One timing discovery now covers stopped/live tempo changes, start and stop, stopped locator behaviour, playing seek, loop wrap, and same-block agreement between two serial inserts. The waveform markers put the measured phase within one 128-frame block in the reference workload. Device release qualification still requires the actual clock consumer, workload and soak checks, render tests and separate hardware evidence for any other MPC model or firmware. No production host-sync setting was enabled by this diagnostic.
