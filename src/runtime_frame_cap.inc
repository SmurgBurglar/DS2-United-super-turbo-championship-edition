// Dead Space 2 United by Richard Hafer.
// Frame cap. The elevator hangs of 10.09. and 12.09. were not the game's own
// high FPS trouble but a load race between the level and the pool request
// (see runtime_zone_unload.inc); a cap only made the pool win it. The cap stays
// for players who want it. The main loop calls 0x007701C0 exactly once per
// frame (its only caller is the loop at 0x0042F876; it bumps the frame counter
// at 0x0204D410 and sends the per-frame message), so the call is wrapped and
// the wrapper does not return before the frame's share of time is over.
// Sleep for the coarse part with the timer period at 1 ms, spin for the last
// two milliseconds. FpsCap=0 switches it off; VSync on top is harmless.
namespace zone_unload { void FrameSweep(); }   // runtime_zone_unload.inc
namespace frame_cap {
safetyhook::InlineHook tickHook;
safetyhook::MidHook presentationHook, nativePaceHook;
bool installed = false;
bool independent = false;
std::atomic<unsigned> fpsCap{60};
unsigned pacedRate = 0;
std::string capIni;
settings_ini::Watch capWatch;
FILE* capLog = nullptr;
LARGE_INTEGER frequency{}, lastFrame{};
volatile LONG frames = 0, slept = 0;

// The common presentation builder has finished selecting the interval at
// this point. ESI holds D3DPRESENT_PARAMETERS, whose last field is the interval.
void OnPresentation(SafetyHookContext& ctx) {
    if (!independent || !ctx.esi) return;
    constexpr uint32_t immediate = 0x80000000u;
    WriteBytes(ctx.esi + 0x34, &immediate, sizeof(immediate));
}
void OnNativePace(SafetyHookContext& ctx) {
    // Skip the native refresh-derived sleep. The caller still pops its argument.
    if (independent) ctx.eip = base + 0xFCD304;
}
void InstallIndependent(FILE* log, const std::string& ini) {
    if (!ConfigInt(ini, "Display", "IndependentFrameRate", 0, 0, 1)) return;
    static const unsigned char kPresentation[] = {0x8B, 0x44, 0x24, 0x28, 0x3B, 0xC5, 0x74, 0x09};
    static const unsigned char kNativePace[] = {0xE8, 0xFC, 0xDE, 0xFF, 0xFF, 0x83, 0xC4, 0x04};
    independent = hook_site::InstallMid(log, "independent frame rate presentation", base + 0xFCBC4F,
                                        kPresentation, sizeof(kPresentation), OnPresentation, presentationHook) &&
                  hook_site::InstallMid(log, "independent frame rate native limiter", base + 0xFCD2FF,
                                        kNativePace, sizeof(kNativePace), OnNativePace, nativePaceHook);
    std::fprintf(log, "frame_cap independent=%d (native VSync and refresh pacing bypassed when active)\n", independent);
}

unsigned ReadCap(const std::string& ini) {
    const int fps = ConfigInt(ini, "DS2Randomizer", "FpsCap", 60, 0, 240);
    return fps ? (std::max)(30, fps) : 0;
}

void ApplyCap(unsigned cap) {
    if (cap == pacedRate) return;
    if ((cap == 0) != (pacedRate == 0)) {
        using TimerPeriod = UINT(WINAPI*)(UINT);
        static HMODULE winmm = LoadLibraryA("winmm.dll");
        static auto begin = winmm ? reinterpret_cast<TimerPeriod>(GetProcAddress(winmm, "timeBeginPeriod")) : nullptr;
        static auto end = winmm ? reinterpret_cast<TimerPeriod>(GetProcAddress(winmm, "timeEndPeriod")) : nullptr;
        static bool periodSet = false;
        if (cap && begin && end) periodSet = begin(1) == 0;
        if (!cap && periodSet) { end(1); periodSet = false; }
    }
    pacedRate = cap;
    lastFrame = {};
}

void Pace(unsigned cap) {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (lastFrame.QuadPart) {
        const LONGLONG interval = frequency.QuadPart / cap;
        const LONGLONG due = lastFrame.QuadPart + interval;
        if (now.QuadPart < due) {
            const LONGLONG spinTicks = frequency.QuadPart / 500;   // 2 ms
            while (due - now.QuadPart > spinTicks) {
                Sleep(1);
                QueryPerformanceCounter(&now);
            }
            while (now.QuadPart < due) {
                YieldProcessor();
                QueryPerformanceCounter(&now);
            }
            InterlockedIncrement(&slept);
        }
        // a stall longer than a frame does not owe time to the next one
        lastFrame.QuadPart = now.QuadPart - due > interval ? now.QuadPart : due;
    } else {
        lastFrame = now;
    }
}

void __cdecl OnFrameTick() {
    tickHook.call<void>();
    InterlockedIncrement(&frames);
    perfdiag::FrameTick();
    exit_guard::FrameTick();
    zone_unload::FrameSweep();
    if (survivalFrameTick) survivalFrameTick();
    ds2_watchdog_runtime::FrameWork();
    if (capWatch.Changed(capIni.c_str(), GetTickCount())) {
        const unsigned next = ReadCap(capIni);
        if (next != fpsCap.exchange(next, std::memory_order_relaxed))
            std::fprintf(capLog, "frame_cap live fps=%u\n", next);
    }
    const unsigned cap = fpsCap.load(std::memory_order_relaxed);
    ApplyCap(cap);
    if (cap) Pace(cap);
}

bool Install(FILE* log, const std::string& ini) {
    capIni = ini;
    capLog = log;
    capWatch.Start(ini.c_str());
    const unsigned cap = ReadCap(ini);
    fpsCap.store(cap, std::memory_order_relaxed);
    // mov eax,[0x0204D414] / sub esp,0xC / cmp eax,[0x0204D418] / je
    static const unsigned char kSite[] = {0xA1,0x14,0xD4,0x04,0x02,0x83,0xEC,0x0C,0x3B,0x05,0x18,0xD4,0x04,0x02,0x74,0x05};
    QueryPerformanceFrequency(&frequency);
    if (!frequency.QuadPart) return false;
    // Other plugins wrap the same call. Taken under the shared lock and chained
    // behind whichever got there first; refusing used to leave the game
    // uncapped exactly when another plugin was loaded.
    if (!hook_site::Install(log, "frame_cap", base + 0x3701C0, kSite, sizeof(kSite),
                            reinterpret_cast<void*>(OnFrameTick), tickHook))
        return false;
    installed = true;
    InstallIndependent(log, ini);
    // FpsCap=0 keeps the hook as a plain frame counter, so uncapped logs show the rate.
    if (cap) std::fprintf(log, "frame_cap fps=%u\n", cap);
    else std::fprintf(log, "frame_cap off (FpsCap=0), counting frames only\n");
    return true;
}

void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    static DWORD lastTick = 0;
    const LONG now = InterlockedCompareExchange(&frames, 0, 0);
    if (now / 3000 != last / 3000) {
        const DWORD tick = GetTickCount();
        const double measured = last >= 0 && tick != lastTick ? (now - last) * 1000.0 / (tick - lastTick) : 0.0;
        std::fprintf(log, "frame_cap frames=%ld paced=%ld fps=%u measured_fps=%.0f\n", now,
                     InterlockedCompareExchange(&slept, 0, 0), fpsCap.load(std::memory_order_relaxed), measured);
        last = now;
        lastTick = tick;
    }
}
}  // namespace frame_cap
