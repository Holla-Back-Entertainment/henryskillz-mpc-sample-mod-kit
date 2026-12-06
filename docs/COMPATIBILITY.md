# Compatibility and endorsement status

> **Status, 2 Dec 2026.** The rows below are dated test records. They are historical. They do not establish support for your unit, or for SampQOL 0.4.x. Current device, firmware and download status is on [henryskillz.com/dsb](https://www.henryskillz.com/dsb#compatibility). Recommended installs are pending exact-build hardware verification.

This page separates what has been tested from what might work. “Tested” means the named combination was actually built and run. It does not mean its developer endorses this kit.

| Environment | Status | What works | Evidence / limit |
|---|---|---|---|
| MPC Sample firmware 1.3.0.12 + SampQOL 0.2.0 | **Hardware tested on 15 Nov 2026 (v0.7.0, historical record); no longer offered by the installer** | Full installer, effects, displays, presets, chains, browser tags, mixer and optional stems | v0.7.0 passed on a real MPC Sample on 15 Nov 2026: effect editors and mixer during playback, chains, browser tags, Stems, M/S, a project with the stock Bus Compressor, and a power-off cold boot. The installer is also tested against the pristine SampQOL 0.2.0 package and booted in the virtual MPC. |
| MPC Sample firmware 1.3.0.12 + SampQOL 0.3.0 | **Hardware tested on 18 Nov 2026 (historical record)** | Full installer, effects (7 HS rows in the insert menu), displays, presets, chains, browser tags, mixer and optional stems | Installer output of the pristine official 0.3.0 package passed a power-off cold boot on Henry's MPC Sample on 18 Nov 2026, with every check: insert menu, HS editors, presets, pad mixer strips, header bar, EQ grid, SEQ desk and meters, browser tags, Stems and an old project with HS effects. The installer accepts only this version. |
| MPC Sample firmware 1.3.0.12, stock app | **HS Tools: hardware tested on 15 Nov 2026 (historical record)** | SEQ desk/meters, browser key/BPM and optional stems | The v0.6.1 HS Tools card booted on a real MPC Sample on 15 Nov 2026, and its SEQ desk, meters, browser tags and Stems all worked. Use the separate HS Tools release. The LADSPA effects and track chains require SampQOL. |
| MPC Boot Thingy v1.1.6 | **HS Tools (no Stems): hardware tested via zip install on 15 Nov 2026 (historical record)** | SEQ desk/meters and browser key/BPM tags | On a real MPC Sample on 15 Nov 2026, `henryskillz-mpc-sample-hs-tools-boot-thingy.zip` dropped in `autorun/apps/` installed itself at power-on and ran from the menu with every tool working. Stems is left out: Boot Thingy caps an app at 64 MiB and a file at 32 MiB, and the stems model is 79 MB. The full kit with Stems also booted when copied by hand into `autorun/apps/<name>/autorun/`, but it needs the user's own SampQOL files, so it is not packaged. Not listed yet: do not describe it as available through Boot Thingy. |
| Gridzilla | **Not tested** | Unknown | Do not claim co-loading. A launcher integration needs its developer's agreement and a real boot test. |
| AM Mod, KAOSAMPLE, mpc-minimod | **Not tested** | HS Tools may be portable; full effects are unknown | Each project needs a separate integration and test. Open source does not by itself prove runtime compatibility. |
| SXL or any replacement MPC application | **Not tested** | Unknown | These hooks target the stock MPC Sample application and exact SampQOL offsets. Treat replacement applications as unsupported until proven otherwise. |
| MPC Sample firmware 1.3.0.12 + SampQOL 0.4.x (0.4.0 to 0.4.2) | **HS effects NOT supported yet** | The installer only packages the uploaded release with the D.S.B Boot picker | No HS add-ons are installed. The 0.4.x address map is an unmerged draft and has not been run on hardware with the HS effects. |
| New Akai firmware or a SampQOL version other than 0.3.0 or 0.4.x | **Unsupported until retested** | Unknown | The installer rejects unknown SampQOL binaries. Never add a version hash without the checks in [How it works](HOW-IT-WORKS.md#supporting-a-new-sampqol-version). |

## Language to use publicly

- **Compatible / tested:** only after the relevant row has a completed test record.
- **Endorsed:** only after that project's developer explicitly approves that wording.
- **Available through Boot Thingy:** only after the listing or package is live.
- **May be portable:** acceptable for an untested engineering possibility, with the limitation beside it.

The project is currently unofficial and unendorsed. Technical compatibility and a developer's approval are separate claims.

## Release gate

For a release that changes firmware hooks, LADSPA registration, startup order or screen drawing:

1. Build from a clean checkout and run the automated tests.
2. Patch each pristine official SampQOL package the installer accepts (0.3.0) with the generated installer.
3. Boot that exact output in the virtual MPC and complete the affected feature checks.
4. Complete [BOOT-TEST.md](BOOT-TEST.md) on a spare card and record the commit.
5. Publish compatibility wording that matches the completed evidence; contact other developers in parallel, without implying their endorsement.
