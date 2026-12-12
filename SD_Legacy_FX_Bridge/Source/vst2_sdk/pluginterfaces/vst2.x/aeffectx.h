#pragma once
#include "aeffect.h"

struct VstEvent { VstInt32 type, byteSize, deltaFrames, flags; char data[16]; };
struct VstEvents { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[2]; };
struct VstMidiEvent { VstInt32 type, byteSize, deltaFrames, flags, noteLength, noteOffset; char midiData[4]; char detune, noteOffVelocity, reserved1, reserved2; };
struct VstMidiSysexEvent { VstInt32 type, byteSize, deltaFrames, flags, dumpBytes; VstIntPtr resvd1; char* sysexDump; VstIntPtr resvd2; };
struct VstTimeInfo { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos; VstInt32 timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; };
struct VstPinProperties { char label[64]; VstInt32 flags, arrangementType; char shortLabel[8]; char future[48]; };
struct VstParameterProperties { float stepFloat, smallStepFloat, largeStepFloat; char label[64]; VstInt32 flags, minInteger, maxInteger, stepInteger, largeStepInteger; char shortLabel[8]; VstInt16 displayIndex, category; char categoryLabel[24]; char future[128]; };
struct VstSpeakerProperties { float azimuth, elevation, radius, reserved; char name[64]; VstInt32 type; char future[28]; };
struct VstSpeakerArrangement { VstInt32 type, numChannels; VstSpeakerProperties speakers[8]; };
struct VstPatchChunkInfo { VstInt32 version, pluginUniqueID, pluginVersion, numElements; char future[48]; };
struct MidiProgramName { VstInt32 thisProgramIndex; char name[64]; char midiProgram, midiBankMsb, midiBankLsb, reserved; VstInt32 parentCategoryIndex, flags; };
struct MidiProgramCategory { VstInt32 thisCategoryIndex; char name[64]; VstInt32 parentCategoryIndex, flags; };
struct MidiKeyName { VstInt32 thisProgramIndex, thisKeyNumber; char keyName[64]; VstInt32 reserved, flags; };

enum VstEventTypes { kVstMidiType = 1, kVstSysExType = 6 };
enum VstMidiEventFlags { kVstMidiEventIsRealtime = 1 << 0 };
enum VstPinPropertiesFlags { kVstPinIsActive = 1 << 0, kVstPinIsStereo = 1 << 1, kVstPinUseSpeaker = 1 << 2 };
enum VstParameterFlags { kVstParameterIsSwitch = 1 << 0, kVstParameterUsesIntegerMinMax = 1 << 1, kVstParameterUsesFloatStep = 1 << 2, kVstParameterUsesIntStep = 1 << 3, kVstParameterSupportsDisplayIndex = 1 << 4, kVstParameterSupportsDisplayCategory = 1 << 5, kVstParameterCanRamp = 1 << 6 };

enum VstTimeInfoFlags {
    kVstTransportChanged = 1, kVstTransportPlaying = 1 << 1, kVstTransportCycleActive = 1 << 2,
    kVstTransportRecording = 1 << 3, kVstAutomationWriting = 1 << 6, kVstAutomationReading = 1 << 7,
    kVstNanosValid = 1 << 8, kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10,
    kVstBarsValid = 1 << 11, kVstCyclePosValid = 1 << 12, kVstTimeSigValid = 1 << 13,
    kVstSmpteValid = 1 << 14, kVstClockValid = 1 << 15
};

enum VstSmpteFrameRate {
    kVstSmpte24fps = 0, kVstSmpte25fps = 1, kVstSmpte2997fps = 2, kVstSmpte30fps = 3,
    kVstSmpte2997dfps = 4, kVstSmpte30dfps = 5, kVstSmpteFilm16mm = 6, kVstSmpteFilm35mm = 7,
    kVstSmpte239fps = 10, kVstSmpte249fps = 11, kVstSmpte599fps = 12, kVstSmpte60fps = 13
};

enum VstPlugCategory {
    kPlugCategUnknown = 0, kPlugCategEffect, kPlugCategSynth, kPlugCategAnalysis,
    kPlugCategMastering, kPlugCategSpacializer, kPlugCategRoomFx, kPlugSurroundFx,
    kPlugCategRestoration, kPlugCategOfflineProcess, kPlugCategShell, kPlugCategGenerator, kPlugCategMaxCount
};

enum VstProcessPrecision { kVstProcessPrecision32 = 0, kVstProcessPrecision64 };
enum VstPanLawType { kLinearPanLaw = 0, kEqualPowerPanLaw };

enum VstSpeakerArrangementType {
    kSpeakerArrUserDefined = -2, kSpeakerArrEmpty = -1, kSpeakerArrMono = 0, kSpeakerArrStereo,
    kSpeakerArrStereoSurround, kSpeakerArrStereoCenter, kSpeakerArrStereoSide, kSpeakerArrStereoCLfe,
    kSpeakerArr30Cine, kSpeakerArr30Music, kSpeakerArr31Cine, kSpeakerArr31Music,
    kSpeakerArr40Cine, kSpeakerArr40Music, kSpeakerArr41Cine, kSpeakerArr41Music,
    kSpeakerArr50, kSpeakerArr51, kSpeakerArr60Cine, kSpeakerArr60Music,
    kSpeakerArr61Cine, kSpeakerArr61Music, kSpeakerArr70Cine, kSpeakerArr70Music,
    kSpeakerArr71Cine, kSpeakerArr71Music, kSpeakerArr80Cine, kSpeakerArr80Music,
    kSpeakerArr81Cine, kSpeakerArr81Music, kSpeakerArr102,
    kSpeakerArr71CineSideFill = kSpeakerArr71Cine, kSpeakerArr71MusicSideFill = kSpeakerArr71Music
};

enum VstSpeakerType {
    kSpeakerUndefined = 0x7fffffff, kSpeakerM = 0, kSpeakerL, kSpeakerR, kSpeakerC, kSpeakerLfe,
    kSpeakerLs, kSpeakerRs, kSpeakerLc, kSpeakerRc, kSpeakerS, kSpeakerCs = kSpeakerS,
    kSpeakerSl, kSpeakerSr, kSpeakerTm, kSpeakerTfl, kSpeakerTfc, kSpeakerTfr,
    kSpeakerTrl, kSpeakerTrc, kSpeakerTrr, kSpeakerLfe2
};


#define audioMasterCloseWindow 5000
#define audioMasterGetNextPlug 5001
#define audioMasterGetOutputSpeakerArrangement 5002
#define audioMasterGetParameterQuantization 5003
#define audioMasterGetPreviousPlug 5004
#define audioMasterNeedIdle 5005
#define audioMasterOpenWindow 5006
#define audioMasterPinConnected 5007
#define audioMasterSetIcon 5008
#define audioMasterSetTime 5009
#define audioMasterTempoAt 5010
#define audioMasterWillReplaceOrAccumulate 5011
#define effConnectInput 5012
#define effConnectOutput 5013
#define effectiveRate 5014
#define effectToUse 5015
#define effFlagsNoSoundInStop 5016
#define effIdentify 5017
#define kVstMaxNameLen 5018
