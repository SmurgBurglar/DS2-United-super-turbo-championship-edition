// Dead Space 2 United by Richard Hafer.
// The grab prompt's button sequence (0.1.3.461), pure logic for runtime_grab_prompt.inc and its tests.
//
// The user (15.12.): "make a qte that requires pressing 3 correct buttons in a sequence".
// A grab now asks for [Gameplay] GrabPromptButtons buttons (3; 1 = the single button as before),
// one after another on the game's own grab icon. Each button is A/B/X/Y on a controller or
// W/A/S/D on the keyboard (slots 0..3), never the same slot twice in a row, so the icon visibly
// changes after each right press. Each button has GrabPromptMs from the moment it shows.
#pragma once
#include <cstdint>

namespace grab_sequence {

constexpr int kMaxButtons = 5, kDefaultButtons = 3;
inline int ClampButtons(int n) { return n < 1 ? 1 : (n > kMaxButtons ? kMaxButtons : n); }

// Fills slots[0..count) with 0..3; no slot equals the one before it. Same seed, same sequence.
inline void Pick(uint32_t seed, int count, int* slots) {
    uint32_t x = seed ? seed : 0x9E3779B9u;
    int prev = -1;
    for (int i = 0; i < count; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        int s = static_cast<int>((x >> 8) % (prev < 0 ? 4u : 3u));
        if (prev >= 0 && s >= prev) ++s;   // skip the slot just asked for
        slots[i] = prev = s;
    }
}

// What one frame of a step comes to.
enum class Outcome { Waiting, Next, Passed, Wrong, TimedOut };
constexpr uint32_t kWrongGraceMs = 100;   // the game may read the right press a frame after XInput

// right: the step's button was pressed fresh this frame. wrongMs: how long ago another input was
// pressed in this step (-1: none). stepMs: how long this step's button has been shown.
inline Outcome Judge(bool right, int64_t wrongMs, uint32_t stepMs, uint32_t windowMs, int step, int count) {
    if (right) return step + 1 >= count ? Outcome::Passed : Outcome::Next;
    if (wrongMs >= static_cast<int64_t>(kWrongGraceMs)) return Outcome::Wrong;
    if (stepMs >= windowMs) return Outcome::TimedOut;
    return Outcome::Waiting;
}

}  // namespace grab_sequence
