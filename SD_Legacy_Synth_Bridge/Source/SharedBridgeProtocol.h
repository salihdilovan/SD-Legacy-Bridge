#pragma once
#include <windows.h>
#include <cstdint>

struct SharedMidiMsg { int32_t sampleOffset; uint8_t data[4]; };
struct SharedBridgeMemory {
    volatile LONG active, hostReady, showEditor, reloadRequested, unloadRequested, programIndex, numPrograms;
    volatile LONG chunkReq, chunkSize;
    uint64_t dawOwnerHwnd;
    double sampleRate, bpm, ppqPos, samplePos;
    int32_t blockSize, numChannels, midiCount, isPlaying, timeSigNum, timeSigDen;
    SharedMidiMsg midiEvents[256]; wchar_t dllPath[512]; char programNames[128][64];
    float audioIn[2][4096], audioOut[2][4096];
    uint8_t chunkData[8388608];
};

