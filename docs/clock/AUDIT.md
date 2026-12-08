# HS Clock Engine source audit

## Repositories and ownership

Paths below are under `~/Projects/mpc-sample` unless otherwise noted.

| Checkout | Inspected revision and state | Finding |
| --- | --- | --- |
| `kit/henryskillz-mpc-sample-mod-kit` | `feat/gr-accessors` at `215db062e11934987ddae56dc3a8617622cf1f70`. Fetched `origin/main` at `c80c8ad08515e16550faec3b6480dd0cdd5c98a2`. | Canonical owner for this new C DSP. Existing `src/fx` sources, native registry check and Linux CI provide a precedent. Worktree `hs-clock-m0-m2`, branch `codex/hs-clock-m0-m2`, starts at fetched main. |
| `hs-mpc-plugins` | Dirty `skins/rack-collection-22` at `5248604c29edb3cff8d4e0e54259a4e48151ad8c`. Verified remote `main` at `78a447e2f2d09e906f8c4eeabed0f751a59ecfce`. | Main lists sixteen released effects. The working branch has twenty-two plugin projects and local skin/wrapper edits. Treat those edits as an independent baseline. |
| `hs-qol/mpc-sample-card` | Dirty `feat/de-esser` at `58a81d341fd6d8503cb0f45c4a284e02605e8f0a`. | Canonical source for vendored Scratch. Separate card workflow. |
| `mpc-plugin-builder-sdk` | Shallow `main` at `febd2ca5bd9eb16c4a412837196e145566bc981b`. Local changes in `framework/mpc_plugin.h`, `tools/build.py` and `tools/host-sim/host_sim.cpp`. | Existing C build support is a local SDK patch. See timing evidence below. |
| `dsb/effects` | Clean `main` at `80bc1c273b97d2723be7ef86d0330847c1e29155`. | Distribution repository with release/install docs and no Effect 017 implementation. |
| `hs-dev-engines`, `hs-ace-rnd` | Both at `c8eaffce879827a893fb7a90e4dd7b1cce08e321`; ACE has untracked docs/research. | Evaluation engine export. Its ORBIT is a C++ synth under `instruments/orbit`, a separate product. No Effect 017 clock API found. |
| `~/Projects/hs-sample-mods` | `main` and `v0.1.0-beta` at `5ad5d1c`. | Historical SampQOL add-on. Its six-effect README cannot establish today's registry. |

## DSP, build and state recall

- The kit's `src/fx/hs_mod.h` implements modulation routing helpers. Existing effect clocks are part of individual DSPs. Vendored `fx25.c` keeps local per-channel phases across processing and mode-specific controls. `fx30.c` uses a three-tap feedback buffer with millisecond controls (the HS30 UI contract defines 1486 ms). These paths and `hs_ladspa.c` are left as-is.
- `hs-mpc-plugins/shared/hs_ladspa_plugin.h` maps the descriptor label/ID and positional control ports, copies parameters into DSP ports during processing, and owns SDK bypass handling. Presets and project recall depend on IDs and port/parameter order.
- `hs-mpc-plugins/shared/vendor_dsp.py` resolves per-plugin source symlinks, copies the canonical files and regenerates `dsp/SOURCES.txt`. A full refresh would import unrelated DSP, can overwrite the documented SDK-only default/shelf adjustments, and depends on absent `hs-os/hs-25-wt` and `hs-os/hs-30-wt`. Vendor the clock through that pipeline when a real SDK consumer exists, after adding a scoped refresh or restoring and verifying all sources. The standalone build compiles canonical files directly.
- The MPC SDK key bus uses `shared/hs_env_mpc.c` and shared memory for envelope exchange. The Sample kit has a separate `hs_env` mechanism. Neither is a source of verified project timing for this clock.
- A literal `HS_TEXTURE_017` search across the plugin, kit, DSB distribution and development engine trees found no source or product schema. M2 therefore adds a standalone reference consumer, using one bounded gain target and no production parameter IDs or registry descriptor.

## Sample firmware and registry

- Firmware 1.3 reference is `hs-os/dsb-fw14-display`'s locally tracked `github/main` at `d32b44c7642287a0a6c6383b9954e3bd990a7e64`. Its `SPEC.md` gates the documented integration to 1.3.0.12 by firmware hash and describes LADSPA and stock recovery. This is separate from 1.4.
- Firmware 1.4.0.7 candidates are dirty `hs25-fw1407` at `044632e56f16cac7e2def858a37ea3ad6774f667`, dirty `hs-os/dsb-fw14-display` at `e9f88bfe9d2d88f0e842d6e06176fe6ef0ab4d4e` and local unversioned trial trees at `research/dsb-1.4.0.7-trial/performance/{dsb,hs25}`. A Git revision cannot identify the actual running trial binary.
- Trial `src/os/mixer.c` enumerates LADSPA descriptors into a bounded registry, registers built-ins separately and distinguishes registry capacity (`HS_MAXFX=32` in the D.S.B trial) from per-strip slots (six on master). The separate native picker source in both trial trees, `src/fx/hs_fx_picker.c`, has eleven catalog rows with ordinal/name validation and a historical SampQOL-dependent eight/nine-row menu filter. Its counts and the owned mixer registry describe different paths. The staged session selects separate library paths via `HSOS_FX` and `HS25_FX`. The stated seven occupied entries remain a planning constraint. Static tree capacities do not identify the installed catalogue. No live card or device was consulted. The boot/deploy guide identifies a shared D.S.B/HS25/Stock picker with distinct per-OS FX binaries.
- Standard LADSPA supplies sample rate at instantiate and frames at run. Both local 1.4 trials also call `hs_mixer_clock` in `src/os/app.c` with `tick / HS_PPQN` and millibpm from sequencer state. The mixer resolves optional `hs_env_clock(float,double)` through `dlsym` and represents stopped as a negative beat. The trial implementation keeps volatile global fields and timestamps with `CLOCK_MONOTONIC`. It lacks explicit validity, discontinuity metadata and a block-aligned immutable snapshot contract. This is a feasibility lead for owned builds. Firmware identity, sequencing order, loop/seek, timing alignment and two-instance behavior remain unverified.

## SDK timing and capability gate

`framework/mpc_plugin.h` populates `ProcessContext::transport` via `Transport fetchTransport()`, which calls `host_(effect_, audioMasterGetTime, 0, requested_flags, nullptr, 0.0f)` and immediately copies fields into `mpc::Transport`. `framework/mpc_vst2_abi.h` declares opcode 7, `VstTimeInfo` and flags for tempo, PPQ, bars, cycle and meter. The wrapper exposes tempo and PPQ validity and a playing bit, and copies sample position. Inspect raw validity and transport semantics before mapping to the portable contract. The host simulator supplies synthetic time; SDK exposure alone does not establish MPC host behavior.

| Platform | Firmware | Free/manual | Host BPM, transport, phase |
| --- | --- | --- | --- |
| Native standalone | Apple Silicon macOS | Offline harness | Injected snapshots only |
| MPC Gen 1 (One-class, ARM32) | OS 3.10.1+ target | Pending plugin build and qualification | Unverified |
| MPC Gen 2 (XL/Live III, ARM64) | OS 3.10.1+ target | Pending plugin build and qualification | Unverified |
| MPC Sample | 1.3.0.12 | Pending device qualification | Unverified, distinct branch |
| MPC Sample, D.S.B/HS25 | 1.4.0.7 | Pending device qualification | Unverified, owned sequencer hook to investigate |

No platform adapter, probe, plugin build, deployment, registry migration or catalogue change is part of M0–M2. Physical callback sizes, tempo validity, clock freshness, deadline headroom, render behavior and exact installed registry remain release gates.
