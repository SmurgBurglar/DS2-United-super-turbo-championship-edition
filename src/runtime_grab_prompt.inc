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
//
// 0.1.3.380 (the user: "the new qte needs to use the games native ui disable the overlay qte"): no
// banner. The game already shows its own button icon on Isaac during a grab (an effect, the
// struggle data's m_buttonMashVFXGUID at m_buttonMashVFXBone), and that icon is the game's
// shakeoff button (A on a controller). Until that icon can show another button, the button to
// press is that one: the game's own shakeoff input (bot::ShakeoffPressed), pressed once - not
// mashed. Any other face button (A/B/X/Y) or W/A/S/D pressed instead is a miss, unless the shakeoff
// input comes within 100 ms (the game may read the press a frame after XInput). For the first
// three struggles the effect probe runs for 3 s, so the log names the icon's effect
// ("fx probe ... world"): the next step is showing B/X/Y and the keys through it.
// 0.1.3.383: 0.1.3.381's log showed only world effects (paired_pulse from 0x010C37CA, a footstep),
// no icon: the UI element spawns (0x00B94010) are now watched in the same window.
// 0.1.3.425 (the user: F11 during a grab switched the icon too; "also make it wasd for keyboard"):
// the icon is drawn from the A cell of the button texture the prompt switch already finds
// (runtime_coop_overlay.inc, buttonswap). [Gameplay] GrabPromptRandom=1 brings the random button
// back through it: each grab picks A/B/X/Y on a controller or W/A/S/D on the keyboard, the A cell
// shows that button (W/A/S/D as the arrows up/left/down/right) while the prompt is open, and only
// that button, pressed fresh, frees him; any other face button, W/A/S/D or the game's shakeoff
// input is a miss. A on a controller is the game's own button, as before. Needs
// randomizer\ds2coop_buttons.bin and the texture found; otherwise the shown (shakeoff) button,
// as before, and the log says why.
namespace grab_prompt {

bool enabled = true, randomButton = true;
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
    int slot = 0, face = 0;     // face: the picture asked for (buttonswap: 0 A, 1-3 B/X/Y, 4-7 W/A/S/D arrows)
    bool random = false;        // slot's button is the one to press (else the game's shakeoff input)
    unsigned held = 0;          // inputs already down when the prompt appeared: they need a fresh press
    unsigned wrongInputs = 0;   // 0.1.3.426: what was pressed instead (bits as Inputs; 0x100 the game's shakeoff)
    DWORD start = 0, wrongAt = 0;
    bool resolved = false, freed = false, pad = false, shakeWas = false;
};
LONG probes = 0;
uint32_t probedPac = 0;
int32_t probedStage = -1;
DWORD probeUntil = 0;
// The game's own shakeoff button for this coordinator's pad: 1 down, 0 up, -1 unread.
int Shakeoff(uint32_t pac) {
    uint32_t input = 0, pad = 0;
    if (!Read(base + bot::kInputManagerRva, &input, 4) || !input || !Read(pac + bot::kPacPad, &pad, 4)) return -1;
    return bot::ShakeoffPressed(input, pad);
}
Struggle st;
// 0.1.3.429 (the user: the icon "still shows a with flashes of byx"; 0.1.3.428's probe: the icon is
// drawn from the button texture, bound only while it is up): the game shows the icon from the
// grab's first stage (1), but the button was picked and painted only when the struggle (stage 3)
// began, so the icon showed A through the grab-in and the pick only from the struggle on - a
// player who pressed the A seen first missed, and the miss put A back at once. Now the button is
// picked and painted at the grab's first update and the struggle uses that pick.
struct Pick { uint32_t pac = 0; int slot = 0, face = 0; bool pad = false, random = false; };
Pick pick;

void Fail(const char* why, DWORD now) {
    // 0.1.3.384 (the user: "the qte shouldnt deal damage in god mode"): the debug menu's god mode
    // (own or the host's) skips the damage; the miss still lets him go.
    if (debugmenu::god) {
        gate::Event("grab prompt: FAILED (%s) after %.2f s: god mode on, no damage", why, (now - st.start) / 1000.0f);
        return;
    }
    float max = 0.0f, before = 0.0f, after = 0.0f;
    const uint32_t component = st.defender ? hits::FindHealthComponent(st.defender) : 0;
    if (component && Read(component + hits::kHealthMax, &max, 4) && max > 0.0f && Read(component + hits::kHealthCurrent, &before, 4)) {
        hits::ApplyDamage(st.defender, max * failShare);
        Read(component + hits::kHealthCurrent, &after, 4);
    } else InterlockedIncrement(&damageFaults);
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
    // 0.1.3.384: the probe opens at the grab's first update, whatever its stage: the icon may
    // come up as the grab starts, before the struggle stage (0.1.3.381/383 opened it only at
    // stage 3 and caught no icon). Each stage change of the grab is logged while it is open.
    if (pac != probedPac) {
        probedPac = pac;
        probedStage = -1;
        if (probes < 3 && buffs::fxprobe::worldHook) {
            ++probes;
            buffs::fxprobe::on = true;
            probeUntil = now + 4000;
            gate::Event("grab prompt: a grab starts (coordinator %08X, stage %d): effect probe on for 4 s", pac, stage);
        }
    }
    if (pick.pac != pac && stage < bot::kPacStruggle && bot::PacAuthoritative(pac)) {
        bool padConnected = false;
        pick = Pick{};
        pick.pac = pac;
        pick.slot = static_cast<int>(((now * 2654435761u) >> 13) & 3u);
        Inputs(padConnected);
        const int device = native_settings::promptDevice.load(std::memory_order_relaxed);
        pick.pad = device == 2 || (device == 0 && padConnected);
        pick.random = randomButton && overlay::buttonswap::Found() && !(pick.pad && pick.slot == 0);
        pick.face = !pick.random ? 0 : pick.pad ? pick.slot : 4 + pick.slot;
        if (pick.face) overlay::buttonswap::AskFace(pick.face);
        gate::Event("grab prompt: grab starts (stage %d): the button is %s, painted now", stage,
                    pick.random ? (pick.pad ? kPadNames[pick.slot] : kKeyNames[pick.slot]) : "the game's own");
    }
    if (pick.pac == pac && pick.face && stage < bot::kPacStruggle) overlay::buttonswap::AskFace(pick.face);   // held through the grab-in
    if (stage != probedStage) {
        if (probeUntil) gate::Event("grab prompt: grab stage %d -> %d", probedStage, stage);
        probedStage = stage;
    }
    if (stage != bot::kPacStruggle) {
        if (pick.pac == pac && stage > bot::kPacStruggle && pick.face) {   // ended: the icon's own picture again
            overlay::buttonswap::AskFace(0);
            pick.face = 0;
        }
        if (st.pac == pac) {
            if (st.face) overlay::buttonswap::AskFace(0);
            if (!st.resolved) {
                InterlockedIncrement(&endedEarly);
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
        const bool picked = pick.pac == pac;   // chosen and painted at the grab's start (0.1.3.429)
        if (picked) { st.slot = pick.slot; st.pad = pick.pad; }
        Read(pac + bot::kPacThreshold, &threshold, 4);
        st.shakeWas = Shakeoff(pac) == 1;
        InterlockedIncrement(&prompts);
        const bool shown = randomButton && overlay::buttonswap::Found();
        st.random = picked ? pick.random : shown && !(st.pad && st.slot == 0);   // A on a controller: the game's own button
        st.face = !st.random ? 0 : st.pad ? st.slot : 4 + st.slot;
        if (st.face) overlay::buttonswap::AskFace(st.face);
        if (st.random)
            gate::Event("grab prompt: grabbed (coordinator %08X, Isaac %08X): press %s once within %u ms; %s, shown on the game's icon", pac, st.defender,
                        st.pad ? kPadNames[st.slot] : kKeyNames[st.slot], windowMs, st.pad ? "controller" : "keyboard");
        else
            gate::Event("grab prompt: grabbed (coordinator %08X, Isaac %08X, game break at %.1f): press the game's shown (shakeoff) button once within %u ms; %s%s%s",
                        pac, st.defender, threshold, windowMs, st.pad ? "controller" : "keyboard", probeUntil ? "; effect probe on" : "",
                        !randomButton ? "" : shown ? " (random pick: A)" : " (random button: the button texture is not found yet or ds2coop_buttons.bin is missing)");
    }
    if (!st.resolved) {
        bool padConnected = false;
        const unsigned down = Inputs(padConnected);
        const unsigned fresh = down & ~st.held;
        st.held &= down;   // a button let go counts again on its next press
        const int shake = Shakeoff(pac);
        const bool shakeFresh = shake == 1 && !st.shakeWas;
        st.shakeWas = shake == 1;
        const unsigned need = !st.random ? 0u : st.pad ? 1u << st.slot : 0x10u << st.slot;
        if (st.random) {
            if (st.face) overlay::buttonswap::AskFace(st.face);   // still asked for (dropped after 3 s unasked)
            if (((fresh & ~need) || shakeFresh) && !st.wrongAt) { st.wrongAt = now; st.wrongInputs = (fresh & ~need) | (shakeFresh ? 0x100u : 0u); }
        } else if (fresh && !st.wrongAt) { st.wrongAt = now; st.wrongInputs = fresh; }
        if (st.random ? (fresh & need) != 0 : shakeFresh) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&passes);
            gate::Event("grab prompt: passed in %.2f s", (now - st.start) / 1000.0f);
        } else if (st.wrongAt && now - st.wrongAt >= 100) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&wrongs);
            char why[96] = "wrong button:";
            for (int b = 0; b < 4; ++b) if (st.wrongInputs & (1u << b)) { strcat_s(why, " pad "); strcat_s(why, kPadNames[b]); }
            for (int k = 0; k < 4; ++k) if (st.wrongInputs & (0x10u << k)) { strcat_s(why, " key "); strcat_s(why, kKeyNames[k]); }
            if (st.wrongInputs & 0x100u) strcat_s(why, " the game's shakeoff input");
            Fail(why, now);
        } else if (now - st.start >= windowMs) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&timeouts);
            Fail("no press in time", now);
        }
    }
    float threshold = 0.0f;
    Read(pac + bot::kPacThreshold, &threshold, 4);
    if (st.resolved && st.face) {   // answered: the icon's own picture again
        overlay::buttonswap::AskFace(0);
        st.face = 0;
    }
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
void Tick(DWORD now) {
    if (probeUntil && static_cast<LONG>(now - probeUntil) >= 0) {
        probeUntil = 0;
        buffs::fxprobe::on = false;
        gate::Event("grab prompt: effect probe off again (%ld of 3 struggles probed)", probes);
    }
}

void Load(const std::string& ini, FILE* log) {
    enabled = GetPrivateProfileIntA("Gameplay", "GrabPrompt", 1, ini.c_str()) != 0;
    const int ms = GetPrivateProfileIntA("Gameplay", "GrabPromptMs", 1500, ini.c_str());
    windowMs = static_cast<DWORD>(ms < 300 ? 300 : (ms > 10000 ? 10000 : ms));
    const int pct = GetPrivateProfileIntA("Gameplay", "GrabFailDamage", 60, ini.c_str());
    failShare = (pct < 0 ? 0 : (pct > 100 ? 100 : pct)) / 100.0f;
    randomButton = GetPrivateProfileIntA("Gameplay", "GrabPromptRandom", 1, ini.c_str()) != 0;
    if (enabled) std::fprintf(log, "grab prompt: random button %s\n", randomButton ? "on (A/B/X/Y or W/A/S/D on the game's icon, once the button texture is found)" : "off ([Gameplay] GrabPromptRandom=0)");
    if (enabled && !buffs::fxprobe::Arm(log)) std::fprintf(log, "grab prompt: the effect probe could not be hooked (the icon's effect will not be logged)\n");
    // 0.1.3.383: and the UI element spawns, where the icon most likely is ("fx probe ... UI ..."
    // lines in the probe window; "ui probe isaac element" for the first 150 on Isaac, with position)
    if (enabled) std::fprintf(log, "grab prompt: UI element spawns %s\n", shop::ArmUiSpawns(log) ? "watched" : "NOT hooked (the icon will not be logged)");
    std::fprintf(log, "grab prompt: %s (the game's shown button once within %u ms, a miss costs %.0f%% of max health)\n", enabled ? "on" : "off (the game's mashing)", windowMs,
                 failShare * 100.0f);
}

void WriteDiagnostics(FILE* log) {
    std::fprintf(log, "grab_prompt prompts=%ld passed=%ld wrong=%ld timeouts=%ld ended_early=%ld damage_faults=%ld\n", prompts, passes, wrongs, timeouts, endedEarly,
                 damageFaults);
}

}  // namespace grab_prompt
