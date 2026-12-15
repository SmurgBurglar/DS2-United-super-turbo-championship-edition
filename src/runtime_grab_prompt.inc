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
//
// 0.1.3.461 (the user, 15.12.: "make a qte that requires pressing 3 correct buttons in a
// sequence"): a grab asks for [Gameplay] GrabPromptButtons buttons (3; 1 = the single button as
// before) one after another, each shown on the game's own grab icon in turn (grab_sequence.h: never
// the same button twice in a row, so the icon changes after each right press). Each button has
// GrabPromptMs from the moment it shows; a wrong button or no press at any of them is the same miss
// as before (GrabFailDamage, then he is free). A on a controller stays the game's own shakeoff
// button. Without the button texture (or GrabPromptRandom=0) the icon cannot change, so the prompt
// stays the single press of the game's own button. While the cutscene fast-forward runs the scene
// fast (scenespeed::applied above 1) the prompt passes by itself, like the scene QTEs in 0.1.3.453.
// Co-op: as before, only the machine whose Isaac is held runs it; the game's own grab carries the
// release, and the health loss goes through the engine's health path. The Extra page's Gameplay
// page has a QTE Buttons row (1-5), applied at once. Log: "grab prompt: ... button 2 of 3".
namespace scenespeed { extern float applied; }   // runtime_coop_scenespeed.inc (included later)
namespace grab_prompt {

bool enabled = true, randomButton = true;
int buttons = grab_sequence::kDefaultButtons;   // [Gameplay] GrabPromptButtons, 1..5
DWORD windowMs = 1500;
float failShare = 0.6f;
volatile LONG prompts = 0, passes = 0, wrongs = 0, timeouts = 0, endedEarly = 0, damageFaults = 0, steps = 0, fastPasses = 0;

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

// The picture for a slot (buttonswap: 0 A = the icon's own, 1-3 B/X/Y, 4-7 W/A/S/D arrows).
int FaceFor(bool pad, bool random, int slot) { return !random ? 0 : pad ? slot : 4 + slot; }
const char* ButtonName(bool pad, bool random, int slot) { return !random ? "the game's own" : pad ? kPadNames[slot] : kKeyNames[slot]; }
// "B, X, A" for the log
void SequenceText(char* out, size_t size, bool pad, bool random, const int* slots, int count) {
    out[0] = 0;
    for (int i = 0; i < count; ++i) {
        if (i) strcat_s(out, size, ", ");
        strcat_s(out, size, ButtonName(pad, random, slots[i]));
    }
}

struct Struggle {
    uint32_t pac = 0, defender = 0;
    int slot = 0, face = 0;     // the step's button and picture (FaceFor)
    bool random = false;        // the buttons come from the texture (else the game's shakeoff input, once)
    int count = 1, step = 0;    // 0.1.3.461: buttons in the sequence and the one asked for now
    int slots[grab_sequence::kMaxButtons]{};
    unsigned held = 0;          // inputs already down when the step began: they need a fresh press
    unsigned wrongInputs = 0;   // 0.1.3.426: what was pressed instead (bits as Inputs; 0x100 the game's shakeoff)
    unsigned ignore = 0;        // 0.1.3.461: pad A read late after the game's shakeoff passed a step (until ignoreUntil)
    DWORD start = 0, stepStart = 0, wrongAt = 0, ignoreUntil = 0;
    bool resolved = false, freed = false, pad = false, shakeWas = false;
    // A on a controller, or no texture: the game's own shakeoff input is the button
    bool Own() const { return !random || (pad && slot == 0); }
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
struct Pick { uint32_t pac = 0; int slot = 0, face = 0; bool pad = false, random = false; int count = 1; int slots[grab_sequence::kMaxButtons]{}; };
// 0.1.3.461: the whole sequence is picked at once (the texture found: GrabPromptButtons buttons,
// else the single press of the game's own button)
void PickSequence(DWORD now, uint32_t pac, bool pad, bool& random, int& count, int* slots) {
    random = randomButton && overlay::buttonswap::Found();
    count = random ? grab_sequence::ClampButtons(buttons) : 1;
    grab_sequence::Pick((now * 2654435761u) ^ pac, count, slots);
}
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
        Inputs(padConnected);
        const int device = native_settings::promptDevice.load(std::memory_order_relaxed);
        pick.pad = device == 2 || (device == 0 && padConnected);
        PickSequence(now, pac, pick.pad, pick.random, pick.count, pick.slots);
        pick.slot = pick.slots[0];
        pick.face = FaceFor(pick.pad, pick.random, pick.slot);
        if (pick.face) overlay::buttonswap::AskFace(pick.face);
        char seq[96];
        SequenceText(seq, sizeof(seq), pick.pad, pick.random, pick.slots, pick.count);
        gate::Event("grab prompt: grab starts (stage %d): %d button%s: %s; the first painted now", stage, pick.count, pick.count == 1 ? "" : "s", seq);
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
        st.start = st.stepStart = now;
        st.defender = Read(pac + bot::kPacDefender, &defenderRef, 4) && defenderRef > 0x10010 ? defenderRef - 0x10 : 0;
        st.held = Inputs(padConnected);
        const int device = native_settings::promptDevice.load(std::memory_order_relaxed);
        st.pad = device == 2 || (device == 0 && padConnected);
        const bool picked = pick.pac == pac;   // chosen and painted at the grab's start (0.1.3.429)
        if (picked) {
            st.pad = pick.pad;
            st.random = pick.random;
            st.count = pick.count;
            for (int i = 0; i < pick.count; ++i) st.slots[i] = pick.slots[i];
        } else PickSequence(now, pac, st.pad, st.random, st.count, st.slots);
        st.slot = st.slots[0];
        Read(pac + bot::kPacThreshold, &threshold, 4);
        st.shakeWas = Shakeoff(pac) == 1;
        InterlockedIncrement(&prompts);
        const bool shown = randomButton && overlay::buttonswap::Found();
        st.face = FaceFor(st.pad, st.random, st.slot);   // A on a controller: the game's own picture and button
        if (st.face) overlay::buttonswap::AskFace(st.face);
        if (st.random) {
            char seq[96];
            SequenceText(seq, sizeof(seq), st.pad, st.random, st.slots, st.count);
            gate::Event("grab prompt: grabbed (coordinator %08X, Isaac %08X): press %s in turn, each once within %u ms; %s, shown on the game's icon", pac, st.defender,
                        seq, windowMs, st.pad ? "controller" : "keyboard");
        } else
            gate::Event("grab prompt: grabbed (coordinator %08X, Isaac %08X, game break at %.1f): press the game's shown (shakeoff) button once within %u ms; %s%s%s",
                        pac, st.defender, threshold, windowMs, st.pad ? "controller" : "keyboard", probeUntil ? "; effect probe on" : "",
                        !randomButton ? "" : shown ? " (random pick: A)" : " (random button: the button texture is not found yet or ds2coop_buttons.bin is missing)");
    }
    if (!st.resolved && scenespeed::applied > 1.0f) {
        // 0.1.3.461: the cutscene fast-forward runs the scene fast: the prompt passes by itself
        st.resolved = st.freed = true;
        InterlockedIncrement(&passes);
        InterlockedIncrement(&fastPasses);
        gate::Event("grab prompt: passed by itself at button %d of %d: the scene runs fast (x%.2f)", st.step + 1, st.count, scenespeed::applied);
    }
    if (!st.resolved) {
        bool padConnected = false;
        const unsigned down = Inputs(padConnected);
        unsigned fresh = down & ~st.held;
        st.held &= down;   // a button let go counts again on its next press
        if (st.ignore) {
            if (static_cast<LONG>(now - st.ignoreUntil) >= 0) st.ignore = 0;
            else { fresh &= ~st.ignore; st.held |= down & st.ignore; }
        }
        const int shake = Shakeoff(pac);
        const bool shakeFresh = shake == 1 && !st.shakeWas;
        st.shakeWas = shake == 1;
        const bool own = st.Own();
        const unsigned need = own ? 0u : st.pad ? 1u << st.slot : 0x10u << st.slot;
        if (st.face) overlay::buttonswap::AskFace(st.face);   // still asked for (dropped after 3 s unasked)
        // with the game's own button any other input is a miss unless its shakeoff follows within
        // 100 ms (the game may read the press a frame after XInput)
        const unsigned wrongNow = own ? fresh : (fresh & ~need) | (shakeFresh ? 0x100u : 0u);
        if (wrongNow && !st.wrongAt) { st.wrongAt = now; st.wrongInputs = wrongNow; }
        const bool right = own ? shakeFresh : (fresh & need) != 0;
        const auto outcome = grab_sequence::Judge(right, st.wrongAt ? static_cast<int64_t>(now - st.wrongAt) : -1, now - st.stepStart, windowMs, st.step, st.count);
        if (outcome == grab_sequence::Outcome::Next) {
            InterlockedIncrement(&steps);
            gate::Event("grab prompt: button %d of %d (%s) right after %.2f s; next %s", st.step + 1, st.count, ButtonName(st.pad, st.random, st.slot),
                        (now - st.stepStart) / 1000.0f, ButtonName(st.pad, st.random, st.slots[st.step + 1]));
            st.ignore = own && st.pad ? 1u : 0u;   // pad A, if XInput shows it a frame after the game's shakeoff
            st.ignoreUntil = now + 150;
            ++st.step;
            st.slot = st.slots[st.step];
            st.face = FaceFor(st.pad, st.random, st.slot);
            overlay::buttonswap::AskFace(st.face);   // 0 = the icon's own picture (A)
            st.held = down;
            st.stepStart = now;
            st.wrongAt = 0;
            st.wrongInputs = 0;
        } else if (outcome == grab_sequence::Outcome::Passed) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&passes);
            gate::Event("grab prompt: passed in %.2f s (%d button%s)", (now - st.start) / 1000.0f, st.count, st.count == 1 ? "" : "s");
        } else if (outcome == grab_sequence::Outcome::Wrong) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&wrongs);
            char why[128];
            std::snprintf(why, sizeof(why), "wrong button at %d of %d (%s asked):", st.step + 1, st.count, ButtonName(st.pad, st.random, st.slot));
            for (int b = 0; b < 4; ++b) if (st.wrongInputs & (1u << b)) { strcat_s(why, " pad "); strcat_s(why, kPadNames[b]); }
            for (int k = 0; k < 4; ++k) if (st.wrongInputs & (0x10u << k)) { strcat_s(why, " key "); strcat_s(why, kKeyNames[k]); }
            if (st.wrongInputs & 0x100u) strcat_s(why, " the game's shakeoff input");
            Fail(why, now);
        } else if (outcome == grab_sequence::Outcome::TimedOut) {
            st.resolved = st.freed = true;
            InterlockedIncrement(&timeouts);
            char why[64];
            std::snprintf(why, sizeof(why), "no press in time at button %d of %d", st.step + 1, st.count);
            Fail(why, now);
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
    buttons = grab_sequence::ClampButtons(GetPrivateProfileIntA("Gameplay", "GrabPromptButtons", grab_sequence::kDefaultButtons, ini.c_str()));
    if (enabled) std::fprintf(log, "grab prompt: %d button%s in a row ([Gameplay] GrabPromptButtons; with the button texture, else the game's own button once)\n", buttons,
                              buttons == 1 ? "" : "s");
    if (enabled) std::fprintf(log, "grab prompt: random button %s\n", randomButton ? "on (A/B/X/Y or W/A/S/D on the game's icon, once the button texture is found)" : "off ([Gameplay] GrabPromptRandom=0)");
    if (enabled && !buffs::fxprobe::Arm(log)) std::fprintf(log, "grab prompt: the effect probe could not be hooked (the icon's effect will not be logged)\n");
    // 0.1.3.383: and the UI element spawns, where the icon most likely is ("fx probe ... UI ..."
    // lines in the probe window; "ui probe isaac element" for the first 150 on Isaac, with position)
    if (enabled) std::fprintf(log, "grab prompt: UI element spawns %s\n", shop::ArmUiSpawns(log) ? "watched" : "NOT hooked (the icon will not be logged)");
    std::fprintf(log, "grab prompt: %s (the game's shown button once within %u ms, a miss costs %.0f%% of max health)\n", enabled ? "on" : "off (the game's mashing)", windowMs,
                 failShare * 100.0f);
}

void WriteDiagnostics(FILE* log) {
    std::fprintf(log, "grab_prompt buttons=%d prompts=%ld passed=%ld wrong=%ld timeouts=%ld ended_early=%ld damage_faults=%ld steps=%ld passed_fast=%ld\n", buttons,
                 prompts, passes, wrongs, timeouts, endedEarly, damageFaults, steps, fastPasses);
}

}  // namespace grab_prompt
