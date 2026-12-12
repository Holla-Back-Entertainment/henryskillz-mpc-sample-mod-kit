# FAQ

> **Status, 2 Dec 2026.** Check the exact device, firmware and download status on [henryskillz.com/dsb](https://www.henryskillz.com/dsb#compatibility) before you prepare a card. Recommended installs are pending exact-build hardware verification. This page is documentation for an unverified install.

### Can this break my MPC?
It doesn't change anything inside the MPC. Everything runs from the SD card and is gone when you switch off.
Without the card, the MPC starts exactly as stock. The real risk is to your projects and samples, which is why the guide starts with a backup.

### Does it void my warranty?
It's an unofficial mod. Akai and inMusic don't support it, and using it may affect their support.
Before you contact them about any problem, take the SD card out and check the problem also happens on a stock MPC.

### Is it free?
Yes. The kit is free and MIT-licensed. If you want to support the work, see [Support](../README.md#support-the-work). It's optional and unlocks nothing.

### Why do I have to download SampQOL separately?
SampQOL OS is Snare Bes's work and his license says it's only shared from his official page. So this kit never includes it.
You download it from him, and the installer adds the HenrySkillz files to your copy on your computer.

### Who do I ask for help?
**For anything about the HS effects or this installer, ask here:** [open an issue](https://github.com/Holla-Back-Entertainment/henryskillz-mpc-sample-mod-kit/issues).
Please **don't** take HenrySkillz problems to the SampQOL author or to Akai. To check whether a problem is ours or SampQOL's, try plain SampQOL (from its official zip) without these add-ons.

### The installer says "This SampQOL build is not supported"
You have a different version or a changed file. For the HS effects you need SampQOL 0.3.0: download `SampQOL-OS-v0.3.0.zip` again from the [official page](https://github.com/snarebes/SampQOL-OS/releases/tag/v0.3.0) and use that. (Newer 0.4.x copies are only packaged with the boot picker, without HS effects.)

### The installer says a file "was changed"
Something in that SampQOL copy was edited. Use a fresh download, not a folder that has been on an SD card.

### The installer says the add-ons are "already installed"
You gave it a folder it already patched. Start again from the original SampQOL zip.

### HS Saturator and HS Tube Strip aren't in the insert menu
On SampQOL 0.3.0 the menu fits seven of the nine HS effects. Hide SampQOL's two AIR effects (AIR Lo-Fi and AIR Pitch Shifter) in its settings and they come back. Projects that already use them open as normal.

### My Sample is on firmware 1.4. Can I use this?
Not this kit. On 1.4.0.8, use SampQOL 0.5.2 and the HS Effects plugins instead: see [the SampQOL 0.5.x entry](#i-have-sampqol-05x-do-the-hs-effects-work). This kit and the D.S.B Boot card are for firmware 1.3.0 (1.3.0.12) only. On 1.4 the Sample may skip the card and start stock. A separate 1.4.0.7 build (D.S.B Performance) is in testing and not public yet: ask on the [issues page](https://github.com/Holla-Back-Entertainment/henryskillz-mpc-sample-mod-kit/issues).

### I have SampQOL 0.4.x (0.4.0, 0.4.1, 0.4.2). Do the HS effects work?
**Not with this kit.** The HS effects hook into exact spots inside SampQOL, and those spots moved in 0.4.x. This kit has no support for them. On firmware 1.4.0.8 there is a separate path with SampQOL 0.5.x: see the next entry.
- **To use the HS effects today:** download SampQOL **0.3.0** from the [official page](https://github.com/snarebes/SampQOL-OS/releases/tag/v0.3.0) and use the installer with that.
- **If you want to stay on 0.4.x:** the installer will still package your copy with the D.S.B Boot picker. That package has no HS effects, and it is not an effects install.
- Already on 0.3.0 with the HS effects? Keep it there. Don't swap in a 0.4.x folder.

### I have SampQOL 0.5.x. Do the HS effects work?
**Yes, on firmware 1.4.0.8. SampQOL lists them as supported. Four effects were tested in the MPC Sample emulator with SampQOL 0.5.2 and all sixteen were listed by the app. No physical Sample has been tested yet.** You don't need this kit or its installer for this path.

SampQOL OS 0.5.2 (7 Dec 2026, by Snare Bes) runs from one SD card on firmware 1.3.0.12 and 1.4.0.8. On 1.4 the MPC asks at each start: B1 Start, B3 Cancel. Plugins load on **1.4.0.8 only**. Stock 1.3 has no plugin support, so on 1.3 the HS effects still mean this kit with SampQOL 0.3.0.

1. Install SampQOL 0.5.2 from [Snare Bes's official page](https://github.com/snarebes/SampQOL-OS/releases), as its manual says.
2. Turn plugin support on, once: SHIFT + PAD 8 (MIDI Config), set **Dev Enhancements (Beta)** to On, then **Custom Plug-In Support** to On. Press B3 (OK) at each message.
3. Download `HS-Effects-1.0.0-SampQOL.zip` from the [HS Effects SampQOL release](https://github.com/Holla-Back-Entertainment/hs-mpc-free/releases/tag/hs-effects-sampqol-v1.0.0). It holds the eight free effects: HS Bass Focus, HS HF Exciter, HS Heat, HS Pump, HS Saturator, HS Scratch, HS Talkbox and HS Tube Strip.
4. Unzip it. On the card, make a folder called `VST2 Plugins` at the top level. Copy the plugin folders from the zip's `VST2 Plugins` into it. Each plugin folder (the one with `plugin.json` inside) sits exactly one level below `VST2 Plugins`.
5. Start the MPC. The effects show as Knob FX (SHIFT + KNOB FX, end of the list) and as insert effects (PAD FX, an insert slot, group **Plugins**).

### The MPC starts normally, with no SampQOL and no HS screen
The MPC skipped the card's `autorun` folder. Check:
- the folder is called exactly `autorun` and is at the top level of the card;
- nothing inside it was opened or edited;
- the card is exFAT and was ejected safely.
If it still happens, run the installer again from a fresh SampQOL zip.

### The screen goes black or the MPC freezes
Hold the power button until it switches off, take the card out and switch on. It's stock again.
Then [open an issue](https://github.com/Holla-Back-Entertainment/henryskillz-mpc-sample-mod-kit/issues) with the details from [RECOVERY.md](RECOVERY.md#report-a-problem).

### The app restarted twice and came back as stock
That's SampQOL's safety net: after two crashes in a row it starts the stock app. Remove the card and report it.

### Does it work on the MPC One, Live, Key or X?
No. This kit is for the **MPC Sample** on firmware 1.3.0 only.

### Do I need the starter zip?
No. The `henryskillz-mpc-sample-starter` zip is an optional test card. It only shows the HenrySkillz screen and then starts the normal MPC. **It has no effects.**
Use it if you want to check your card works before installing.

### Is my data sent anywhere?
No. The installer page runs in your browser and never uploads your files. The online version only loads one helper library (JSZip, for zip files) from cdnjs.
