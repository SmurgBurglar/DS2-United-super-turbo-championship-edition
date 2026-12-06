// Dead Space 2 United by Richard Hafer.
namespace player_controls {
using namespace settings_quick_turn;
std::atomic<Selection> quickTurn{};
InputEdge turnEdge;
FILE* aimLog = nullptr;
bool aimInstallAttempted = false;
unsigned turns = 0;

void SetQuickTurn(Mode mode, Trigger trigger) {
    quickTurn.store({mode, trigger}, std::memory_order_relaxed);
}

void EnsureAim() {
    if (bot_aim::enabled || aimInstallAttempted) return;
    aimInstallAttempted = true;
    bot_aim::Install(aimLog, true);
}

// --- the right stick click (the Click and Locator triggers) ---
// The game's pad record (device manager 0x0201C0A8, +0x2C, 0x44 per pad,
// buttons at +0x10) holds action bits only -- stasis 0x10, use 0x20, reload 0x40, medpack/back
// 0x80, aim 0x100, run 0x200, fire 0x400, alt fire/stomp 0x800, zero-G jump
// 0x4000 -- and no stick click, so XInput is read directly (the same R3 bit
// coop_camtools uses). Every connected user is asked each time: campaign co-op
// has one local human per machine, and this keeps a pad unplugged or plugged in
// mid-game working without any user mapping. Keyboard and mouse players have no
// stick to press; their click is the middle mouse button, and their locator --
// the game's own locator action, "Breadcrumbs" -- is the B key, the game's
// default binding for it on a keyboard.
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, void*);
XInputGetStateFn xinputGetState = nullptr;
bool xinputTried = false;

bool RightStickClick() {
    if (!xinputTried) {
        xinputTried = true;
        for (const char* dll : {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"})
            if (HMODULE mod = LoadLibraryA(dll)) {
                xinputGetState = reinterpret_cast<XInputGetStateFn>(GetProcAddress(mod, "XInputGetState"));
                if (xinputGetState) break;
            }
    }
    if (!xinputGetState) return false;
    alignas(4) unsigned char state[32]{};   // XINPUT_STATE: the button word sits at +0x10
    for (DWORD user = 0; user < 4; ++user)
        if (xinputGetState(user, state) == 0 && (reinterpret_cast<uint16_t*>(state)[8] & 0x0080) != 0)
            return true;                    // R3 down on any connected pad
    return false;
}

void Install(FILE* log) {
    aimLog = log;
    const auto selection = quickTurn.load(std::memory_order_relaxed);
    if (selection.mode != Mode::Off) EnsureAim();
    std::fprintf(log, "controls quick_turn=%s trigger=%s aim_ready=%d\n",
                 kModeLabels[static_cast<int>(selection.mode)], kTriggerLabels[static_cast<int>(selection.trigger)], bot_aim::enabled);
}

void Tick(DWORD now) {
    if (quickTurn.load(std::memory_order_relaxed).mode == Mode::Off) return;
    EnsureAim();
    bot_aim::Tick(now);
}

void QuickTurnInput() {
    const auto selection = quickTurn.load(std::memory_order_relaxed);
    if (selection.mode == Mode::Off || !bot_aim::enabled) {
        turnEdge = {};
        return;
    }
    const uint32_t me = LocalCampaignPlayer();
    uint32_t controller = 0, manager = 0;
    if (!me || !Read(me + bot::kPlayerController, &controller, 4) || controller >= 16 ||
        !Read(base + bot::kDeviceManagerRva, &manager, 4) || !manager) {
        turnEdge = {};
        return;
    }
    const uint32_t pad = manager + bot::kPadBase + controller * bot::kPadSize;
    uint16_t buttons = 0;
    if (!Read(pad + 0x10, &buttons, sizeof(buttons))) {
        turnEdge = {};
        return;
    }
    const bool keyboard = controller == 15;
    // The Run and Use triggers watch the pad's action bits; Click and Locator
    // watch a physical press carried in a synthetic bit: the stick click, with
    // the middle mouse for Click and the B key for Locator on keyboard and mouse.
    const auto down = selection.trigger == Trigger::Click || selection.trigger == Trigger::Locator
                          ? static_cast<uint16_t>((keyboard ? ((GetAsyncKeyState(selection.trigger == Trigger::Locator ? 0x42 /* VK_B */ : VK_MBUTTON) & 0x8000) != 0)
                                                            : RightStickClick()) ? kStickClick : 0)
                          : static_cast<uint16_t>(buttons & ButtonMask(selection.trigger, bot::kRun, bot::kUse));
    const bool pressed = turnEdge.Update(selection, me, controller, down);
    if (!pressed || !(buttons & bot::kAim) || !inLevel || !levelSettled || LevelChangePending() ||
        !focusrate::GameSees() || cutscene::SequenceRunningNow() || !bot::Alive(me)) return;
    float stick[2]{};
    if (!Read(pad, stick, sizeof(stick)) || !std::isfinite(stick[0]) || !std::isfinite(stick[1]) ||
        std::fabs(stick[0]) > 1.1f || std::fabs(stick[1]) > 1.1f) return;
    // The game's normalized device records use negative X for right and
    // negative Y for forward, as measured by the bot's movement calibration.
    float right = -stick[0], forward = -stick[1];
    if (keyboard) {
        auto key = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) ? 1.0f : 0.0f; };
        const float x = key('D') - key('A'), y = key('W') - key('S');
        if (x != 0.0f || y != 0.0f) { right = x; forward = y; }
    }
    const float yaw = Yaw(selection.mode, right, forward);
    if (std::fabs(yaw) < 0.01f) return;
    if (!bot_aim::Turn(me, bot::kGunAim, 0.0f, yaw)) return;
    bot_aim::Turn(me, bot::kCamAim, 0.0f, yaw);
    // Keep the native button bits intact so another filter pass cannot
    // mistake our own write for a release.
    if (++turns <= 40) gate::Event("controls quick turn: %.0f degrees (%s)", yaw * 180.0f / bot::kPi, keyboard ? "keyboard" : "controller");
}
}  // namespace player_controls
