#include <windows.h>
#include <mmsystem.h>
#include <avrt.h>
#include <JuceHeader.h>
#include "SharedBridgeProtocol.h"
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>
#include <mutex>
#include <cstring>

struct VstAEffect;
typedef intptr_t (__cdecl *VstHostCallback)(VstAEffect*, int32_t, int32_t, intptr_t, void*, float);
typedef intptr_t (__cdecl *VstDispatcherProc)(VstAEffect*, int32_t, int32_t, intptr_t, void*, float);
typedef void (__cdecl *VstProcessProc)(VstAEffect*, float**, float**, int32_t);
typedef void (__cdecl *VstSetParamProc)(VstAEffect*, int32_t, float);
typedef float (__cdecl *VstGetParamProc)(VstAEffect*, int32_t);

struct VstAEffect {
    int32_t magic; VstDispatcherProc dispatcher; VstProcessProc process; VstSetParamProc setParameter; VstGetParamProc getParameter;
    int32_t numPrograms, numParams, numInputs, numOutputs, flags; intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities; float ioRatio; void* object; void* user;
    int32_t uniqueID, version; VstProcessProc processReplacing; void* processDoubleReplacing; char future[56];
};

#pragma pack(push, 8)
struct VstTimeInfoSpec {
    double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
    int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags;
};
#pragma pack(pop)
static_assert (sizeof (VstTimeInfoSpec) == 88, "VstTimeInfo ABI size mismatch");
static_assert (offsetof (VstTimeInfoSpec, flags) == 84, "VstTimeInfo flags offset mismatch");

struct VstERect { int16_t top, left, bottom, right; };
struct VstMidiEv { int32_t type = 1, byteSize = 32, deltaFrames = 0, flags = 0, noteLength = 0, noteOffset = 0; char midiData[4] = {0}; char detune = 0, noteOffVel = 0, r1 = 0, r2 = 0; };
struct VstEvs { int32_t numEvents = 0; intptr_t reserved = 0; VstMidiEv* events[256] = {nullptr}; };

static LRESULT CALLBACK HostTopWndProc (HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_CLOSE) { ShowWindow (hWnd, SW_HIDE); return 0; }
    return DefWindowProcW (hWnd, msg, wParam, lParam);
}
class LegacyHostApp : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "SD Legacy Host"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    void initialise (const juce::String& cmd) override
    {
        memName = cmd.trim(); if (memName.isEmpty()) { quit(); return; }
        hMap = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, memName.toWideCharPointer()); if (! hMap) { quit(); return; }
        shm = (SharedBridgeMemory*) MapViewOfFile (hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedBridgeMemory)); if (! shm) { quit(); return; }
        WNDCLASSEXW wc = { sizeof (WNDCLASSEXW) }; wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = HostTopWndProc; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"SDHostTopWin";
        RegisterClassExW (&wc);
        topHwnd = CreateWindowExW (0, L"SDHostTopWin", L"SD Legacy Host", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, 140, 140, 600, 400, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        hReqEv = CreateEventW (nullptr, FALSE, FALSE, (memName + "_REQ").toWideCharPointer());
        hDoneEv = CreateEventW (nullptr, FALSE, FALSE, (memName + "_DONE").toWideCharPointer());
        timeBeginPeriod (1); audioRunning = true;
        audioThread = std::thread ([this] { DWORD ti = 0; AvSetMmThreadCharacteristicsW (L"Pro Audio", &ti); SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); while (audioRunning) { if (audioReady) { if (WaitForSingleObject (hReqEv, 10) == WAIT_OBJECT_0) processAudioAndMidi(); } else Sleep (1); } });
        startTimerHz (60);
    }
    void shutdown() override { audioRunning = false; timeEndPeriod (1); if (audioThread.joinable()) audioThread.join(); stopTimer(); unloadCurrent(); if (topHwnd) DestroyWindow (topHwnd); if (hReqEv) CloseHandle (hReqEv); if (hDoneEv) CloseHandle (hDoneEv); if (shm) UnmapViewOfFile (shm); if (hMap) CloseHandle (hMap); }
private:
    void syncOwner() { if (topHwnd && shm && shm->dawOwnerHwnd != 0) SetWindowLongPtrW (topHwnd, GWLP_HWNDPARENT, (LONG_PTR) shm->dawOwnerHwnd); }
    void wakeWindow() { if (! topHwnd) return; ShowWindow (topHwnd, SW_SHOW); SetForegroundWindow (topHwnd); RedrawWindow (topHwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW); if (HWND c = GetWindow (topHwnd, GW_CHILD)) { ShowWindow (c, SW_SHOW); SendMessageW (c, WM_ACTIVATE, WA_ACTIVE, 0); } }
    void fitExact()
    {
        if (! topHwnd) return;
        HWND hPlug = GetWindow (topHwnd, GW_CHILD); RECT rc = {0};
        if (hPlug && GetWindowRect (hPlug, &rc) && (rc.right - rc.left) > 10)
        {
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            if (w != curW || h != curH) { curW = w; curH = h; SetWindowPos (hPlug, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE); RECT wr = { 0, 0, w, h }; AdjustWindowRectEx (&wr, (DWORD) GetWindowLongW (topHwnd, GWL_STYLE), FALSE, (DWORD) GetWindowLongW (topHwnd, GWL_EXSTYLE)); SetWindowPos (topHwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }
        }
    }
    // ---- Chunk / preset durumu (sadece ana GUI thread'inde calisir) ----
    // chunkReq: 1 = oku, 2 = canli yaz, 4 = yuklemede yaz (effOpen -> SR -> BS -> SetChunk -> MainsChanged(1) -> StartProcess), 3 = bitti
    // chunkData basligi: 'SDC1' | tur (0 bank, 1 program, 2 parametre) | program no | veri boyu | veri
    struct ChunkHdr { uint32_t magic; int32_t kind, program, size; };
    static constexpr uint32_t kChunkMagic = 0x31434453; // "SDC1"
    static constexpr int32_t kChunkMax = 8388608;
    void captureChunk()
    {
        auto* hdr = (ChunkHdr*) shm->chunkData; uint8_t* payload = shm->chunkData + sizeof (ChunkHdr);
        const int32_t room = kChunkMax - (int32_t) sizeof (ChunkHdr);
        int32_t prog = (int32_t) effect->dispatcher (effect, 3, 0, 0, nullptr, 0.0f), kind = -1, sz = 0;
        if (effect->flags & (1 << 5))
        {
            for (int32_t idx = 0; idx <= 1 && kind < 0; ++idx)
            {
                void* ptr = nullptr; int32_t n = (int32_t) effect->dispatcher (effect, 23, idx, 0, &ptr, 0.0f);
                if (n > 0 && n <= room && ptr) { std::memcpy (payload, ptr, (size_t) n); kind = idx; sz = n; }
            }
        }
        if (kind < 0 && effect->numParams > 0 && effect->getParameter)
        {
            int32_t np = juce::jmin (effect->numParams, room / (int32_t) sizeof (float));
            auto* f = (float*) payload; for (int32_t i = 0; i < np; ++i) f[i] = effect->getParameter (effect, i);
            kind = 2; sz = np * (int32_t) sizeof (float);
        }
        if (kind < 0) { shm->chunkSize = 0; return; }
        hdr->magic = kChunkMagic; hdr->kind = kind; hdr->program = prog; hdr->size = sz;
        shm->chunkSize = (int32_t) sizeof (ChunkHdr) + sz; shm->numPrograms = kind;
    }
    void applyChunk()
    {
        int32_t total = shm->chunkSize; if (total <= 0 || total > kChunkMax) return;
        auto* hdr = (ChunkHdr*) shm->chunkData;
        int32_t kind, prog = -1, sz; uint8_t* payload;
        if (total >= (int32_t) sizeof (ChunkHdr) && hdr->magic == kChunkMagic && hdr->size >= 0 && hdr->size <= total - (int32_t) sizeof (ChunkHdr))
            { kind = hdr->kind; prog = hdr->program; sz = hdr->size; payload = shm->chunkData + sizeof (ChunkHdr); }
        else { kind = shm->numPrograms; sz = total; payload = shm->chunkData; } // eski (basliksiz) kayitlar
        auto setProg = [this] (int32_t p) { if (p >= 0 && (int32_t) effect->dispatcher (effect, 3, 0, 0, nullptr, 0.0f) != p) effect->dispatcher (effect, 2, 0, p, nullptr, 0.0f); };
        if (kind == 0 || kind == 1)
        {
            if (kind == 1) setProg (prog);
            if (sz > 0) effect->dispatcher (effect, 24, kind, sz, payload, 0.0f);
            if (kind == 0) setProg (prog);
        }
        else if (kind == 2)
        {
            setProg (prog);
            int32_t np = juce::jmin (effect->numParams, sz / (int32_t) sizeof (float)); auto* f = (const float*) payload;
            if (effect->setParameter) for (int32_t i = 0; i < np; ++i) effect->setParameter (effect, i, f[i]);
        }
    }
    void syncProgramIndex() { lastProg = (int) effect->dispatcher (effect, 3, 0, 0, nullptr, 0.0f); InterlockedExchange (&shm->programIndex, lastProg); }
    void handleChunkRequests()
    {
        if (! shm || ! effect) return;
        LONG req = InterlockedCompareExchange (&shm->chunkReq, 0, 0);
        if (req == 1) { captureChunk(); InterlockedExchange (&shm->chunkReq, 3); }
        else if (req == 2) { { std::lock_guard<std::mutex> lk (procLock); applyChunk(); } syncProgramIndex(); InterlockedExchange (&shm->chunkReq, 3); }
    }
    void timerCallback() override
    {
        if (! shm || InterlockedCompareExchange (&shm->active, 0, 0) == 0) { quit(); return; }
        syncOwner();
        if (InterlockedExchange (&shm->reloadRequested, 0) == 1) loadPlugin (juce::String (shm->dllPath));
        if (InterlockedExchange (&shm->showEditor, 0) == 1) wakeWindow();
        handleChunkRequests();
        if (effect) { effect->dispatcher (effect, 19, 0, 0, nullptr, 0.0f); fitExact(); int tp = InterlockedCompareExchange (&shm->programIndex, 0, 0); if (tp != lastProg) { lastProg = tp; effect->dispatcher (effect, 2, 0, tp, nullptr, 0.0f); } }
    }
    void loadPlugin (const juce::String& path)
    {
        unloadCurrent(); curW = 0; curH = 0;
        if (topHwnd) DestroyWindow (topHwnd);
        topHwnd = CreateWindowExW (0, L"SDHostTopWin", juce::File (path).getFileNameWithoutExtension().toWideCharPointer(), WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, 140, 140, 600, 400, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        hDll = LoadLibraryW (path.toWideCharPointer()); if (! hDll) return;
        using Entry = VstAEffect* (__cdecl*)(VstHostCallback); auto fn = (Entry) GetProcAddress (hDll, "VSTPluginMain"); if (! fn) fn = (Entry) GetProcAddress (hDll, "main"); if (! fn) return;
        effect = fn (hostCb); if (! effect || effect->magic != 0x56737450) { effect = nullptr; return; }
        effect->user = this; lastSr = shm->sampleRate > 0 ? shm->sampleRate : 44100.0; lastBlock = juce::jlimit (1024, 4096, (int) shm->blockSize);
        allocChannels();
        effect->dispatcher (effect, 0, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 10, 0, 0, nullptr, (float) lastSr);
        effect->dispatcher (effect, 11, 0, lastBlock, nullptr, 0.0f);
        if (InterlockedCompareExchange (&shm->chunkReq, 0, 0) == 4) { applyChunk(); InterlockedExchange (&shm->chunkReq, 3); }
        effect->dispatcher (effect, 12, 0, 1, nullptr, 0.0f); effect->dispatcher (effect, 71, 0, 0, nullptr, 0.0f);
        syncProgramIndex();
        syncOwner(); wakeWindow();
                VstERect* er = nullptr;
        effect->dispatcher (effect, 13, 0, 0, &er, 0.0f);
        if (er && (er->right - er->left) > 10 && (er->bottom - er->top) > 10) {
            RECT wr = { 0, 0, er->right - er->left, er->bottom - er->top };
            AdjustWindowRectEx (&wr, (DWORD) GetWindowLongW (topHwnd, GWL_STYLE), FALSE, (DWORD) GetWindowLongW (topHwnd, GWL_EXSTYLE));
            SetWindowPos (topHwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        effect->dispatcher (effect, 14, 0, 0, topHwnd, 0.0f);
        er = nullptr; effect->dispatcher (effect, 13, 0, 0, &er, 0.0f); // SynthMaster2 gibi eklentiler gercek boyutu editor acildiktan sonra verir
        if (er && (er->right - er->left) > 10 && (er->bottom - er->top) > 10) {
            RECT wr = { 0, 0, er->right - er->left, er->bottom - er->top };
            AdjustWindowRectEx (&wr, (DWORD) GetWindowLongW (topHwnd, GWL_STYLE), FALSE, (DWORD) GetWindowLongW (topHwnd, GWL_EXSTYLE));
            SetWindowPos (topHwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        effect->dispatcher (effect, 19, 0, 0, nullptr, 0.0f); fitExact(); audioReady = true; InterlockedExchange (&shm->unloadRequested, 1);
    }
    void unloadCurrent() { if (shm) InterlockedExchange (&shm->unloadRequested, 0); { std::lock_guard<std::mutex> lk (procLock); audioReady = false; } if (effect) { effect->dispatcher (effect, 15, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 72, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 12, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 1, 0, 0, nullptr, 0.0f); effect = nullptr; } if (hDll) { FreeLibrary (hDll); hDll = nullptr; } }
    VstTimeInfoSpec gTimeInfo = {};
    void updateTimeInfo()
    {
        if (! shm) return;
        double sr = shm->sampleRate > 0.0 ? shm->sampleRate : 44100.0, bpm = shm->bpm > 10.0 ? shm->bpm : 120.0, ppq = shm->ppqPos;
        int num = shm->timeSigNum > 0 ? shm->timeSigNum : 4, den = shm->timeSigDen > 0 ? shm->timeSigDen : 4;
        double beatsPerBar = (double) num * 4.0 / (double) den;
        double barStart = beatsPerBar > 0.0 ? std::floor (ppq / beatsPerBar) * beatsPerBar : 0.0;
        static double prevBpm = 0.0; static int prevPlay = -1;
        bool chg = (bpm != prevBpm || shm->isPlaying != prevPlay); prevBpm = bpm; prevPlay = shm->isPlaying;
        gTimeInfo.samplePos = shm->samplePos; gTimeInfo.sampleRate = sr; gTimeInfo.nanoSeconds = 0.0; gTimeInfo.ppqPos = ppq; gTimeInfo.tempo = bpm; gTimeInfo.barStartPos = barStart;
        gTimeInfo.timeSigNumerator = num; gTimeInfo.timeSigDenominator = den;
        gTimeInfo.flags = (chg ? 1 : 0) | (1 << 9) | (1 << 10) | (1 << 11) | (1 << 13) | (shm->isPlaying ? (1 << 1) : 0);
    }
    void allocChannels()
    {
        int ni = juce::jmax (2, effect ? (int) effect->numInputs : 2), no = juce::jmax (2, effect ? (int) effect->numOutputs : 2);
        scratch.assign ((size_t) (ni + no), std::vector<float> (4096, 0.0f)); insPtr.assign ((size_t) ni, nullptr); outsPtr.assign ((size_t) no, nullptr);
        for (int i = 0; i < ni; ++i) insPtr[(size_t) i] = i < 2 ? shm->audioIn[i] : scratch[(size_t) i].data();
        for (int i = 0; i < no; ++i) outsPtr[(size_t) i] = i < 2 ? shm->audioOut[i] : scratch[(size_t) (ni + i)].data();
    }
    void finishBlock() { InterlockedExchange (&shm->hostReady, 2); if (hDoneEv) SetEvent (hDoneEv); }
    void processAudioAndMidi()
    {
        std::lock_guard<std::mutex> lk (procLock);
        if (! audioReady || ! effect) return;
        // 1 -> 3 (isleniyor): koprunun bu blogu geri almasini engeller
        if (InterlockedCompareExchange (&shm->hostReady, 3, 1) != 1) return;
        int n = shm->blockSize; if (n <= 0 || n > 4096) { finishBlock(); return; }
        double sr = shm->sampleRate > 0 ? shm->sampleRate : 44100.0;
        // Sadece sample rate degisirse veya blok bildirilen maksimumu asarsa yeniden baslat (DAW'in degisken blok boylarinda durmaz)
        if (sr != lastSr || n > lastBlock) { lastSr = sr; lastBlock = juce::jmax (lastBlock, n); effect->dispatcher (effect, 72, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 12, 0, 0, nullptr, 0.0f); effect->dispatcher (effect, 10, 0, 0, nullptr, (float) lastSr); effect->dispatcher (effect, 11, 0, lastBlock, nullptr, 0.0f); effect->dispatcher (effect, 12, 0, 1, nullptr, 0.0f); effect->dispatcher (effect, 71, 0, 0, nullptr, 0.0f); }
        if (shm->midiCount > 0) { int c = juce::jmin (256, (int) shm->midiCount); for (int i = 0; i < c; ++i) { evPool[i] = VstMidiEv(); evPool[i].deltaFrames = juce::jlimit (0, n - 1, (int) shm->midiEvents[i].sampleOffset); std::memcpy (evPool[i].midiData, shm->midiEvents[i].data, 4); evList.events[i] = &evPool[i]; } evList.numEvents = c; effect->dispatcher (effect, 25, 0, 0, &evList, 0.0f); }
        updateTimeInfo();
        for (auto* o : outsPtr) std::memset (o, 0, sizeof (float) * (size_t) n);
        if (effect->processReplacing) effect->processReplacing (effect, insPtr.data(), outsPtr.data(), n);
        if (effect->numOutputs == 1) std::memcpy (shm->audioOut[1], shm->audioOut[0], sizeof (float) * (size_t) n);
        shm->samplePos += (double) n; finishBlock();
    }
    static intptr_t __cdecl hostCb (VstAEffect* fx, int32_t op, int32_t, intptr_t, void* ptr, float)
    {
        auto* app = fx ? (LegacyHostApp*) fx->user : nullptr;
        if (op == 1) return 2400; if (op == 6) return 1;
        if (op == 7 && app && app->shm) { app->updateTimeInfo(); return (intptr_t) &app->gTimeInfo; }
        if (op == 15 && app && app->topHwnd) { app->fitExact(); return 1; } if (op == 38) return 1; if (op == 10 && app && app->shm) return (intptr_t) ((app->shm->bpm > 10.0 ? app->shm->bpm : 120.0) * 10000.0);
        if (op == 16 && app && app->shm) return (intptr_t) app->shm->sampleRate; if (op == 17 && app && app->shm) return app->shm->blockSize;
        if (op == 23) return 2;
        if (op == 32 && ptr) { std::memcpy (ptr, "Salih Dilovan", 14); return 1; }
        if (op == 33 && ptr) { std::memcpy (ptr, "SD Legacy Host", 15); return 1; }
        if (op == 37) return 1;
        return 0;
    }
    juce::String memName; HANDLE hMap = nullptr, hReqEv = nullptr, hDoneEv = nullptr; SharedBridgeMemory* shm = nullptr; HMODULE hDll = nullptr; VstAEffect* effect = nullptr; int lastProg = -1, curW = 0, curH = 0, lastBlock = 0; double lastSr = 0.0;
    HWND topHwnd = nullptr; std::mutex procLock; std::vector<std::vector<float>> scratch; std::vector<float*> insPtr, outsPtr; VstMidiEv evPool[256]; VstEvs evList; std::atomic<bool> audioRunning { false }, audioReady { false }; std::thread audioThread;
};
START_JUCE_APPLICATION (LegacyHostApp)





