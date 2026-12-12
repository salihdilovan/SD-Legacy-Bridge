#pragma once
#include <JuceHeader.h>
#include <windows.h>
#include <atomic>
#include <cmath>
#include <vector>

struct VstAEffect;
typedef intptr_t (__cdecl *VstHostCallback)(VstAEffect*, int32_t, int32_t, intptr_t, void*, float);
typedef intptr_t (__cdecl *VstDispatcherProc)(VstAEffect*, int32_t, int32_t, intptr_t, void*, float);
typedef void (__cdecl *VstProcessProc)(VstAEffect*, float**, float**, int32_t);
typedef void (__cdecl *VstSetParamProc)(VstAEffect*, int32_t, float);
typedef float (__cdecl *VstGetParamProc)(VstAEffect*, int32_t);

struct VstAEffect {
    int32_t magic;
    VstDispatcherProc dispatcher;
    VstProcessProc process;
    VstSetParamProc setParameter;
    VstGetParamProc getParameter;
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void* object;
    void* user;
    int32_t uniqueID, version;
    VstProcessProc processReplacing;
    void* processDoubleReplacing;
    char future[56];
};

struct VstERect { int16_t top, left, bottom, right; };

class BridgeFXProcessor : public juce::AudioProcessor
{
public:
    BridgeFXProcessor();
    ~BridgeFXProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SD Legacy FX Bridge"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return effect ? juce::jmax (1, effect->numPrograms) : 1; }
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool loadVST2FromPath (const juce::String& path);
    bool reloadCurrentPluginPreservingState();
    void unloadPlugin();
    VstAEffect* getEffect() const { return effect; }
    double getCurrentSampleRate() const { return lastSampleRate; }

    int lastEditorW = 760;
    int lastEditorH = 380;
    std::atomic<bool> acceptingAudio { true };
    std::atomic<uint32_t> activeAudioCalls { 0 };

private:
    HMODULE dllHandle = nullptr;
    VstAEffect* effect = nullptr;
    juce::String currentDllPath;
    double lastSampleRate = 44100.0;
    int lastBlockSize = 512;
    std::vector<float> zeroIn, trashOut;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BridgeFXProcessor)
};
