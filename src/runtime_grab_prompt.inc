// Dead Space 2 United by Richard Hafer.
// Dead Space 2 United: the grab prompt (0.1.3.377).
//
// The user: "change how enemy grabs work from requiring the player to rapidly press use to
// requiring the player to press either the a,b,x,y for controller or w,a,s,d for keyboard or the
// enemy will do 60% of the players max health of damage, meaning that 2 failed qte's are
// guaranteed fatal."
//
// A grab is a PairedAttackCoordinator (runtime_coop_bot.inc, OnPacUpdate): stage +0x6C is 3 while
// the defender struggles, flag 4 at +0x68 says this machine's player is the defender, and the
// game's Update adds each "shakeoff" press to the meter +0xA8 and raises the break flag 8 once the
// meter reaches +0xB0. While this machine's own Isaac struggles:
//  - one button is picked at random and shown in the centre banner: A/B/X/Y on a controller,
//    W/A/S/D on the keyboard (the same slot on either: A=W, B=A, X=S, Y=D). Which set is shown
//    follows the Extra page's UI Button Prompts (Auto: a connected controller shows A/B/X/Y);
//  - the meter is kept at 0 after every Update, so mashing use no longer frees him;
//  - the right button, pressed (not merely held from before) within GrabPromptMs, fills the meter
//    and raises the break: he is free;
//  - a wrong button, or nothing in time, costs GrabFailDamage percent (60) of his maximum health
//    through the engine's own health path (hits::ApplyDamage) and then frees him, so two failed
//    prompts kill even from full health.
// Only the machine that owns the grab acts (bot::PacAuthoritative). The bots keep their own
// escape (NecroGrabEscape). Greppable: "grab prompt:".
// [Gameplay] GrabPrompt (1; 0 = the game's mashing) / GrabPromptMs (1500) / GrabFailDamage (60).
namespace grab_prompt {

bool enabled = true;
DWORD windowMs = 1500;
float failShare = 0.6f;
volatile LONG prompts = 0, passes = 0, wrongs = 0, timeouts = 0, endedEarly = 0, damageFaults = 0;

struct XPad { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
using XGetState = DWORD(WINAPI*)(DWORD, XPad*);
XGetState xGet = nullptr;
bool xTried = false;
constexpr WORD kPadButtons[4] = {0x1000, 0x2000, 0x4000, 0x8000};   // A, B, X, Y (XINPUT_GAMEPAD_*)
constexpr int kKeys[4] = {'W', 'A', 'S', 'D'};
constexpr const char* kPadNames[4] = {"A", "B", "X", "Y"};
constexpr const char* kKeyNames[4] = {"W", "A", "S", "D"};

XGetState XInput() {
    if (xTried) return xGet;
    xTried = true;
    for (const char* dll : {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"}) {
        HMODULE m = GetModuleHandleA(dll);
        if (!m) m = LoadLibraryA(dll);
        if (m && (xGet = reinterpret_cast<XGetState>(GetProcAddress(m, "XInputGetState")))) {
            gate::Event("grab prompt: controller input read through %s", dll);
            break;
        }
    }
    return xGet;
}

// Bit i: the slot-i button down on any controller (low 4 bits) / key down (high 4 bits).
unsigned Inputs(bool& padConnected) {
    unsigned down = 0;
    padConnected = false;
    if (XGetState get = XInput()) {
        for (DWORD i = 0; i < 4; ++i) {
            XPad pad{};
            if (get(i, &pad) != 0) continue;
            padConnected = true;
            for (int b = 0; b < 4; ++b) if (pad.buttons & kPadButtons[b]) down |= 1u << b;
        }
    }
    if (necro::GameWindowFocused())
        for (int k = 0; k < 4; ++k) if (GetAsyncKeyState(kKeys[k]) & 0x8000) down |= 0x10u << k;
    return down;
}

struct Struggle {
    uint32_t pac = 0, defender = 0;
    int slot = 0;
    unsigned held = 0;          // inputs already down when the prompt appeared: they need a fresh press
    DWORD start = 0;
    bool resolved = false, freed = false, pad = false;
};
Struggle st;

void Fail(const char* why, DWORD now) {
    float max = 0.0f, before = 0.0f, after = 0.0f;
    const uint32_t component = st.defender ? hits::FindHealthComponent(st.defender) : 0;
    if (component && Read(component + hits::kHealthMax, &max, 4) && max > 0.0f && Read(component + hits::kHealthCurrent, &before, 4)) {
        hits::ApplyDamage(st.defender, max * failShare);
        Read(component + hits::kHealthCurrent, &after, 4);
    } else InterlockedIncrement(&damageFaults);
    char line[96];
    std::snprintf(line, sizeof(line), "The grab cost %.0f%% of your health", failShare * 100.0f);
    overlay::ShowBanner(why[0] == 'w' ? "WRONG BUTTON" : "TOO SLOW", line, 1500);
    gate::Event("grab prompt: FAILED (%s) after %.2f s: health %.0f -> %.0f of %.0f (%.0f%% of max)%s", why, (now - st.start) / 1000.0f, before, after, max,
                failShare * 100.0f, component ? "" : " - no health component found, no damage");
}

// Called by bot::OnPacUpdate for every coordinator update. True: handled here (the game's Update
// already called through `original`).
bool Handle(void* self, void (*original)(void*)) {
    if (!enabled) return false;
    const uint32_t pac = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self));
    uint8_t flags = 0;
    int32_t stage = 0;
    if (!Read(pac + bot::kPacFlags, &flags, 1) || !(flags & bot::kPacLocalDefender) || !Read(pac + bot::kPacStage, &stage, 4)) return false;
    const DWORD now = GetTickCount();
    if (stage != bot::kPacStruggle) {
        if (st.pac == pac) {
            if (!st.resolved) {
                InterlockedIncrement(&endedEarly);
                overlay::HideBanner();
                gate::Event("grab prompt: the struggle ended (stage %d) after %.2f s before the prompt was answered", stage, (now - st.start) / 1000.0f);
            }
            st = Struggle{};
        }
        return false;
    }
    if (!bot::PacAuthoritative(pac)) return false;
    if (st.pac != pac) {
        uint32_t defenderRef = 0;
        float threshold = 0.0f;
        bool padConnected = false;
        st = Struggle{};
        st.pac = pac;
        st.start = now;
        st.defender = Read(pac + bot::kPacDefender, &defenderRef, 4) && defenderRef > 0x10010 ? defenderRef - 0x10 : 0;
        st.slot = static_cast<int>(((now * 2654435761u) >> 13) & 3u);
        st.held = Inputs(padConnected);
        const int device = native_settings::promptDevice.load(std::memory_order_relaxed);
        st.pad = device == 2 || (device == 0 && padConnected);
        Read(pac + bot::kPacThreshold, &threshold, 4);
        char line[64];
        std::snprintf(line, sizeof(line), "Press  %s", st.pad ? kPadNames[st.slot] : kKeyNames[st.slot]);
        overlay::ShowBanner("GRABBED", line, windowMs);
        InterlockedIncrement(&prompts);
        gate::Event("grab prompt: grabbed (coordinator %08X, Isaac %08X, game break at %.1f): press %s (controller %s / key %s) within %u ms, shown as %s",
                    pac, st.defender, threshold, kPadNames[st.slot], kPadNames[st.slot], kKeyNames[st.slot], windowMs, st.pad ? "controller" : "keyboard");
    }
    if (!st.resolved) {
        bool padConnected = false;
        const unsigned down = Inputs(padConnected);
        const unsigned fresh = down & ~st.held;
        st.held &= down;   // a button let go counts again on its next press
        const unsigned right = (1u << st.slot) | (0x10u << st.slot);
        if (fresh & right) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&passes);
            overlay::ShowBanner("BROKE FREE", "", 700);
            gate::Event("grab prompt: passed in %.2f s", (now - st.start) / 1000.0f);
        } else if (fresh) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&wrongs);
            Fail("wrong button", now);
        } else if (now - st.start >= windowMs) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&timeouts);
            Fail("no press in time", now);
        }
    }
    float threshold = 0.0f;
    Read(pac + bot::kPacThreshold, &threshold, 4);
    if (st.freed) {
        // Free him the game's way: a full meter for its own check, then the break flag in case
        // its 500 ms minimum has not passed yet.
        const float full = threshold > 0.0f ? threshold + 1.0f : 1000.0f;
        WriteBytes(pac + bot::kPacMeter, &full, 4);
        original(self);
        uint8_t after = 0;
        if (Read(pac + bot::kPacFlags, &after, 1) && !(after & bot::kPacBreak)) {
            after |= bot::kPacBreak;
            WriteBytes(pac + bot::kPacFlags, &after, 1);
        }
        return true;
    }
    original(self);
    float meter = 0.0f;
    if (Read(pac + bot::kPacMeter, &meter, 4) && meter != 0.0f) {
        const float zero = 0.0f;   // mashing use counts for nothing now
        WriteBytes(pac + bot::kPacMeter, &zero, 4);
    }
    return true;
}

bool Wanted() { return enabled; }

void Load(const std::string& ini, FILE* log) {
    enabled = GetPrivateProfileIntA("Gameplay", "GrabPrompt", 1, ini.c_str()) != 0;
    const int ms = GetPrivateProfileIntA("Gameplay", "GrabPromptMs", 1500, ini.c_str());
    windowMs = static_cast<DWORD>(ms < 300 ? 300 : (ms > 10000 ? 10000 : ms));
    const int pct = GetPrivateProfileIntA("Gameplay", "GrabFailDamage", 60, ini.c_str());
    failShare = (pct < 0 ? 0 : (pct > 100 ? 100 : pct)) / 100.0f;
    std::fprintf(log, "grab prompt: %s (a button within %u ms, a miss costs %.0f%% of max health)\n", enabled ? "on" : "off (the game's mashing)", windowMs,
                 failShare * 100.0f);
}

void WriteDiagnostics(FILE* log) {
    std::fprintf(log, "grab_prompt prompts=%ld passed=%ld wrong=%ld timeouts=%ld ended_early=%ld damage_faults=%ld\n", prompts, passes, wrongs, timeouts, endedEarly,
                 damageFaults);
}

}  // namespace grab_prompt
