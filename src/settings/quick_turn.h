// Dead Space 2 United by Richard Hafer.
#pragma once
#include <cmath>
#include <cstdint>

namespace settings_quick_turn {
enum class Mode : uint8_t { Off, Directional, HalfTurn, Snap90, Snap45 };
// The game's virtual pad record carries action bits only and has no stick-click
// bit of its own, so the Click and Locator triggers are read from the physical
// devices: the stick click from XInput (R3 = 0x0080), the keyboard side from
// GetAsyncKeyState (middle mouse for Click, the B key for Locator -- the game's
// own default for its locator action, "Breadcrumbs", is the right stick click
// on a pad and B on a keyboard); kStickClick marks that press inside the edge
// detector's word.
enum class Trigger : uint8_t { Run, Use, Click, Locator };
constexpr uint16_t kStickClick = 0x8000;
struct Selection {
    Mode mode = Mode::Off;
    Trigger trigger = Trigger::Run;
    bool operator==(const Selection&) const = default;
};
constexpr int kModes[] = {0, 360, 180, 90, 45};
constexpr const char* kModeLabels[] = {"Off", "360", "180", "90", "45"};
constexpr const char* kTriggerLabels[] = {"Run", "Use", "Click", "Locator"};
constexpr float kPi = 3.14159265358979323846f;

constexpr Mode ReadMode(int value) {
    if (value == 1) return Mode::Directional; // Legacy QuickTurn=On.
    for (int i = 0; i < 5; ++i)
        if (kModes[i] == value) return static_cast<Mode>(i);
    return Mode::Off;
}

constexpr Trigger ReadTrigger(int value) {
    // Legacy value 2 was "Both"; it now selects Click. Value 3 is Locator.
    if (value == 1) return Trigger::Use;
    if (value == 2) return Trigger::Click;
    if (value == 3) return Trigger::Locator;
    return Trigger::Run;
}

// Only the Run and Use triggers watch the pad's action bits; Click and Locator
// watch a physical press and mask nothing.
constexpr uint16_t ButtonMask(Trigger choice, uint16_t run, uint16_t use) {
    return choice == Trigger::Run ? run : choice == Trigger::Use ? use : static_cast<uint16_t>(0);
}

constexpr bool Pressed(uint16_t current, uint16_t previous) {
    return (current & ~previous) != 0;
}

struct InputEdge {
    bool Update(Selection selection, uint32_t player, uint32_t controller, uint16_t down) {
        const bool pressed = player && player == player_ && controller == controller_ &&
                             selection == selection_ && Pressed(down, down_);
        selection_ = selection;
        player_ = player;
        controller_ = controller;
        down_ = down;
        return pressed;
    }

private:
    Selection selection_{};
    uint32_t player_ = 0;
    uint32_t controller_ = 0;
    uint16_t down_ = 0;
};

inline float Yaw(Mode mode, float right, float forward) {
    if (mode == Mode::Off || right * right + forward * forward < 0.25f * 0.25f) return 0.0f;
    if (mode == Mode::HalfTurn) return kPi;
    const float direction = std::atan2(right, forward);
    if (mode == Mode::Directional) return direction;
    const float step = mode == Mode::Snap90 ? kPi / 2.0f : kPi / 4.0f;
    return std::round(direction / step) * step;
}
}  // namespace settings_quick_turn
