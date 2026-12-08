// Diagnostic effect. Audio passes through. Capture samples the host on a rising edge.
#include "mpc_plugin.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

class HSClockProbe : public mpc::Plugin {
    enum {
        kCapture = 1, kCaptureNumber, kFlags, kTempo, kBeat, kPlaying, kChanged,
        kSamplePos, kRate, kFrames, kMeter, kLoopStart, kLoopEnd,
        kTrace, kTraceRow, kTraceCount, kTraceJump, kTraceFlags, kTraceBpm,
        kTraceBeat, kTraceSample, kTraceFrames, kTraceAudio,
        kTraceView, kShownRow, kMarkerOffset, kTraceTrigger, kTraceState, kGapBlocks, kEdgeFlags
    };
    struct Snapshot {
        double bpm, beat, samplePos, rate, loopStart, loopEnd;
        uint32_t number, flags, frames, returned;
        int32_t numerator, denominator;
    };
    template <typename Record> class AtomicRecord {
        static constexpr size_t kWords = sizeof(Record) / sizeof(uint32_t);
        static_assert(sizeof(Record) == kWords * sizeof(uint32_t));
        static_assert(std::atomic<uint32_t>::is_always_lock_free);
        std::atomic<uint32_t> revision_{0};
        std::array<std::atomic<uint32_t>, kWords> words_{};

    public:
        void publish(const Record& record)
        {
            std::array<uint32_t, kWords> words;
            std::memcpy(words.data(), &record, sizeof record);
            // SC ordering brackets independently atomic words. Readers try once.
            const auto writing = revision_.load() + 1;
            revision_.store(writing);
            for (size_t i = 0; i < kWords; ++i) words_[i].store(words[i]);
            revision_.store(writing + 1);
        }

        bool read(Record& record) const
        {
            const uint32_t before = revision_.load();
            if (before & 1u) return false;
            std::array<uint32_t, kWords> words;
            for (size_t i = 0; i < kWords; ++i) words[i] = words_[i].load();
            if (before != revision_.load()) return false;
            std::memcpy(&record, words.data(), sizeof record);
            return true;
        }
    };

    struct TraceRow {
        double bpm, beat, samplePos;
        uint32_t flags, frames, audio, returned, markerOffset, reserved;
    };
    static constexpr uint32_t kTraceCapacity = 4096;
    AtomicRecord<Snapshot> snapshot_;
    std::array<AtomicRecord<TraceRow>, kTraceCapacity> trace_{};
    std::atomic<uint32_t> traceGeneration_{0}, traceCount_{0}, firstBackstep_{0}, firstMarker_{0};
    uint32_t captureNumber_ = 0, traceIndex_ = 0;
    bool previousCapture_ = false, previousTrace_ = false, traceActive_ = false;
    uint32_t previousPlayingRow_ = 0;
    double previousPlayingBeat_ = 0;
    std::atomic<uint32_t> firstBefore_{0};
    enum class Trigger { Now, Play, Wrap };
    Trigger waitingFor_ = Trigger::Now;
    bool transportKnown_ = false, wasPlaying_ = false, hadBeat_ = false;
    double priorBeat_ = 0;
    std::atomic<uint32_t> traceState_{0};

    bool triggered(const mpc::Transport& transport) const
    {
        if (waitingFor_ == Trigger::Play)
            return transportKnown_ && !wasPlaying_ && transport.valid && transport.playing;
        return hadBeat_ && wasPlaying_ && transport.valid && transport.playing &&
               transport.ppqValid && std::isfinite(transport.ppqPos) && transport.ppqPos < priorBeat_;
    }


    static uint32_t audioFingerprint(const mpc::ProcessContext& ctx)
    {
        uint32_t hash = 2166136261u;
        for (int channel = 0; channel < ctx.numInputs; ++channel) {
            const auto* input = ctx.inputs ? ctx.inputs[channel] : nullptr;
            for (int i = 0; i < ctx.numFrames; ++i) {
                uint32_t bits = 0;
                if (input) std::memcpy(&bits, input + i, sizeof bits);
                hash = (hash ^ bits) * 16777619u;
            }
        }
        return hash;
    }

    void clearTrace()
    {
        const auto generation = traceGeneration_.load();
        traceGeneration_.store(generation + 1);
        traceCount_.store(0);
        firstBackstep_.store(0);
        firstMarker_.store(0);
        traceIndex_ = 0;
        firstBefore_.store(0);
        previousPlayingRow_ = 0;
        previousPlayingBeat_ = 0;
        traceGeneration_.store(generation + 2);
    }

    void recordTrace(const Snapshot& s, const mpc::ProcessContext& ctx)
    {
        uint32_t markerOffset = 0;
        const auto* left = ctx.inputs && ctx.numInputs ? ctx.inputs[0] : nullptr;
        if (left) {
            float peak = 0.125f;
            for (uint32_t i = 0; i < s.frames; ++i) {
                if (left[i] > peak) {
                    peak = left[i];
                    markerOffset = i + 1;
                }
            }
        }
        const TraceRow row{s.bpm, s.beat, s.samplePos, s.flags, s.frames,
                           audioFingerprint(ctx), s.returned, markerOffset, 0};
        if (markerOffset && !firstMarker_.load()) firstMarker_.store(traceIndex_ + 1);
        constexpr auto playingBeat = kVstTransportPlaying | kVstPpqPosValid;
        const bool playing = row.returned && (row.flags & playingBeat) == playingBeat &&
                             std::isfinite(row.beat);
        const bool backstep = playing && previousPlayingRow_ && row.beat < previousPlayingBeat_ &&
                              !firstBackstep_.load();
        trace_[traceIndex_].publish(row);
        if (backstep) {
            firstBefore_.store(previousPlayingRow_);
            firstBackstep_.store(traceIndex_ + 1);
        }
        if (playing) {
            previousPlayingRow_ = traceIndex_ + 1;
            previousPlayingBeat_ = row.beat;
        }
        traceCount_.store(++traceIndex_);
        if (traceIndex_ == kTraceCapacity) {
            traceActive_ = false;
            traceState_.store(3);
        }
    }

    Snapshot capture(const mpc::ProcessContext& ctx)
    {
        Snapshot s{};
        s.frames = static_cast<uint32_t>(ctx.numFrames);
        s.rate = ctx.sampleRate;
        // The SDK also fetches its per-block Transport. This opt-in query happens
        // only for a snapshot or armed trace and preserves the raw ABI fields.
        constexpr auto mask = kVstTempoValid | kVstPpqPosValid |
                              kVstCyclePosValid | kVstTimeSigValid;
        const auto value = host_ && effect_ ? host_(effect_, audioMasterGetTime, 0, mask, nullptr, 0.0f) : 0;
        if (const auto* time = reinterpret_cast<const VstTimeInfo*>(value)) {
            s.returned = 1;
            s.flags = static_cast<uint32_t>(time->flags);
            s.bpm = time->tempo;
            s.beat = time->ppqPos;
            s.samplePos = time->samplePos;
            s.loopStart = time->cycleStartPos;
            s.loopEnd = time->cycleEndPos;
            s.numerator = time->timeSigNumerator;
            s.denominator = time->timeSigDenominator;
        }
        return s;
    }

    static mpc::PluginInfo info()
    {
        mpc::PluginInfo i;
        i.name = "HS Clock Probe";
        i.vendor = "Henry Skillz";
        i.uniqueId = MPC_FOURCC('H', '3', 's', 'D');
        i.version = 1040;
        i.isInstrument = false;
        i.numInputs = i.numOutputs = 2;
        return i;
    }

public:
    HSClockProbe() : mpc::Plugin(info())
    {
        addParam(mpc::floatParam("load", "Load", 0, 1, 0));
        addParam(mpc::boolParam("capture", "Capture", false));
        const auto addReadouts = [this](const auto& fields) {
            for (const auto& field : fields) {
                auto p = mpc::floatParam(field[0], field[1], 0, 1, 0);
                p.automatable = false;
                addParam(p);
            }
        };
        addReadouts(std::array<std::array<const char*, 2>, 12>{{
                 {{"take", "Capture #"}}, {{"flags", "Host Flags"}}, {{"bpm", "Host BPM"}},
                 {{"ppq", "Host PPQ"}}, {{"play", "Playing Bit"}}, {{"change", "Changed Bit"}},
                 {{"sample", "Sample Pos"}}, {{"rate", "Audio Rate"}}, {{"frames", "Frames"}},
                 {{"meter", "Meter"}}, {{"loopa", "Loop Start"}}, {{"loopb", "Loop End"}}
             }});
        addParam(mpc::boolParam("trace", "Trace", false));
        addParam(mpc::intParam("row", "Trace Row", 0, kTraceCapacity - 1, 0));
        addReadouts(std::array<std::array<const char*, 2>, 8>{{
            {{"rows", "Trace Count"}}, {{"back", "First Backstep"}}, {{"tflags", "Trace Flags"}},
            {{"tbpm", "Trace BPM"}}, {{"tppq", "Trace PPQ"}}, {{"tpos", "Trace Pos"}},
            {{"tframes", "Trace Frames"}}, {{"taudio", "Audio Hash"}}
        }});
        addParam(mpc::choiceParam("tview", "Trace View", {"Row", "Before", "After", "Marker"}, 0));
        addReadouts(std::array<std::array<const char*, 2>, 2>{{
            {{"shown", "Shown Row"}}, {{"marker", "Marker Offset"}}
        }});
        addParam(mpc::choiceParam("trigger", "Trace Start", {"Now", "Play", "Backstep"}, 0));
        addReadouts(std::array<std::array<const char*, 2>, 3>{{
            {{"tstate", "Trace State"}}, {{"gap", "Gap Blocks"}}, {{"edge", "Edge Flags"}}
        }});
    }

    void reset() override
    {
        previousCapture_ = getBool(kCapture);
        captureNumber_ = 0;
        snapshot_.publish(Snapshot{});
        previousTrace_ = getBool(kTrace);
        traceActive_ = false;
        waitingFor_ = Trigger::Now;
        transportKnown_ = wasPlaying_ = hadBeat_ = false;
        traceState_.store(0);
        clearTrace();
    }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numFrames <= 0) return;
        const bool trigger = getBool(kCapture);
        const bool take = trigger && !previousCapture_;
        const bool trace = getBool(kTrace);
        if (trace && !previousTrace_) {
            clearTrace();
            waitingFor_ = static_cast<Trigger>(getInt(kTraceTrigger));
            traceActive_ = waitingFor_ == Trigger::Now;
            traceState_.store(traceActive_ ? 2 : 1);
        }
        if (!trace && previousTrace_) {
            traceActive_ = false;
            waitingFor_ = Trigger::Now;
            traceState_.store(traceIndex_ ? 3 : 0);
        } else if (trace && waitingFor_ != Trigger::Now && triggered(ctx.transport)) {
            waitingFor_ = Trigger::Now;
            traceActive_ = true;
            traceState_.store(2);
        }
        transportKnown_ = ctx.transport.valid;
        wasPlaying_ = transportKnown_ && ctx.transport.playing;
        hadBeat_ = transportKnown_ && ctx.transport.ppqValid && std::isfinite(ctx.transport.ppqPos);
        priorBeat_ = ctx.transport.ppqPos;
        if (take || traceActive_) {
            auto s = capture(ctx);
            if (take) {
                s.number = ++captureNumber_;
                snapshot_.publish(s);
            }
            if (traceActive_) recordTrace(s, ctx);
        }
        previousCapture_ = trigger;
        previousTrace_ = trace;

        for (int channel = 0; channel < ctx.numOutputs; ++channel) {
            auto* output = ctx.outputs[channel];
            const auto* input = ctx.inputs ? ctx.inputs[channel] : nullptr;
            if (!output || output == input) continue;
            if (input) std::memmove(output, input, static_cast<size_t>(ctx.numFrames) * sizeof(float));
            else std::fill_n(output, ctx.numFrames, 0.0f);
        }
    }

    bool formatValue(int index, float, std::string& out) override
    {
        if (index <= kCapture || index == kTrace || index == kTraceRow || index == kTraceView || index == kTraceTrigger) return false;
        if (index >= kTraceCount) return formatTrace(index, out);
        Snapshot s{};
        if (!snapshot_.read(s)) { out = "Busy"; return true; }
        if (!s.number) { out = "Uncaptured"; return true; }

        char text[32];
        const auto show = [&](double value, bool valid) {
            if (!valid) out = "Unavailable";
            else if (!std::isfinite(value)) out = "Nonfinite";
            else {
                std::snprintf(text, sizeof text, "%.12g", value);
                out = text;
            }
        };
        switch (index) {
        case kCaptureNumber: show(s.number, true); break;
        case kFlags:
            if (!s.returned) out = "No host data";
            else { std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(s.flags)); out = text; }
            break;
        case kTempo: show(s.bpm, s.flags & kVstTempoValid); break;
        case kBeat: show(s.beat, s.flags & kVstPpqPosValid); break;
        case kPlaying: show(!!(s.flags & kVstTransportPlaying), s.returned); break;
        case kChanged: show(!!(s.flags & kVstTransportChanged), s.returned); break;
        case kSamplePos: show(s.samplePos, s.returned); break;
        case kRate: show(s.rate, true); break;
        case kFrames: show(s.frames, true); break;
        case kMeter:
            if (!(s.flags & kVstTimeSigValid)) out = "Unavailable";
            else { std::snprintf(text, sizeof text, "%d/%d", s.numerator, s.denominator); out = text; }
            break;
        case kLoopStart: show(s.loopStart, s.flags & kVstCyclePosValid); break;
        case kLoopEnd: show(s.loopEnd, s.flags & kVstCyclePosValid); break;
        default: return false;
        }
        return true;
    }

private:
    bool formatTrace(int index, std::string& out) const
    {
        if (index == kTraceState) {
            static const char* const names[] = {"Idle", "Armed", "Recording", "Captured"};
            out = names[traceState_.load()];
            return true;
        }
        const auto generation = traceGeneration_.load();
        const auto count = traceCount_.load();
        if (index == kTraceCount) { out = std::to_string(count); return true; }
        if (index == kTraceJump) {
            const auto row = firstBackstep_.load();
            out = row ? std::to_string(row - 1) : "None";
            return true;
        }
        if (index == kGapBlocks || index == kEdgeFlags) {
            const auto after = firstBackstep_.load();
            const auto before = firstBefore_.load();
            if (!before || after <= before || after > count) { out = "No event"; return true; }
            TraceRow edge{};
            if ((generation & 1u) || !trace_[after - 2].read(edge) || generation != traceGeneration_.load()) {
                out = "Busy";
                return true;
            }
            if (index == kGapBlocks) out = std::to_string(after - before - 1);
            else if (!edge.returned) out = "No host data";
            else {
                char text[16];
                std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(edge.flags));
                out = text;
            }
            return true;
        }
        uint32_t selected = static_cast<uint32_t>(getInt(kTraceRow));
        const auto view = getInt(kTraceView);
        if (view) {
            const auto after = firstBackstep_.load();
            const auto event = view == 3 ? firstMarker_.load() :
                               view == 1 && after ? firstBefore_.load() : after;
            if (!event) { out = "No event"; return true; }
            selected = event - 1;
        }
        if (selected >= count) { out = "Uncaptured"; return true; }
        TraceRow row{};
        if ((generation & 1u) || !trace_[selected].read(row) || generation != traceGeneration_.load()) {
            out = "Busy";
            return true;
        }
        char text[32];
        const auto number = [&](double value, bool valid) {
            if (!valid) out = "Unavailable";
            else if (!std::isfinite(value)) out = "Nonfinite";
            else { std::snprintf(text, sizeof text, "%.12g", value); out = text; }
        };
        switch (index) {
        case kTraceFlags:
            if (!row.returned) out = "No host data";
            else { std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(row.flags)); out = text; }
            break;
        case kTraceBpm: number(row.bpm, row.flags & kVstTempoValid); break;
        case kTraceBeat: number(row.beat, row.flags & kVstPpqPosValid); break;
        case kTraceSample: number(row.samplePos, row.returned); break;
        case kTraceFrames: number(row.frames, true); break;
        case kShownRow: number(selected, true); break;
        case kMarkerOffset:
            if (row.markerOffset) number(row.markerOffset - 1, true);
            else out = "None";
            break;
        case kTraceAudio:
            std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(row.audio));
            out = text;
            break;
        default: return false;
        }
        return true;
    }

};

MPC_PLUGIN_ENTRY(HSClockProbe)
