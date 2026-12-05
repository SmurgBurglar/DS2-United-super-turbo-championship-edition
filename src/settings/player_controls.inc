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
    const auto down = static_cast<uint16_t>(buttons & ButtonMask(selection.trigger, bot::kRun, bot::kUse));
    const bool pressed = turnEdge.Update(selection, me, controller, down);
    if (!pressed || !(buttons & bot::kAim) || !inLevel || !levelSettled || LevelChangePending() ||
        !focusrate::GameSees() || cutscene::SequenceRunningNow() || !bot::Alive(me)) return;
    const bool keyboard = controller == 15;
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
