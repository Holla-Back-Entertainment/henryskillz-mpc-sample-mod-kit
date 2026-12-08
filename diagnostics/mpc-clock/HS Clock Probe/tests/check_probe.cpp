#include "mpc_vst2_abi.h"
#include <array>
#include <cassert>
#include <cstring>

extern "C" AEffect* VSTPluginMain(audioMasterCallback);

static VstTimeInfo timeInfo{};
static bool provideTime = true;
static unsigned queries;

static VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    if (opcode == audioMasterVersion) return 2400;
    if (opcode != audioMasterGetTime) return 0;
    ++queries;
    return provideTime ? reinterpret_cast<VstIntPtr>(&timeInfo) : 0;
}

int main()
{
    auto* effect = VSTPluginMain(host);
    assert(effect);
    const auto dispatch = [=](VstInt32 opcode, VstInt32 index = 0,
                              VstIntPtr value = 0, void* ptr = nullptr, float opt = 0) {
        return effect->dispatcher(effect, opcode, index, value, ptr, opt);
    };
    const auto expect = [&](int index, const char* expected) {
        char text[64]{};
        dispatch(effGetParamDisplay, index, 0, text);
        assert(std::strcmp(text, expected) == 0);
    };

    dispatch(effOpen);
    dispatch(effSetSampleRate, 0, 0, nullptr, 48000);
    dispatch(effSetBlockSize, 0, 64);
    dispatch(effMainsChanged, 0, 1);
    expect(2, "Uncaptured");

    std::array<float, 64> left{}, right{}, outLeft{}, outRight{};
    left[0] = .25f;
    right[63] = -.5f;
    float* inputs[]{left.data(), right.data()};
    float* outputs[]{outLeft.data(), outRight.data()};
    const auto process = [&] { effect->processReplacing(effect, inputs, outputs, 64); };
    timeInfo.flags = kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying |
                     kVstTransportChanged | kVstCyclePosValid | kVstTimeSigValid;
    timeInfo.tempo = 133.25;
    timeInfo.ppqPos = -2.125;
    timeInfo.samplePos = 16777217;
    timeInfo.cycleStartPos = -4;
    timeInfo.cycleEndPos = 16;
    timeInfo.timeSigNumerator = 7;
    timeInfo.timeSigDenominator = 8;

    effect->setParameter(effect, 1, 1);
    process();
    assert(queries == 2);
    assert(outLeft == left && outRight == right);
    expect(2, "1");
    expect(4, "133.25");
    expect(5, "-2.125");
    expect(6, "1");
    expect(7, "1");
    expect(8, "16777217");
    expect(9, "48000");
    expect(10, "64");
    expect(11, "7/8");
    expect(12, "-4");
    expect(13, "16");

    timeInfo.tempo = 110;
    process();
    assert(queries == 3);
    expect(4, "133.25");
    effect->setParameter(effect, 1, 0);
    process();
    timeInfo.flags = 0;
    effect->setParameter(effect, 1, 1);
    outputs[0] = inputs[0];
    outputs[1] = inputs[1];
    process();
    assert(left[0] == .25f && right[63] == -.5f);
    expect(2, "2");
    expect(3, "0x00000000");
    expect(4, "Unavailable");
    expect(5, "Unavailable");
    expect(6, "0");

    effect->setParameter(effect, 1, 0);
    process();
    provideTime = false;
    effect->setParameter(effect, 1, 1);
    process();
    expect(2, "3");
    expect(3, "No host data");
    expect(6, "Unavailable");
    expect(8, "Unavailable");
    dispatch(effMainsChanged, 0, 0);
    dispatch(effMainsChanged, 0, 1);
    process();
    expect(2, "Uncaptured");
    // Trace a playing backstep, a tempo change and missing host data.
    provideTime = true;
    timeInfo.flags = kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying;
    timeInfo.tempo = 180;
    timeInfo.ppqPos = 15.999;
    timeInfo.samplePos = 235185;
    effect->setParameter(effect, 14, 1);
    process();
    timeInfo.ppqPos = 4.0;
    timeInfo.samplePos = 58800;
    process();
    expect(16, "2");
    expect(17, "1");
    effect->setParameter(effect, 24, 1.0f / 3);
    expect(25, "0");
    expect(20, "15.999");
    effect->setParameter(effect, 24, 2.0f / 3);
    expect(25, "1");
    expect(20, "4");
    effect->setParameter(effect, 24, 1);
    expect(25, "0");
    expect(26, "0");
    effect->setParameter(effect, 24, 0);
    expect(19, "180");
    expect(20, "15.999");
    expect(21, "235185");
    effect->setParameter(effect, 15, 1.0f / 4095);
    expect(20, "4");
    expect(21, "58800");
    expect(22, "64");
    char firstHash[64]{}, secondHash[64]{};
    dispatch(effGetParamDisplay, 23, 0, firstHash);
    effect->setParameter(effect, 15, 0);
    dispatch(effGetParamDisplay, 23, 0, secondHash);
    assert(std::strlen(firstHash) == 8 && std::strcmp(firstHash, secondHash) == 0);
    timeInfo.tempo = 90;
    process();
    provideTime = false;
    process();
    effect->setParameter(effect, 15, 2.0f / 4095);
    expect(19, "90");
    effect->setParameter(effect, 15, 3.0f / 4095);
    expect(18, "No host data");
    expect(20, "Unavailable");
    expect(16, "4");

    effect->setParameter(effect, 14, 0);
    process();
    expect(16, "4");
    effect->setParameter(effect, 14, 1);
    const unsigned beforeTrace = queries;
    for (int block = 0; block < 4098; ++block) process();
    assert(queries - beforeTrace == 4098 + 4096);
    expect(16, "4096");
    expect(17, "None");
    effect->setParameter(effect, 15, 1);
    expect(22, "64");
    dispatch(effMainsChanged, 0, 0);
    dispatch(effMainsChanged, 0, 1);
    process();
    expect(16, "0");
    expect(22, "Uncaptured");

    // Wait through stopped blocks and start on the first verified playing block.
    provideTime = true;
    timeInfo.flags = kVstTempoValid | kVstPpqPosValid;
    effect->setParameter(effect, 14, 0);
    process();
    effect->setParameter(effect, 27, .5f);
    effect->setParameter(effect, 14, 1);
    process();
    expect(28, "Armed");
    expect(16, "0");
    provideTime = false;
    process();
    provideTime = true;
    process();
    timeInfo.flags |= kVstTransportPlaying;
    timeInfo.ppqPos = 1;
    process();
    expect(28, "Recording");
    expect(16, "1");
    effect->setParameter(effect, 15, 0);
    expect(20, "1");

    // A playing backstep starts a second trace, with the new position at row 0.
    effect->setParameter(effect, 14, 0);
    process();
    effect->setParameter(effect, 27, 1);
    effect->setParameter(effect, 14, 1);
    timeInfo.ppqPos = 15.999;
    process();
    expect(28, "Armed");
    expect(16, "0");
    timeInfo.ppqPos = 0;
    process();
    expect(28, "Recording");
    expect(16, "1");
    expect(20, "0");

    effect->setParameter(effect, 14, 0);
    process();
    effect->setParameter(effect, 27, 0);
    effect->setParameter(effect, 14, 1);
    timeInfo.ppqPos = 9.5;
    process();
    provideTime = false;
    process();
    provideTime = true;
    timeInfo.flags = kVstTransportChanged;
    process();
    timeInfo.flags |= kVstTempoValid | kVstPpqPosValid | kVstTransportPlaying;
    timeInfo.ppqPos = 8;
    process();
    expect(17, "3");
    expect(29, "2");
    expect(30, "0x00000001");
    effect->setParameter(effect, 24, 1.0f / 3);
    expect(25, "0");
    expect(20, "9.5");
    effect->setParameter(effect, 24, 2.0f / 3);
    expect(25, "3");
    expect(20, "8");
    expect(18, "0x00000603");
    dispatch(effMainsChanged, 0, 0);
    dispatch(effClose);
}
