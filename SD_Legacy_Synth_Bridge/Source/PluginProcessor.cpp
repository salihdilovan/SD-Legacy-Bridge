#include <windows.h>
#include <mmsystem.h>
#include "PluginProcessor.h"
#include <cmath>

BridgeSynthProcessor::BridgeSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    mapName = "SD_SynthBridge_" + juce::Uuid().toString().replace ("-", "");
    hMap = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof (SharedBridgeMemory), mapName.toWideCharPointer());
    hReqEv = CreateEventW (nullptr, FALSE, FALSE, (mapName + "_REQ").toWideCharPointer());
    hDoneEv = CreateEventW (nullptr, FALSE, FALSE, (mapName + "_DONE").toWideCharPointer());
    if (hMap) {
        shm = (SharedBridgeMemory*) MapViewOfFile (hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedBridgeMemory));
        timeBeginPeriod (1);
        if (shm) { std::memset (shm, 0, sizeof (SharedBridgeMemory)); shm->active = 1; shm->sampleRate = 44100.0; shm->blockSize = 512; }
    }
}

BridgeSynthProcessor::~BridgeSynthProcessor()
{
    timeEndPeriod (1);
    if (shm) { InterlockedExchange (&shm->active, 0); UnmapViewOfFile (shm); shm = nullptr; }
    if (hReqEv) { CloseHandle (hReqEv); hReqEv = nullptr; } if (hDoneEv) { CloseHandle (hDoneEv); hDoneEv = nullptr; } if (hMap) { CloseHandle (hMap); hMap = nullptr; }
    if (hostProcInfo.hProcess) { CloseHandle (hostProcInfo.hProcess); CloseHandle (hostProcInfo.hThread); }
}

void BridgeSynthProcessor::ensureHostProcessStarted()
{
    if (hostProcInfo.hProcess != nullptr && WaitForSingleObject (hostProcInfo.hProcess, 0) == WAIT_TIMEOUT)
        return;

    juce::File hostExe ("C:\\Program Files\\Common Files\\VST3\\Salih Dilovan Audio\\SD_Legacy_Host.exe");
    if (! hostExe.existsAsFile())
        hostExe = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("SD_Legacy_Host.exe");
    if (! hostExe.existsAsFile()) return;

    STARTUPINFOW si = { sizeof (STARTUPINFOW) };
    juce::String cmdLine = "\"" + hostExe.getFullPathName() + "\" " + mapName;
    std::vector<wchar_t> cmdBuf (cmdLine.length() + 4, 0);
    std::wcsncpy (cmdBuf.data(), cmdLine.toWideCharPointer(), (size_t) cmdLine.length());
    CreateProcessW (nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &hostProcInfo);
}

bool BridgeSynthProcessor::loadVST2FromPath (const juce::String& path, bool withPendingChunk)
{
    if (! shm || path.isEmpty() || ! juce::File (path).existsAsFile()) return false;
    if (! withPendingChunk) { const juce::ScopedLock sl (stateLock); cachedChunk.reset(); InterlockedExchange (&shm->chunkReq, 0); }
    ensureHostProcessStarted();
    currentDllPath = path;
    std::memset (shm->dllPath, 0, sizeof (shm->dllPath));
    std::wcsncpy (shm->dllPath, path.toWideCharPointer(), 510);
    InterlockedExchange (&shm->reloadRequested, 1);
    updateHostDisplay();
    return true;
}

void BridgeSynthProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (shm) { shm->sampleRate = sampleRate; shm->blockSize = juce::jmin (4096, samplesPerBlock); } setLatencySamples (0);
}
void BridgeSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = juce::jmin (4096, buffer.getNumSamples());
    buffer.clear();
    if (! shm || currentDllPath.isEmpty() || n <= 0) return;

    double curBpm = 120.0, sr = shm->sampleRate > 0 ? shm->sampleRate : 44100.0;
    bool playing = false; double ppq = fallbackPpq, sPos = shm->samplePos; int tsN = 0, tsD = 0;
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            curBpm = pos->getBpm().orFallback (120.0);
            playing = pos->getIsPlaying();
            if (playing) { ppq = pos->getPpqPosition().orFallback (fallbackPpq); sPos = (double) pos->getTimeInSamples().orFallback ((int64_t) sPos); }
            if (auto ts = pos->getTimeSignature()) { tsN = ts->numerator; tsD = ts->denominator; }
        }
    }
    if (! playing) { fallbackPpq += ((double) n * curBpm) / (sr * 60.0); ppq = fallbackPpq; }
    else fallbackPpq = ppq;

    // Host'un durumunu al: 0 bos, 1 gonderildi ama alinmadi, 2 eski sonuc, 3 host hala isliyor
    SharedMidiMsg pend[256]; int pc = 0;
    const LONG prev = InterlockedCompareExchange (&shm->hostReady, 0, 1);
    if (prev == 1) { int c = juce::jmin (256, (int) shm->midiCount); for (int i = 0; i < c; ++i) { pend[pc] = shm->midiEvents[i]; pend[pc++].sampleOffset = 0; } }
    else if (prev == 2) InterlockedCompareExchange (&shm->hostReady, 0, 2);
    else if (prev == 3)
    {
        // Host onceki blokla mesgul: bu blok sessiz, MIDI kaybolmasin diye sonraki bloga aktar
        for (const auto meta : midiMessages) { const auto msg = meta.getMessage(); if (carryCount < 256 && msg.getRawDataSize() <= 4) { auto& m = carryMidi[carryCount++]; m.sampleOffset = 0; std::memset (m.data, 0, 4); std::memcpy (m.data, msg.getRawData(), (size_t) msg.getRawDataSize()); } }
        return;
    }
    for (int i = 0; i < carryCount && pc < 256; ++i) pend[pc++] = carryMidi[i];
    carryCount = 0;

    shm->blockSize = n; shm->bpm = curBpm; shm->isPlaying = playing ? 1 : 0; shm->ppqPos = ppq; shm->samplePos = sPos;
    if (tsN > 0) { shm->timeSigNum = tsN; shm->timeSigDen = tsD; }
    for (int i = 0; i < pc; ++i) shm->midiEvents[i] = pend[i];
    int mIdx = pc;
    for (const auto meta : midiMessages)
    {
        if (mIdx >= 256) break;
        const auto msg = meta.getMessage();
        if (msg.getRawDataSize() <= 4)
        {
            shm->midiEvents[mIdx].sampleOffset = juce::jlimit (0, n - 1, meta.samplePosition);
            std::memset (shm->midiEvents[mIdx].data, 0, 4);
            std::memcpy (shm->midiEvents[mIdx].data, msg.getRawData(), (size_t) msg.getRawDataSize());
            mIdx++;
        }
    }
    shm->midiCount = mIdx;
    std::memset (shm->audioIn[0], 0, sizeof (float) * (size_t) n);
    std::memset (shm->audioIn[1], 0, sizeof (float) * (size_t) n);
    if (hDoneEv) ResetEvent (hDoneEv); // onceki zaman asimindan kalan eski sinyal senkronu kaydirmasin
    InterlockedExchange (&shm->hostReady, 1);
    if (hReqEv) SetEvent (hReqEv);

    // Kisa spin (uyanma gecikmesini azaltir), sonra Event ile bekle; zaman asimi blok suresine gore
    const double blockMs = (double) n * 1000.0 / sr;
    const DWORD timeoutMs = (DWORD) juce::jlimit (5, 40, (int) (blockMs * 2.0) + 2);
    bool gotAudio = false;
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency (&f); QueryPerformanceCounter (&t0);
    const LONGLONG spinTicks = f.QuadPart / 5000; // ~200 mikrosaniye
    for (;;)
    {
        if (InterlockedCompareExchange (&shm->hostReady, 0, 2) == 2) { gotAudio = true; break; }
        QueryPerformanceCounter (&t1); if (t1.QuadPart - t0.QuadPart > spinTicks) break;
        YieldProcessor();
    }
    if (! gotAudio && hDoneEv && WaitForSingleObject (hDoneEv, timeoutMs) == WAIT_OBJECT_0)
        gotAudio = (InterlockedCompareExchange (&shm->hostReady, 0, 2) == 2);

    if (gotAudio) {
        if (buffer.getNumChannels() >= 1) buffer.copyFrom (0, 0, shm->audioOut[0], n);
        if (buffer.getNumChannels() >= 2) buffer.copyFrom (1, 0, shm->audioOut[1], n);
    }
}

const juce::String BridgeSynthProcessor::getProgramName (int index)
{
    if (shm && index >= 0 && index < 128 && shm->programNames[index][0] != 0)
        return juce::String (shm->programNames[index]);
    return "Preset " + juce::String (index + 1);
}

static constexpr int kStateMagic = 0x32424453; // "SDB2"

bool BridgeSynthProcessor::waitChunkDone (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (InterlockedCompareExchange (&shm->chunkReq, 0, 0) == 3) return true;
        if (hostProcInfo.hProcess && WaitForSingleObject (hostProcInfo.hProcess, 0) != WAIT_TIMEOUT) return false;
        Sleep (2);
    }
    return false;
}

void BridgeSynthProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl (stateLock);
    if (shm && currentDllPath.isNotEmpty() && hostHasPlugin() && InterlockedCompareExchange (&shm->chunkReq, 0, 0) != 4)
    {
        InterlockedExchange (&shm->chunkReq, 1);
        if (waitChunkDone (4000))
        {
            const int sz = (int) shm->chunkSize;
            if (sz > 0 && sz <= (int) sizeof (shm->chunkData)) cachedChunk.replaceAll (shm->chunkData, (size_t) sz);
        }
        else InterlockedExchange (&shm->chunkReq, 0);
    }
    juce::MemoryOutputStream s (destData, false);
    s.writeInt (kStateMagic); s.writeInt (2);
    s.writeString (currentDllPath);
    s.writeInt ((int) cachedChunk.getSize());
    if (cachedChunk.getSize() > 0) s.write (cachedChunk.getData(), cachedChunk.getSize());
}

void BridgeSynthProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (! shm || data == nullptr || sizeInBytes < 4) return;
    juce::MemoryInputStream s (data, (size_t) sizeInBytes, false);
    juce::String path; juce::MemoryBlock chunk;
    if (s.readInt() == kStateMagic)
    {
        s.readInt(); path = s.readString();
        const int sz = s.readInt();
        if (sz > 0 && sz <= (int) sizeof (shm->chunkData) && sz <= (int) s.getNumBytesRemaining()) { chunk.setSize ((size_t) sz); s.read (chunk.getData(), sz); }
    }
    else { s.setPosition (0); path = s.readString(); } // eski kayit: sadece DLL yolu
    if (path.isEmpty()) return;

    const juce::ScopedLock sl (stateLock);
    cachedChunk = chunk;
    const bool hasChunk = chunk.getSize() > 0;
    if (hasChunk) { std::memcpy (shm->chunkData, chunk.getData(), chunk.getSize()); shm->chunkSize = (LONG) chunk.getSize(); shm->numPrograms = 0; }

    if (path == currentDllPath && hostHasPlugin())
    {
        // Ayni eklenti zaten yuklu: chunk'i host'un GUI thread'inde canli uygula
        if (hasChunk) { InterlockedExchange (&shm->chunkReq, 2); if (! waitChunkDone (4000)) InterlockedExchange (&shm->chunkReq, 0); }
        return;
    }
    // Yeni yukleme: host effOpen -> SR -> BS -> SetChunk -> MainsChanged(1) -> StartProcess sirasiyla uygular
    InterlockedExchange (&shm->chunkReq, hasChunk ? 4 : 0);
    loadVST2FromPath (path, true);
}

class BridgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    BridgeEditor (BridgeSynthProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setSize (380, 96); startTimerHz (10); if (proc.hasLoadedPlugin()) proc.requestShowEditor();
        addAndMakeVisible (loadBtn); loadBtn.setButtonText ("Load Synth (.dll)"); loadBtn.onClick = [this] { openChooser(); };
        addAndMakeVisible (showBtn); showBtn.setButtonText ("Show Window"); showBtn.onClick = [this] { proc.requestShowEditor(); };
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff12151a)); g.setColour (juce::Colours::white);
        g.drawText ("Salih Dilovan - SD Legacy Synth Bridge (Out-of-Process)", 0, 8, getWidth(), 22, juce::Justification::centred);
    }
    void resized() override { loadBtn.setBounds (18, 42, 168, 36); showBtn.setBounds (196, 42, 166, 36); }
void timerCallback() override { if (auto* p = getPeer()) proc.setDawOwner (GetAncestor ((HWND) p->getNativeHandle(), GA_ROOT)); } private:
    void openChooser()
    {
        chooser = std::make_unique<juce::FileChooser> ("Select 64-bit Legacy Synth (.dll)", juce::File(), "*.dll");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) proc.loadVST2FromPath (f.getFullPathName()); });
    }
    BridgeSynthProcessor& proc; juce::TextButton loadBtn, showBtn; std::unique_ptr<juce::FileChooser> chooser;
};
juce::AudioProcessorEditor* BridgeSynthProcessor::createEditor() { return new BridgeEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BridgeSynthProcessor(); }

















