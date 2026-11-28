// Dead Space 2 United by Richard Hafer.
// Proximity voice chat ([Voip] in DS2United.ini, coop_voip.h, 26.11.). The microphone is read
// on a thread of its own (winmm's waveIn, loaded at run time: 16 kHz mono, 40 ms buffers) only
// while a session with partners runs; a frame goes out while the talk gate is open (voice
// activation, or push to talk). Frames go to the game thread and out as 'VOIC' packets (336
// bytes, IMA ADPCM; the host passes them on). Each partner's voice is a streaming XAudio2
// source of the voice packs' engine, placed like their lines (voices::Place: from the
// speaker's head, muffled behind a wall and heard around it along the walk, the game's Voice
// slider), then faded with the distance: full within [Voip] Near, silent at [Voip] Range.
// Outside a level (no heads) everyone is heard at full volume.
namespace voices {
namespace voip {
bool enabled = true, installed = false;
int mode = coop_voip::kVoice, talkKey = 0x54, micGain = 100, volumePercent = 100, device = -1;
float threshold = 700.0f, nearM = 4.0f, rangeM = 40.0f;
DWORD hangMs = 500;

// --- the microphone (its own thread) ---
using WaveInOpenFn = MMRESULT(WINAPI*)(LPHWAVEIN, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
using WaveInHdrFn = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
using WaveInFn = MMRESULT(WINAPI*)(HWAVEIN);
using WaveInNumFn = UINT(WINAPI*)();
WaveInOpenFn inOpen = nullptr;
WaveInHdrFn inPrepare = nullptr, inUnprepare = nullptr, inAdd = nullptr;
WaveInFn inStart = nullptr, inReset = nullptr, inClose = nullptr;
WaveInNumFn inCount = nullptr;
volatile LONG wantMic = 0, micOpen = 0, micFailures = 0, framesRead = 0, framesTalked = 0, framesQueuedOut = 0, framesDroppedOut = 0;
volatile LONG talkingNow = 0;
MMRESULT lastMicError = 0;
SRWLOCK outLock = SRWLOCK_INIT;
struct OutFrame { int16_t predictor; uint8_t index, level; uint8_t data[coop_voip::kFrameBytes]; };
std::vector<OutFrame> outFrames;
bool OwnWindowFocused() {
    DWORD pid = 0;
    const HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}
DWORD WINAPI MicThread(void*) {
    constexpr unsigned kBuffers = 4;
    static int16_t samples[kBuffers][coop_voip::kFrameSamples];
    WAVEHDR headers[kBuffers]{};
    HWAVEIN in = nullptr;
    const HANDLE ready = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    coop_voip::Coder coder{};
    coop_voip::Gate gate{};
    for (;;) {
        const bool want = InterlockedCompareExchange(&wantMic, 0, 0) != 0;
        if (want && !in) {
            WAVEFORMATEX f{};
            f.wFormatTag = WAVE_FORMAT_PCM;
            f.nChannels = 1;
            f.nSamplesPerSec = coop_voip::kRate;
            f.wBitsPerSample = 16;
            f.nBlockAlign = 2;
            f.nAvgBytesPerSec = coop_voip::kRate * 2;
            const MMRESULT r = inOpen(&in, device < 0 ? WAVE_MAPPER : static_cast<UINT>(device), &f, reinterpret_cast<DWORD_PTR>(ready), 0, CALLBACK_EVENT);
            if (r != MMSYSERR_NOERROR) {
                in = nullptr;
                lastMicError = r;
                InterlockedIncrement(&micFailures);
                Sleep(5000);   // no microphone (or it is taken): tried again now and then
                continue;
            }
            for (unsigned i = 0; i < kBuffers; ++i) {
                headers[i] = WAVEHDR{};
                headers[i].lpData = reinterpret_cast<LPSTR>(samples[i]);
                headers[i].dwBufferLength = sizeof(samples[i]);
                inPrepare(in, &headers[i], sizeof(WAVEHDR));
                inAdd(in, &headers[i], sizeof(WAVEHDR));
            }
            inStart(in);
            coder = coop_voip::Coder{};
            InterlockedExchange(&micOpen, 1);
            continue;
        }
        if (!want && in) {
            inReset(in);
            for (unsigned i = 0; i < kBuffers; ++i) inUnprepare(in, &headers[i], sizeof(WAVEHDR));
            inClose(in);
            in = nullptr;
            InterlockedExchange(&micOpen, 0);
            InterlockedExchange(&talkingNow, 0);
            continue;
        }
        if (!in) { Sleep(200); continue; }
        WaitForSingleObject(ready, 200);
        for (unsigned i = 0; i < kBuffers; ++i) {
            WAVEHDR& h = headers[i];
            if (!(h.dwFlags & WHDR_DONE)) continue;
            const size_t count = h.dwBytesRecorded / 2;
            if (count == coop_voip::kFrameSamples) {
                InterlockedIncrement(&framesRead);
                int16_t* s = samples[i];
                coop_voip::Amplify(s, count, micGain);
                const float rms = coop_voip::Rms(s, count);
                const bool key = mode == coop_voip::kPushToTalk && OwnWindowFocused() && (GetAsyncKeyState(talkKey) & 0x8000) != 0;
                const bool talk = gate.Talk(mode, rms, threshold, key, GetTickCount(), hangMs);
                InterlockedExchange(&talkingNow, talk ? 1 : 0);
                if (talk) {
                    OutFrame f{};
                    f.predictor = static_cast<int16_t>(coder.predictor);
                    f.index = static_cast<uint8_t>(coder.index);
                    f.level = coop_voip::Level(rms);
                    coop_voip::Encode(coder, s, count, f.data);
                    InterlockedIncrement(&framesTalked);
                    AcquireSRWLockExclusive(&outLock);
                    if (outFrames.size() < 12) { outFrames.push_back(f); InterlockedIncrement(&framesQueuedOut); }
                    else InterlockedIncrement(&framesDroppedOut);
                    ReleaseSRWLockExclusive(&outLock);
                } else {
                    coder = coop_voip::Coder{};   // the next talk starts clean
                }
            }
            h.dwFlags &= ~WHDR_DONE;
            inAdd(in, &h, sizeof(WAVEHDR));
        }
    }
}

// --- out (the game thread) ---
uint16_t seq = 0;
volatile LONG packetsSent = 0, packetsIn = 0, packetsLate = 0, packetsBad = 0, framesPlayed = 0, framesOverflow = 0, voiceFails = 0;
void SendQueued() {
    std::vector<OutFrame> frames;
    AcquireSRWLockExclusive(&outLock);
    frames.swap(outFrames);
    ReleaseSRWLockExclusive(&outLock);
    if (!network || !peerReadiness.token) return;
    for (const OutFrame& f : frames) {
        coop_voip::Packet p{};
        p.token = peerReadiness.token;
        p.machine = static_cast<uint8_t>(machineIndex);
        p.seq = seq++;
        p.predictor = f.predictor;
        p.index = f.index;
        p.level = f.level;
        std::memcpy(p.data, f.data, sizeof(p.data));
        if (SendToPeers(&p, sizeof(p)) > 0) InterlockedIncrement(&packetsSent);
    }
}

// --- in: one stream for each partner who talks ---
struct Stream {
    Active a;                       // the voice packs' voice record: placed by voices::Place
    int16_t ring[8][coop_voip::kFrameSamples]{};
    unsigned ringAt = 0;
    uint16_t lastSeq = 0;
    bool haveSeq = false;
    DWORD lastAt = 0, startedAt = 0;
    uint8_t level = 0;
};
std::map<unsigned, std::unique_ptr<Stream>> streams;   // by machine index
const int16_t kSilence[coop_voip::kFrameSamples] = {};
volatile LONG talkLines = 0;
bool Open(Stream& s) {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 1;
    f.nSamplesPerSec = coop_voip::kRate;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 2;
    f.nAvgBytesPerSec = coop_voip::kRate * 2;
    if (!engine || FAILED(engine->CreateSourceVoice(&s.a.voice, &f, XAUDIO2_VOICE_USEFILTER, 2.0f))) {
        s.a.voice = nullptr;
        InterlockedIncrement(&voiceFails);
        return false;
    }
    s.a.started = true;
    s.a.voice->Start(0);
    return true;
}
bool Submit(Stream& s, const int16_t* samples) {
    XAUDIO2_BUFFER b{};
    b.AudioBytes = coop_voip::kFrameSamples * 2;
    b.pAudioData = reinterpret_cast<const BYTE*>(samples);
    return SUCCEEDED(s.a.voice->SubmitSourceBuffer(&b));
}
bool OnPacket(const void* data, int size) {
    if (size != static_cast<int>(sizeof(coop_voip::Packet))) return false;
    coop_voip::Packet p{};
    std::memcpy(&p, data, sizeof(p));
    if (!coop_voip::Valid(p)) { InterlockedIncrement(&packetsBad); return false; }
    if (!KnownPeerToken(p.token)) return false;
    InterlockedIncrement(&packetsIn);
    if (!installed || p.machine == (machineIndex & 0xFF)) return true;
    auto& slot = streams[p.machine];
    if (!slot) {
        slot = std::make_unique<Stream>();
        slot->a.key = p.machine;
    }
    Stream& s = *slot;
    const DWORD now = GetTickCount();
    // an older frame than the last (a reordered datagram) is skipped; a long pause starts anew
    if (s.haveSeq && now - s.lastAt < 1000 && static_cast<int16_t>(p.seq - s.lastSeq) <= 0) { InterlockedIncrement(&packetsLate); return true; }
    s.haveSeq = true;
    s.lastSeq = p.seq;
    if (now - s.lastAt > 1500 && InterlockedIncrement(&talkLines) <= 100) gate::Event("voip: machine %u talks", static_cast<unsigned>(p.machine));
    s.lastAt = now;
    s.level = p.level;
    if (!s.a.voice && !Open(s)) return true;
    XAUDIO2_VOICE_STATE st{};
    s.a.voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    if (st.BuffersQueued >= 6) { InterlockedIncrement(&framesOverflow); return true; }   // too far behind: this one is dropped
    if (!st.BuffersQueued) {
        Submit(s, kSilence);   // 40 ms of slack against the network's jitter
        s.startedAt = now;
        voices::Place(s.a, now);
    }
    int16_t* out = s.ring[s.ringAt++ % 8];
    coop_voip::Coder c{p.predictor, p.index};
    coop_voip::Decode(c, p.data, sizeof(p.data), out);
    if (Submit(s, out)) InterlockedIncrement(&framesPlayed);
    return true;
}
// The distance between this Isaac's head and the speaker's; false outside a level.
bool Distance(unsigned key, float& d) {
    float mouth[3]{}, ear[3]{};
    const uint32_t self = LocalSlotZeroEntity();
    if (!HeadOf(key, mouth) || !self || !Read(self + 0xC0, ear, sizeof(ear))) return false;
    ear[1] += 1.6f;
    const float dx = mouth[0] - ear[0], dy = mouth[1] - ear[1], dz = mouth[2] - ear[2];
    d = std::sqrt(dx * dx + dy * dy + dz * dz);
    return std::isfinite(d);
}
void Tick(DWORD now) {
    if (!installed) return;
    const bool session = network && peerTable.Count() > 0;
    InterlockedExchange(&wantMic, session && mode != coop_voip::kOff ? 1 : 0);
    SendQueued();
    for (auto it = streams.begin(); it != streams.end();) {
        Stream& s = *it->second;
        if (now - s.lastAt > 30000 || !session) {
            if (s.a.voice) { s.a.voice->DestroyVoice(); s.a.voice = nullptr; }
            it = streams.erase(it);
            continue;
        }
        if (s.a.voice && now - s.lastAt < 2000 && now - s.a.updateAt >= 30) {
            s.a.updateAt = now;
            voices::Place(s.a, now);   // direction, walls, the Voice slider
            float d = 0.0f;
            const float range = Distance(s.a.key, d) ? coop_voip::RangeGain(d, nearM, rangeM) : 1.0f;
            // voices::Place fades with its own 3..60 m; proximity is ours: the open-air gain
            // within reach, the wall's and the walk's muffling kept
            const float wall = s.a.blocked ? (s.a.haveVia ? 0.75f : 0.45f) : 1.0f;
            const float slider = followGameVolume ? gameVolumes.voice : 1.0f;
            s.a.voice->SetVolume(range * wall * slider * volumePercent / 100.0f);
        }
        ++it;
    }
}
// Who talks now (a partner's frame within 0.3 s, or this machine's gate open).
bool Talking(unsigned key) {
    if (key == (machineIndex & 0xFF)) return InterlockedCompareExchange(&talkingNow, 0, 0) != 0;
    const auto it = streams.find(key);
    return it != streams.end() && GetTickCount() - it->second->lastAt < 300;
}
void Install(FILE* log, const std::string& ini) {
    enabled = GetPrivateProfileIntA("Voip", "Enabled", 1, ini.c_str()) != 0;
    mode = static_cast<int>(GetPrivateProfileIntA("Voip", "Mode", coop_voip::kVoice, ini.c_str()));
    if (mode < coop_voip::kOff || mode > coop_voip::kPushToTalk) mode = coop_voip::kVoice;
    talkKey = static_cast<int>(GetPrivateProfileIntA("Voip", "TalkKey", 0x54, ini.c_str()));
    threshold = static_cast<float>(GetPrivateProfileIntA("Voip", "Threshold", 700, ini.c_str()));
    hangMs = static_cast<DWORD>(GetPrivateProfileIntA("Voip", "HangMs", 500, ini.c_str()));
    micGain = static_cast<int>(GetPrivateProfileIntA("Voip", "MicGain", 100, ini.c_str()));
    if (micGain < 10) micGain = 10;
    if (micGain > 800) micGain = 800;
    volumePercent = static_cast<int>(GetPrivateProfileIntA("Voip", "Volume", 100, ini.c_str()));
    if (volumePercent < 0) volumePercent = 0;
    if (volumePercent > 300) volumePercent = 300;
    nearM = static_cast<float>(GetPrivateProfileIntA("Voip", "Near", 4, ini.c_str()));
    rangeM = static_cast<float>(GetPrivateProfileIntA("Voip", "Range", 40, ini.c_str()));
    device = static_cast<int>(GetPrivateProfileIntA("Voip", "Device", -1, ini.c_str()));
    if (!enabled) { std::fprintf(log, "voip off ([Voip] Enabled=0)\n"); return; }
    const HMODULE winmm = LoadLibraryW(L"winmm.dll");
    if (winmm) {
        inOpen = reinterpret_cast<WaveInOpenFn>(GetProcAddress(winmm, "waveInOpen"));
        inPrepare = reinterpret_cast<WaveInHdrFn>(GetProcAddress(winmm, "waveInPrepareHeader"));
        inUnprepare = reinterpret_cast<WaveInHdrFn>(GetProcAddress(winmm, "waveInUnprepareHeader"));
        inAdd = reinterpret_cast<WaveInHdrFn>(GetProcAddress(winmm, "waveInAddBuffer"));
        inStart = reinterpret_cast<WaveInFn>(GetProcAddress(winmm, "waveInStart"));
        inReset = reinterpret_cast<WaveInFn>(GetProcAddress(winmm, "waveInReset"));
        inClose = reinterpret_cast<WaveInFn>(GetProcAddress(winmm, "waveInClose"));
        inCount = reinterpret_cast<WaveInNumFn>(GetProcAddress(winmm, "waveInGetNumDevs"));
    }
    const bool micApi = inOpen && inPrepare && inUnprepare && inAdd && inStart && inReset && inClose;
    if (!engine && !OpenDevice(log)) { std::fprintf(log, "voip: no audio output: off\n"); return; }
    installed = true;   // partners are heard even without a microphone here
    if (micApi && mode != coop_voip::kOff) {
        const HANDLE thread = CreateThread(nullptr, 0, MicThread, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
        else std::fprintf(log, "voip: no microphone thread: this machine only listens\n");
    }
    std::fprintf(log, "voip on: %s%s, mic gain %d%%, threshold %.0f, heard in full within %.0f m and up to %.0f m, volume %d%%; %u recording device(s)%s\n",
                 mode == coop_voip::kPushToTalk ? "push to talk, key " : mode == coop_voip::kVoice ? "voice activation" : "listen only",
                 mode == coop_voip::kPushToTalk ? std::to_string(talkKey).c_str() : "", micGain, threshold, nearM, rangeM, volumePercent,
                 inCount ? inCount() : 0u, micApi ? "" : " (winmm missing: this machine only listens)");
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG sum = micOpen + micFailures * 3 + packetsSent / 25 + packetsIn / 25 + packetsLate * 7 + framesOverflow * 11 + voiceFails * 13;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "voip mic open=%ld failures=%ld (last error %u) read=%ld talked=%ld dropped=%ld | sent=%ld in=%ld late=%ld bad=%ld played=%ld overflow=%ld voice_fails=%ld streams=%zu\n",
                 micOpen, micFailures, static_cast<unsigned>(lastMicError), framesRead, framesTalked, framesDroppedOut, packetsSent, packetsIn, packetsLate,
                 packetsBad, framesPlayed, framesOverflow, voiceFails, streams.size());
}
}  // namespace voip
}  // namespace voices
