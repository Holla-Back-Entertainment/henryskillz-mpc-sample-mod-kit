# HS Clock Probe

Opt-in engineering diagnostic for MPC OS 3.10.1 or later. It passes stereo audio through at unity, has zero declared latency and captures host timing on request. The capture is per instance and is cleared on plugin reset. The SDK queries its usual transport once per callback. On a Capture rising edge the diagnostic makes an additional supported `audioMasterGetTime` request to preserve the raw flags and fields.

## Build and verify

From this directory, set `sdk` to the absolute SDK directory. The audited SDK revision is `febd2ca5bd9eb16c4a412837196e145566bc981b` with local build, wrapper and simulator edits. The probe uses the SDK header and does not add an SDK patch.

```sh
python3 "$sdk/tools/build.py" "$PWD" --target all --toolchain zig
c++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I"$sdk/framework" src/HSClockProbe.cpp tests/check_probe.cpp -o build/check-probe
build/check-probe
"$sdk/.sdk-tools/host_sim" build/native/hs-clock-probe.dylib test --seconds 3 --block 32 --wav build/probe-test.wav
"$sdk/.sdk-tools/host_sim" build/native/hs-clock-probe.dylib test --seconds 3 --block 512 --playing
```

The C++ check injects synthetic timing at the SDK ABI. It covers positive tempo, negative PPQ, sample-position precision, flags, missing data, capture hold and reset, and stereo passthrough in and out of place. The simulator also supplies synthetic timing.

## Hardware review

After approving a test-device installation, copy the built folder `Henry Skillz - VST - HS Clock Probe` into `VST2 Plugins` on a test drive. Enable External Plugin Support in **Preferences → Enhancements (Beta)**. Use a disposable project. Insert **HS Clock Probe** on a stereo track with a signal. Begin with Capture off, then switch it on and read **Capture #** to confirm a new snapshot. Switch it off long enough for an audio callback before the next capture. The remaining controls show frozen values. Their knob positions do not represent the measured values. If the host does not refresh displayed text, reopen the page and record the behavior.

Record device, firmware, plugin build hash, sample rate, frames, capture number, raw flags, observed BPM, PPQ, sample position, playing/changed bits, meter and loop bounds. A returned timing struct with a clear Playing bit shows the raw bit state. Verify that it transitions with actual transport before interpreting it as a reliable stop indicator. Treat an unflagged BPM, PPQ, loop or meter as unavailable.

Capture with at least two tempos, both play and stop, and two instances on the same project timeline. Note whether the host stops calling the effect on stop or bypass. Check sequence loop, seek and rendering separately where supported. This manual snapshot build can establish field availability and units. Sample or block alignment and transient loop/seek qualification require a trace or independent timing reference after the initial device review. Remove the diagnostic from the disposable project and test drive after data collection.

This diagnostic has a separate UID, `H3sD`. It is a local development build and is excluded from release packaging. It enables no host sync or MIDI in any effect. MPC Sample uses a separate integration path.

## Block trace in v1.1.0

On the **TRACE** tab, switch **Trace** on to record up to 4,096 consecutive callbacks, about 11.9 seconds at 44.1 kHz and 128 frames. Switching off freezes a partial trace. Switching on again starts a fresh trace. After the trace ends, reopen the editor to refresh readouts. Set **Trace Row** to inspect a recorded block, starting at zero. **First Backstep** displays the first row where host PPQ decreased across two consecutive playing blocks. Inspect that row and its predecessor to distinguish a configured wrap from a seek performed during the trace. Raw flags include the playing and changed bits.

To compare two inserts, put them in series, play a nonrepeating stereo signal and arm both within one trace window. Match rows by audio hash, then compare their raw PPQ, sample position and frame count. Repeated or silent audio produces repeated hashes. Use an independent recorded reference for phase accuracy, and use unique hashes in both traces for matching. The hash is computed from the input samples and the probe retains no raw audio. Trace data stays in memory and is cleared on reset. The code adds one raw SDK timing query per traced block and suspends trace work at capacity.

For the 90 BPM test, generate a disposable stereo WAV with `python3 tests/make_reference.py build/trace-reference-90bpm.wav`. It contains sixteen left-channel reference markers, exactly 29,400 samples apart at 44.1 kHz, with quiet non-repeating material on both channels. Place its first sample at bar 1 in a 90 BPM sequence, with warp disabled and both probes in series. The source WAV gives a reference grid. For independent phase evidence, compare the trace against measured audio marker locations from playback and record the routing and any processing offset. Merely matching the host's PPQ against its own sample-position field does not establish audio alignment.

In v1.2.0, **Trace View** selects the manual row, the row immediately **Before** or **After** the first PPQ backstep, or the first **Marker** row. **Shown Row** identifies the resolved row. **Marker Offset** is the zero-based sample offset of the strongest positive left input sample above 0.125 in that block. Use it only with the dedicated reference signal. The test package includes the generated WAV under `Content`.

In v1.3.0, **Trace Start** selects **Now**, **Play**, or **Backstep**. Set both serial probes to **Play** and arm them while the transport is stopped. Confirm **Armed** on both before starting playback. Both capture row zero on their observed stopped-to-playing transition. Alternatively, **Backstep** arms during playback and starts on a decreasing valid PPQ. Confirm the triggers resolve to the same event by comparing audio hashes for a non-repeating marker and comparing the block position. Treat unmatched hashes as separate blocks. Changing Trace Start takes effect the next time Trace is armed.

In v1.4.0, **Before** selects the last playing, PPQ-valid row before a backstep even if one or more callbacks reported stopped or invalid timing in between. **After** selects the first playing row at the lower position. **Gap Blocks** counts the intervening rows and **Edge Flags** displays the raw flags on the callback immediately preceding **After**. Manual **Trace Row** is on the PROBE tab. This is a diagnostic correlation and does not attribute a gap to a specific transport action without the test context.
