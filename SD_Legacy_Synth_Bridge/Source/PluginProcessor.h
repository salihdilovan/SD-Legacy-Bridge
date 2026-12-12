#pragma once
#include <JuceHeader.h>
#include "SharedBridgeProtocol.h"

class BridgeSynthProcessor : public juce::AudioProcessor
{
public:
    BridgeSynthProcessor();
    ~BridgeSynthProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SD Legacy Synth Bridge"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    { return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && layouts.getMainInputChannelSet().isDisabled(); }
    // Preset secimi eklentinin kendi penceresinden yapilir; DAW'in program cagrilari VST2 preset'ini sifirlamasin
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool loadVST2FromPath (const juce::String& path, bool withPendingChunk = false);
    void requestShowEditor() { if (shm) InterlockedExchange (&shm->showEditor, 1); } void setDawOwner (HWND h) { if (shm && h) shm->dawOwnerHwnd = (uint64_t) (uintptr_t) h; }
    bool hasLoadedPlugin() const { return currentDllPath.isNotEmpty(); }

private:
    void ensureHostProcessStarted();
    bool hostHasPlugin() const { return shm && InterlockedCompareExchange (&shm->unloadRequested, 0, 0) == 1; }
    bool waitChunkDone (int ms);
    double fallbackPpq = 0.0;
    SharedMidiMsg carryMidi[256] = {}; int carryCount = 0;
    juce::MemoryBlock cachedChunk; juce::CriticalSection stateLock;
    juce::String mapName, currentDllPath;
    HANDLE hMap = nullptr, hReqEv = nullptr, hDoneEv = nullptr;
    SharedBridgeMemory* shm = nullptr;
    PROCESS_INFORMATION hostProcInfo = {};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BridgeSynthProcessor)
};


