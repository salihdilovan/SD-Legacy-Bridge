#pragma once
#include <stdint.h>
#if defined(_WIN32)
#define VSTCALLBACK __cdecl
#else
#define VSTCALLBACK
#endif
typedef intptr_t VstIntPtr;
typedef int32_t VstInt32;
#define kEffectMagic 0x56737450
struct AEffect;
typedef VstIntPtr (VSTCALLBACK *audioMasterCallback) (AEffect* effect, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt);
typedef VstIntPtr (VSTCALLBACK *AEffectDispatcherProc) (AEffect* effect, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt);
typedef void (VSTCALLBACK *AEffectProcessProc) (AEffect* effect, float** inputs, float** outputs, VstInt32 sampleFrames);
typedef void (VSTCALLBACK *AEffectProcessDoubleProc) (AEffect* effect, double** inputs, double** outputs, VstInt32 sampleFrames);
typedef void (VSTCALLBACK *AEffectSetParameterProc) (AEffect* effect, VstInt32 index, float parameter);
typedef float (VSTCALLBACK *AEffectGetParameterProc) (AEffect* effect, VstInt32 index);
struct AEffect {
    VstInt32 magic;
    AEffectDispatcherProc dispatcher;
    AEffectProcessProc process;
    AEffectSetParameterProc setParameter;
    AEffectGetParameterProc getParameter;
    VstInt32 numPrograms, numParams, numInputs, numOutputs, flags;
    VstIntPtr resvd1, resvd2;
    VstInt32 initialDelay, realQualities, offQualities;
    float ioRatio;
    void* object;
    void* user;
    VstInt32 uniqueID, version;
    AEffectProcessProc processReplacing;
    AEffectProcessDoubleProc processDoubleReplacing;
    char future[56];
};
enum AEffectFlags { effFlagsHasEditor = 1 << 0, effFlagsCanReplacing = 1 << 4, effFlagsIsSynth = 1 << 8, effFlagsProgramChunks = 1 << 5, effFlagsCanDoubleReplacing = 1 << 12 };
enum AEffectOpcodes { effOpen = 0, effClose, effSetProgram, effGetProgram, effSetProgramName, effGetProgramName, effGetParamLabel, effGetParamDisplay, effGetParamName, effSetSampleRate = 10, effSetBlockSize, effMainsChanged, effEditGetRect, effEditOpen, effEditClose, effEditIdle = 19, effGetChunk = 23, effSetChunk, effProcessEvents = 25, effCanBeAutomated, effString2Parameter, effGetProgramNameIndexed = 29, effGetInputProperties = 33, effGetOutputProperties, effGetPlugCategory, effOfflineNotify = 38, effOfflinePrepare, effOfflineRun, effProcessVarIo, effSetSpeakerArrangement, effSetBypass = 44, effGetEffectName, effGetVendorString = 47, effGetProductString, effGetVendorVersion, effVendorSpecific, effCanDo, effGetTailSize, effGetParameterProperties = 56, effGetVstVersion = 58, effEditKeyDown, effEditKeyUp, effSetEditKnobMode, effGetMidiProgramName, effGetCurrentMidiProgram, effGetMidiProgramCategory, effHasMidiProgramsChanged, effGetMidiKeyName, effBeginSetProgram, effEndSetProgram, effGetSpeakerArrangement, effShellGetNextPlugin, effStartProcess, effStopProcess, effSetTotalSampleToProcess, effSetPanLaw, effBeginLoadBank, effBeginLoadProgram, effSetProcessPrecision, effGetNumMidiInputChannels, effGetNumMidiOutputChannels };
enum AudioMasterOpcodes { audioMasterAutomate = 0, audioMasterVersion, audioMasterCurrentId, audioMasterIdle, audioMasterWantMidi = 6, audioMasterGetTime, audioMasterProcessEvents, audioMasterIOChanged = 13, audioMasterSizeWindow = 15, audioMasterGetSampleRate, audioMasterGetBlockSize, audioMasterGetInputLatency, audioMasterGetOutputLatency, audioMasterGetCurrentProcessLevel = 23, audioMasterGetAutomationState, audioMasterOfflineStart, audioMasterOfflineRead, audioMasterOfflineWrite, audioMasterOfflineGetCurrentPass, audioMasterOfflineGetCurrentMetaPass, audioMasterGetVendorString = 32, audioMasterGetProductString, audioMasterGetVendorVersion, audioMasterVendorSpecific, audioMasterCanDo = 37, audioMasterGetLanguage, audioMasterGetDirectory = 41, audioMasterUpdateDisplay, audioMasterBeginEdit, audioMasterEndEdit, audioMasterOpenFileSelector, audioMasterCloseFileSelector, audioMasterGetNumAutomatableParameters = 20, audioMasterSetOutputSampleRate = 25 };
struct ERect { int16_t top, left, bottom, right; };

enum VstStringConstants {
    kVstMaxProgNameLen = 24,
    kVstMaxParamStrLen = 8,
    kVstMaxVendorStrLen = 64,
    kVstMaxProductStrLen = 64,
    kVstMaxEffectNameLen = 32
};

