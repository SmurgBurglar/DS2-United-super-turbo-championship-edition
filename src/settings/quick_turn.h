// Dead Space 2 United by Richard Hafer.
#pragma once
#include <cmath>
#include <cstdint>

namespace settings_quick_turn {
enum class Mode : uint8_t { Off, Directional, HalfTurn, Snap90, Snap45 };
enum class Trigger : uint8_t { Run, Use, Both };
struct Selection {
    Mode mode = Mode::Off;
    Trigger trigger = Trigger::Run;
    bool operator==(const Selection&) const = default;
};
constexpr int kModes[] = {0, 360, 180, 90, 45};
constexpr const char* kModeLabels[] = {"Off", "360", "180", "90", "45"};
constexpr const char* kTriggerLabels[] = {"Run", "Use", "Both"};
constexpr float kPi = 3.14159265358979323846f;

constexpr Mode ReadMode(int value) {
    if (value == 1) return Mode::Directional; // Legacy QuickTurn=On.
    for (int i = 0; i < 5; ++i)
        if (kModes[i] == value) return static_cast<Mode>(i);
    return Mode::Off;
}

constexpr Trigger ReadTrigger(int value) {
    return value == 1 ? Trigger::Use : value == 2 ? Trigger::Both : Trigger::Run;
}

constexpr uint16_t ButtonMask(Trigger choice, uint16_t run, uint16_t use) {
    return choice == Trigger::Run ? run : choice == Trigger::Use ? use : static_cast<uint16_t>(run | use);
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
