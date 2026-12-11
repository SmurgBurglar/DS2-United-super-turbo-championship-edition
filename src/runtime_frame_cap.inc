// Dead Space 2 United by Richard Hafer.
// The per-frame tick. The main loop calls 0x007701C0 exactly once per frame
// (its only caller is the loop at 0x0042F876; it bumps the frame counter at
// 0x0204D410 and sends the per-frame message), so the call is wrapped and the
// mod's per-frame work runs behind it. 0.1.3.374: the FpsCap limiter and the
// Independent FPS presentation hooks are gone; the game paces itself (VSync,
// refresh rate) and this only counts frames for the log. The namespace keeps
// its name: other modules test frame_cap::installed.
namespace zone_unload { void FrameSweep(); }   // runtime_zone_unload.inc
namespace frame_cap {
safetyhook::InlineHook tickHook;
bool installed = false;
volatile LONG frames = 0;

void __cdecl OnFrameTick() {
    tickHook.call<void>();
    InterlockedIncrement(&frames);
    perfdiag::FrameTick();
    exit_guard::FrameTick();
    zone_unload::FrameSweep();
    if (survivalFrameTick) survivalFrameTick();
    ds2_watchdog_runtime::FrameWork();
}

bool Install(FILE* log, const std::string&) {
    // mov eax,[0x0204D414] / sub esp,0xC / cmp eax,[0x0204D418] / je
    static const unsigned char kSite[] = {0xA1,0x14,0xD4,0x04,0x02,0x83,0xEC,0x0C,0x3B,0x05,0x18,0xD4,0x04,0x02,0x74,0x05};
    // Other plugins wrap the same call: taken under the shared lock and
    // chained behind whichever got there first.
    if (!hook_site::Install(log, "frame_cap", base + 0x3701C0, kSite, sizeof(kSite),
                            reinterpret_cast<void*>(OnFrameTick), tickHook))
        return false;
    installed = true;
    std::fprintf(log, "frame_cap: frame tick only (the mod's FPS cap and Independent FPS were removed in 0.1.3.374)\n");
    return true;
}

void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    static DWORD lastTick = 0;
    const LONG now = InterlockedCompareExchange(&frames, 0, 0);
    if (now / 3000 != last / 3000) {
        const DWORD tick = GetTickCount();
        const double measured = last >= 0 && tick != lastTick ? (now - last) * 1000.0 / (tick - lastTick) : 0.0;
        std::fprintf(log, "frame_cap frames=%ld measured_fps=%.0f\n", now, measured);
        last = now;
        lastTick = tick;
    }
}
}  // namespace frame_cap
