#include "PluginProcessor.h"

namespace {
    struct AudioCallGuard {
        std::atomic<uint32_t>& active;
        bool valid = false;
        AudioCallGuard (std::atomic<bool>& acc, std::atomic<uint32_t>& act) : active (act) {
            if (! acc.load (std::memory_order_acquire)) return;
            active.fetch_add (1, std::memory_order_acq_rel);
            if (acc.load (std::memory_order_acquire)) valid = true;
            else active.fetch_sub (1, std::memory_order_release);
        }
        ~AudioCallGuard() { if (valid) active.fetch_sub (1, std::memory_order_release); }
    };

    intptr_t __cdecl hostCallback (VstAEffect* fx, int32_t opcode, int32_t index, intptr_t value, void* ptr, float)
    {
        auto* proc = fx ? static_cast<BridgeFXProcessor*> (fx->user) : nullptr;
        switch (opcode)
        {
            case 1:  return 2400;
            case 6:  return 1;
            case 7: {
                static double tInfo[16] = {0};
                tInfo[1] = proc ? proc->getCurrentSampleRate() : 44100.0;
                tInfo[4] = 120.0;
                return reinterpret_cast<intptr_t> (tInfo);
            }
            case 15:
                if (proc && index > 10 && (int) value > 10) {
                    proc->lastEditorW = index;
                    proc->lastEditorH = (int) value;
                    if (auto* ed = proc->getActiveEditor())
                        ed->setSize (index, (int) value + 34);
                }
                return 1;
            case 16: return proc ? (intptr_t) proc->getCurrentSampleRate() : 44100;
            case 17: return proc ? proc->getBlockSize() : 512;
            case 32: if (ptr) std::memcpy (ptr, "Salih Dilovan", 14); return 1;
            case 33: if (ptr) std::memcpy (ptr, "SD Legacy FX Bridge", 20); return 1;
            case 34: return 1000;
            case 37: return 1;
            default: return 0;
        }
    }
}

BridgeFXProcessor::BridgeFXProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

BridgeFXProcessor::~BridgeFXProcessor() { unloadPlugin(); }

void BridgeFXProcessor::unloadPlugin()
{
    acceptingAudio.store (false, std::memory_order_release);
    while (activeAudioCalls.load (std::memory_order_acquire) != 0)
        Sleep (1);

    if (effect != nullptr)
    {
        effect->dispatcher (effect, 12, 0, 0, nullptr, 0.0f);
        effect->dispatcher (effect, 1, 0, 0, nullptr, 0.0f);
        effect = nullptr;
    }
    if (dllHandle != nullptr)
    {
        FreeLibrary (dllHandle);
        dllHandle = nullptr;
    }
    acceptingAudio.store (true, std::memory_order_release);
}
bool BridgeFXProcessor::loadVST2FromPath (const juce::String& path)
{
    if (path.isEmpty() || ! juce::File (path).existsAsFile()) return false;
    suspendProcessing (true);
    unloadPlugin();
    HMODULE mod = LoadLibraryW (path.toWideCharPointer());
    if (! mod) { suspendProcessing (false); return false; }
    using EntryProc = VstAEffect* (__cdecl*)(VstHostCallback);
    auto entry = reinterpret_cast<EntryProc> (GetProcAddress (mod, "VSTPluginMain"));
    if (! entry) entry = reinterpret_cast<EntryProc> (GetProcAddress (mod, "main"));
    if (! entry) { FreeLibrary (mod); suspendProcessing (false); return false; }
    VstAEffect* fx = entry (hostCallback);
    if (! fx || fx->magic != 0x56737450) { FreeLibrary (mod); suspendProcessing (false); return false; }
    dllHandle = mod; effect = fx; effect->user = this; currentDllPath = path;
    effect->dispatcher (effect, 0, 0, 0, nullptr, 0.0f);
    effect->dispatcher (effect, 10, 0, 0, nullptr, (float) lastSampleRate);
    effect->dispatcher (effect, 11, 0, lastBlockSize, nullptr, 0.0f);
    effect->dispatcher (effect, 12, 0, 1, nullptr, 0.0f);
    suspendProcessing (false); updateHostDisplay();
    return true;
}

bool BridgeFXProcessor::reloadCurrentPluginPreservingState()
{
    if (currentDllPath.isEmpty()) return false;
    juce::MemoryBlock savedState; getStateInformation (savedState);
    if (! loadVST2FromPath (currentDllPath)) return false;
    if (savedState.getSize() > 0) setStateInformation (savedState.getData(), (int) savedState.getSize());
    return true;
}

void BridgeFXProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    lastSampleRate = sampleRate; lastBlockSize = samplesPerBlock;
    zeroIn.assign ((size_t) samplesPerBlock, 0.0f); trashOut.assign ((size_t) samplesPerBlock, 0.0f);
    if (effect != nullptr)
    {
        effect->dispatcher (effect, 12, 0, 0, nullptr, 0.0f);
        effect->dispatcher (effect, 10, 0, 0, nullptr, (float) sampleRate);
        effect->dispatcher (effect, 11, 0, samplesPerBlock, nullptr, 0.0f);
        effect->dispatcher (effect, 12, 0, 1, nullptr, 0.0f);
    }
}

void BridgeFXProcessor::releaseResources() { if (effect != nullptr) effect->dispatcher (effect, 12, 0, 0, nullptr, 0.0f); }

void BridgeFXProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int numSamples = buffer.getNumSamples();
    AudioCallGuard guard (acceptingAudio, activeAudioCalls);
    if (guard.valid && effect != nullptr && numSamples > 0)
    {
        if ((int) zeroIn.size() < numSamples) { zeroIn.assign ((size_t) numSamples, 0.0f); trashOut.assign ((size_t) numSamples, 0.0f); }
        const int reqIn = juce::jmax (2, effect->numInputs);
        const int reqOut = juce::jmax (2, effect->numOutputs);
        std::vector<float*> inPtrs ((size_t) reqIn, zeroIn.data());
        std::vector<float*> outPtrs ((size_t) reqOut, trashOut.data());
        for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), reqOut); ++ch) inPtrs[(size_t) ch] = buffer.getWritePointer (ch);
        juce::AudioBuffer<float> tempOut (reqOut, numSamples); tempOut.clear();
        for (int ch = 0; ch < reqOut; ++ch) outPtrs[(size_t) ch] = tempOut.getWritePointer (ch);
        if (effect->processReplacing != nullptr) effect->processReplacing (effect, inPtrs.data(), outPtrs.data(), numSamples);
        for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), reqOut); ++ch) buffer.copyFrom (ch, 0, tempOut, ch, 0, numSamples);
    }
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i) data[i] = std::isfinite (data[i]) ? juce::jlimit (-1.0f, 1.0f, data[i]) : 0.0f;
    }
}

int BridgeFXProcessor::getCurrentProgram() { return effect ? (int) effect->dispatcher (effect, 3, 0, 0, nullptr, 0.0f) : 0; }
void BridgeFXProcessor::setCurrentProgram (int index) { if (effect) effect->dispatcher (effect, 2, 0, index, nullptr, 0.0f); }
const juce::String BridgeFXProcessor::getProgramName (int index)
{
    if (! effect) return "Default";
    char buf[64] = {0}; effect->dispatcher (effect, 29, index, 0, buf, 0.0f);
    if (buf[0] != 0) return juce::String (buf);
    int prev = getCurrentProgram(); effect->dispatcher (effect, 2, 0, index, nullptr, 0.0f);
    effect->dispatcher (effect, 5, 0, 0, buf, 0.0f); effect->dispatcher (effect, 2, 0, prev, nullptr, 0.0f);
    return buf[0] ? juce::String (buf) : ("Preset " + juce::String (index + 1));
}
void BridgeFXProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, true); stream.writeString (currentDllPath);
    if (effect != nullptr)
    {
        if (effect->flags & (1 << 5)) { void* p = nullptr; intptr_t len = effect->dispatcher (effect, 23, 0, 0, &p, 0.0f); stream.writeInt (1); stream.writeInt ((int) len); if (len > 0 && p) stream.write (p, (size_t) len); }
        else { stream.writeInt (2); stream.writeInt (effect->numParams); for (int i = 0; i < effect->numParams; ++i) stream.writeFloat (effect->getParameter ? effect->getParameter (effect, i) : 0.0f); }
    } else stream.writeInt (0);
}
void BridgeFXProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false); auto path = stream.readString(); int mode = stream.readInt();
    if (path.isNotEmpty() && loadVST2FromPath (path) && effect != nullptr)
    {
        if (mode == 1) { int len = stream.readInt(); if (len > 0) { juce::MemoryBlock mb ((size_t) len); stream.read (mb.getData(), (size_t) len); effect->dispatcher (effect, 24, 0, len, mb.getData(), 0.0f); } }
        else if (mode == 2) { int num = stream.readInt(); for (int i = 0; i < juce::jmin (num, effect->numParams); ++i) { float v = stream.readFloat(); if (effect->setParameter) effect->setParameter (effect, i, v); } }
    }
}
class BridgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    static constexpr int topBarH = 34;
    BridgeEditor (BridgeFXProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setOpaque (true); setResizable (false, false); addAndMakeVisible (hwndView);
        addAndMakeVisible (loadBtn); loadBtn.setButtonText ("Load FX (.dll)"); loadBtn.onClick = [this] { openFileChooser(); };
        addAndMakeVisible (uiBtn); uiBtn.setButtonText ("UI"); uiBtn.onClick = [this] { refreshUI(); };
        addAndMakeVisible (prevBtn); prevBtn.setButtonText ("<"); prevBtn.onClick = [this] { stepProgram (-1); };
        addAndMakeVisible (nextBtn); nextBtn.setButtonText (">"); nextBtn.onClick = [this] { stepProgram (1); };
        addAndMakeVisible (presetBox); presetBox.setTextWhenNothingSelected ("Presets");
        presetBox.onChange = [this] { int idx = presetBox.getSelectedId() - 1; if (idx >= 0) proc.setCurrentProgram (idx); };
        if (proc.getEffect() != nullptr) { setSize (proc.lastEditorW, proc.lastEditorH + topBarH); refreshPresets(); }
        else setSize (360, 110);
        startTimerHz (20);
    }
    ~BridgeEditor() override { stopTimer(); closePluginEditor(); }
    void closePluginEditor()
    {
        if (containerHwnd == nullptr) return;
        ShowWindow (containerHwnd, SW_HIDE);
        if (editorOpen) { if (auto* fx = proc.getEffect()) { fx->dispatcher (fx, 19, 0, 0, nullptr, 0.0f); fx->dispatcher (fx, 15, 0, 0, nullptr, 0.0f); } editorOpen = false; }
        hwndView.setHWND (nullptr); HWND old = containerHwnd; containerHwnd = nullptr;
        if (IsWindow (old)) DestroyWindow (old);
    }
    void openPluginEditor()
    {
        auto* fx = proc.getEffect();
        if (containerHwnd != nullptr || fx == nullptr || (fx->flags & 1) == 0) return;
        auto* peer = getPeer(); if (peer == nullptr) return;
        HWND parent = static_cast<HWND> (peer->getNativeHandle()); if (! parent || ! IsWindow (parent)) return;
        WNDCLASSEXW wc = { sizeof (WNDCLASSEXW) }; wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"SDLegacyFXHost";
        RegisterClassExW (&wc);
        VstERect* rect = nullptr; fx->dispatcher (fx, 13, 0, 0, &rect, 0.0f);
        int logW = (rect && (rect->right - rect->left) > 10) ? (rect->right - rect->left) : proc.lastEditorW;
        int logH = (rect && (rect->bottom - rect->top) > 10) ? (rect->bottom - rect->top) : proc.lastEditorH;
        setSize (logW, logH + topBarH); resized();
        containerHwnd = CreateWindowExW (0, L"SDLegacyFXHost", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, topBarH, logW, logH, parent, nullptr, GetModuleHandleW (nullptr), nullptr);
        if (containerHwnd == nullptr) return;
        hwndView.setHWND (containerHwnd); resized();
        fx->dispatcher (fx, 14, 0, 0, containerHwnd, 0.0f); fx->dispatcher (fx, 19, 0, 0, nullptr, 0.0f); editorOpen = true;
        refreshPresets(); resized(); ShowWindow (containerHwnd, SW_SHOW); RedrawWindow (containerHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW); repaint();
    }
    void parentHierarchyChanged() override { if (isShowing()) openPluginEditor(); else closePluginEditor(); }
    void visibilityChanged() override { if (isShowing()) openPluginEditor(); else closePluginEditor(); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff12151a));
        if (proc.getEffect() != nullptr) { g.setColour (juce::Colour (0xff1c2129)); g.fillRect (0, 0, getWidth(), topBarH); }
        else { g.setColour (juce::Colours::white); g.drawText ("Salih Dilovan - SD Legacy FX Bridge", 0, 12, getWidth(), 24, juce::Justification::centred); }
    }
    void resized() override
    {
        auto b = getLocalBounds(); const int w = b.getWidth(); const bool hasFx = (proc.getEffect() != nullptr);
        uiBtn.setVisible (hasFx); prevBtn.setVisible (hasFx); nextBtn.setVisible (hasFx); presetBox.setVisible (hasFx); hwndView.setVisible (hasFx);
        if (hasFx) { b.removeFromTop (topBarH); loadBtn.setBounds (6, 4, 104, 26); uiBtn.setBounds (114, 4, 34, 26); prevBtn.setBounds (152, 4, 28, 26); nextBtn.setBounds (182, 4, 28, 26); presetBox.setBounds (214, 4, juce::jmax (140, w - 220), 26); hwndView.setBounds (b); hwndView.updateHWNDBounds(); }
        else loadBtn.setBounds ((w - 180) / 2, 48, 180, 36);
    }
private:
    void refreshUI() { closePluginEditor(); if (proc.reloadCurrentPluginPreservingState()) { juce::Component::SafePointer<BridgeEditor> s (this); juce::Timer::callAfterDelay (60, [s] { if (s != nullptr) { s->closePluginEditor(); s->openPluginEditor(); } }); } }
    void syncExactSize()
    {
        auto* fx = proc.getEffect(); if (! fx || ! containerHwnd || ! getPeer()) return;
        double scale = getPeer()->getPlatformScaleFactor(); if (scale <= 0.1) scale = 1.0;
        int physW = 0, physH = 0;
        if (HWND hChild = GetWindow (containerHwnd, GW_CHILD)) { ShowWindow (hChild, SW_SHOW); RECT rc = {0}; if (GetWindowRect (hChild, &rc)) { physW = rc.right - rc.left; physH = rc.bottom - rc.top; } }
        int logW = physW > 10 ? juce::roundToInt (physW / scale) : 0; int logH = physH > 10 ? juce::roundToInt (physH / scale) : 0;
        if (logW > 10 && logH > 10 && logW < 2400 && logH < 1500 && (getWidth() != logW || getHeight() != (logH + topBarH)))
        { proc.lastEditorW = logW; proc.lastEditorH = logH; setSize (logW, logH + topBarH); resized(); }
    }
    void refreshPresets() { presetBox.clear (juce::dontSendNotification); int c = proc.getNumPrograms(); for (int i = 0; i < c; ++i) presetBox.addItem (juce::String::formatted ("%03d - ", i + 1) + proc.getProgramName (i), i + 1); if (c > 0) presetBox.setSelectedId (juce::jlimit (1, c, proc.getCurrentProgram() + 1), juce::dontSendNotification); }
    void stepProgram (int d) { int c = proc.getNumPrograms(); if (c > 0) { int n = (proc.getCurrentProgram() + d + c) % c; proc.setCurrentProgram (n); presetBox.setSelectedId (n + 1, juce::dontSendNotification); } }
    void timerCallback() override { if (editorOpen && containerHwnd != nullptr && proc.getEffect() != nullptr) { proc.getEffect()->dispatcher (proc.getEffect(), 19, 0, 0, nullptr, 0.0f); syncExactSize(); } }
    void openFileChooser()
    {
        chooser = std::make_unique<juce::FileChooser> ("Select 64-bit Legacy FX (.dll)", juce::File(), "*.dll");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) { closePluginEditor(); proc.lastEditorW = 760; proc.lastEditorH = 380; if (proc.loadVST2FromPath (f.getFullPathName())) { juce::Component::SafePointer<BridgeEditor> s (this); juce::Timer::callAfterDelay (60, [s] { if (s != nullptr) { s->closePluginEditor(); s->openPluginEditor(); } }); } } });
    }
    BridgeFXProcessor& proc; juce::HWNDComponent hwndView; HWND containerHwnd = nullptr; bool editorOpen = false; juce::TextButton loadBtn, uiBtn, prevBtn, nextBtn; juce::ComboBox presetBox; std::unique_ptr<juce::FileChooser> chooser;
};
juce::AudioProcessorEditor* BridgeFXProcessor::createEditor() { return new BridgeEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BridgeFXProcessor(); }
