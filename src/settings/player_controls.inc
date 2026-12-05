// Dead Space 2 United by Richard Hafer.
namespace player_controls {
using namespace settings_quick_turn;
Mode quickTurnMode = Mode::Off;
uint16_t turnButtons = 0;
uint32_t inputPlayer = 0;
uint16_t turnButtonsDown = 0;
unsigned turns = 0;

bool QuickTurnEnabled() { return quickTurnMode != Mode::Off; }

void Install(FILE* log, const std::string& ini) {
    quickTurnMode = ReadMode(static_cast<int>(GetPrivateProfileIntA("Controls", "QuickTurn", 0, ini.c_str())));
    const auto trigger = ReadTrigger(static_cast<int>(GetPrivateProfileIntA("Controls", "QuickTurnButton", 0, ini.c_str())));
    turnButtons = ButtonMask(trigger, bot::kRun, bot::kUse);
    if (QuickTurnEnabled() && !bot_aim::enabled) bot_aim::Install(log, true);
    std::fprintf(log, "controls quick_turn=%s trigger=%s aim_ready=%d\n",
                 kModeLabels[static_cast<int>(quickTurnMode)], kTriggerLabels[static_cast<int>(trigger)], bot_aim::enabled);
}
void QuickTurnInput() {
    if (!QuickTurnEnabled() || !bot_aim::enabled) return;
    const uint32_t me = LocalCampaignPlayer();
    uint32_t controller = 0, manager = 0;
    if (!me || !Read(me + bot::kPlayerController, &controller, 4) || controller >= 16 ||
        !Read(base + bot::kDeviceManagerRva, &manager, 4) || !manager) {
        inputPlayer = 0;
        turnButtonsDown = 0;
        return;
    }
    const uint32_t pad = manager + bot::kPadBase + controller * bot::kPadSize;
    uint16_t buttons = 0;
    if (!Read(pad + 0x10, &buttons, sizeof(buttons))) return;
    const auto down = static_cast<uint16_t>(buttons & turnButtons);
    const bool pressed = me == inputPlayer && Pressed(down, turnButtonsDown);
    inputPlayer = me;
    turnButtonsDown = down;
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
    const float yaw = Yaw(quickTurnMode, right, forward);
    if (std::fabs(yaw) < 0.01f) return;
    if (!bot_aim::Turn(me, bot::kGunAim, 0.0f, yaw)) return;
    bot_aim::Turn(me, bot::kCamAim, 0.0f, yaw);
    // Keep the native button bits intact so another filter pass cannot
    // mistake our own write for a release.
    if (++turns <= 40) gate::Event("controls quick turn: %.0f degrees (%s)", yaw * 180.0f / bot::kPi, keyboard ? "keyboard" : "controller");
}
}  // namespace player_controls
