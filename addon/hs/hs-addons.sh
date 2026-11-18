# Henry Skillz add-ons for SampQOL OS on the MPC Sample.
# Sourced by SampQOL's qol-run.sh (the installer adds one line for this).
# Copies the add-ons to RAM and sets HS_PRELOAD (before SampQOL) and HS_POSTLOAD (after it). Nothing is written to the MPC itself.
# If anything is missing, HS_PRELOAD stays empty and SampQOL runs exactly as stock.
HS="$DIR/hs"
# The card: the folder above autorun/ (a Boot Thingy app sits at autorun/apps/<name>/).
CARD="${DIR%/autorun}"; CARD="${CARD%%/autorun/*}"
HS_PRELOAD=
HS_POSTLOAD=
if cp "$HS/hs-flavor.so" /tmp/hs-flavor.so &&
   cp "$HS/hs-eq.so" /tmp/hs-eq.so &&
   cp "$HS/hs-fx.so" /tmp/hs-fx.so &&
   cp "$HS/hs-seq.so" /tmp/hs-seq.so &&
   cp "$HS/hs-browser.so" /tmp/hs-browser.so &&
   mkdir -p /tmp/hs-ladspa-test &&
   cp "$HS/hs-pro-fx-ladspa.so" /tmp/hs-ladspa-test/; then
    chmod 644 /tmp/hs-flavor.so /tmp/hs-browser.so /tmp/hs-eq.so /tmp/hs-fx.so /tmp/hs-seq.so /tmp/hs-ladspa-test/hs-pro-fx-ladspa.so
    HS_PRELOAD="/tmp/hs-flavor.so:/tmp/hs-browser.so:/tmp/hs-eq.so:/tmp/hs-fx.so:/tmp/hs-seq.so:"
    export HS_PRESETS_DIR="$CARD/MPC-Sample/Presets"
fi 2>/dev/null
# The graphic channel mixer (SampQOL 0.2.0 only; it checks that itself and steps aside on any other build).
# SampQOL list styling (hs-chrome) is OFF by default: it only loads when the card has autorun/hs/list-styling.on
# (the installer writes that file when "SampQOL list styling" is ticked). Both go after hs-fx and before hs-seq.
for so in hs-chrome hs-mixer; do
    if [ "$so" = hs-chrome ] && [ ! -f "$HS/list-styling.on" ]; then continue; fi
    if [ -n "$HS_PRELOAD" ] && cp "$HS/$so.so" "/tmp/$so.so"; then
        chmod 644 "/tmp/$so.so"
        HS_PRELOAD="${HS_PRELOAD%/tmp/hs-seq.so:}/tmp/$so.so:/tmp/hs-seq.so:"
    fi 2>/dev/null
done
# Track chains: rename a track VOX, DRUMS or BASS and, if it has no inserts, that chain loads.
# Rename a dialled-in track NAME# to save its inserts as MPC-Sample/Chains/NAME.xfx. Optional.
if [ -n "$HS_PRELOAD" ] && mkdir -p /tmp/hs-chains && cp "$HS/"*.xfx /tmp/hs-chains/ &&
   cp "$HS/hs-chains.so" /tmp/hs-chains.so; then
    chmod 644 /tmp/hs-chains.so /tmp/hs-chains/*
    export HS_CHAINS_USER="$CARD/MPC-Sample/Chains"
    # After SampQOL (before Stems), so its "Chain loaded" box draws on top of SampQOL's screens.
    HS_POSTLOAD=":/tmp/hs-chains.so"
fi 2>/dev/null
# Stems (only if "Add Stems" was ticked): browser SHIFT + hold B1 on a previewed file, Sample screen
# SHIFT + hold B3 on a pad. The engine and model stay in autorun/stems; the hook loads last, after
# SampQOL, so its screen copy sees every other drawing.
if [ -n "$HS_PRELOAD" ] && [ -f "$DIR/stems/hs-stems-ui.so" ] && cp "$DIR/stems/hs-stems-ui.so" /tmp/hs-stems-ui.so; then
    chmod 644 /tmp/hs-stems-ui.so
    export HS_STEMS_DIR="$DIR/stems"
    HS_POSTLOAD="$HS_POSTLOAD:/tmp/hs-stems-ui.so"
fi 2>/dev/null
# HS Remote (only if the card has autorun/hs/remote.on; the installer writes it when "HS Remote" is ticked).
# Control: ctrl-hook turns the HS Remote app's USB MIDI SysEx into button, knob and pad presses. It goes
# straight after hs-flavor, before SampQOL. Screen: hs-screen streams the screen on the USB network
# (TCP 8091 for the app, HTTP 8092 /view for a browser). It loads very last, after every hook that draws.
if [ -n "$HS_PRELOAD" ] && [ -f "$HS/remote.on" ]; then
    if cp "$HS/ctrl-hook.so" /tmp/ctrl-hook.so; then
        chmod 644 /tmp/ctrl-hook.so
        HS_PRELOAD="/tmp/hs-flavor.so:/tmp/ctrl-hook.so:${HS_PRELOAD#/tmp/hs-flavor.so:}"
    fi
    if cp "$HS/hs-screen.so" /tmp/hs-screen.so; then
        chmod 644 /tmp/hs-screen.so
        HS_POSTLOAD="$HS_POSTLOAD:/tmp/hs-screen.so"
    fi
fi 2>/dev/null
