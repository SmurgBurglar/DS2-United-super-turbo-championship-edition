// Dead Space 2 United by Richard Hafer.
#pragma once
// When a dead bot comes back ([Bot] Mortal=1, runtime_coop_bot.inc): pure logic, no game memory.
// - Survival maps (an MP map visit, a running campaign arena), died during a wave: back once
//   that wave is over (a reward event, or the director left the wave state: break, game
//   over, run end).
// - Survival maps outside a wave, and the modes without waves (Mercenaries, Objective, Zone):
//   back after a timer.
// - The story: back at the next checkpoint (the game's death restart point changes). A
//   checkpoint restart and a level change bring every bot back anyway (the module lets go of
//   all bodies there and clears the downs).
// Versus and its own respawn timer ([Bot] VersusRespawnMs) are not handled here.
#include <cstdint>
#include <cstring>

namespace coop_bot_revive {

// The director's state as survmusic hears it (coop_respawn::Survival).
constexpr int kStateWave = 2;

enum class Rule : uint8_t { None, Wave, Checkpoint, Timer };

inline const char* RuleName(Rule r) {
    switch (r) {
    case Rule::Wave: return "the end of the wave";
    case Rule::Checkpoint: return "the next checkpoint";
    case Rule::Timer: return "a timer";
    default: return "nothing";
    }
}

struct Down {
    Rule rule = Rule::None;
    uint32_t since = 0;
    long rewards = 0;          // survnet::rewardEvents at the death
    uint8_t guid[16]{};        // the death restart GUID at the death
    bool guidKnown = false;
    bool Active() const { return rule != Rule::None; }
    void Clear() { *this = Down{}; }
};

// At the death.
inline Rule Decide(bool survivalMap, int survivalState) {
    if (!survivalMap) return Rule::Checkpoint;
    return survivalState == kStateWave ? Rule::Wave : Rule::Timer;
}

inline Down Start(bool survivalMap, int survivalState, long rewards, const uint8_t* guid, uint32_t now) {
    Down d;
    d.rule = Decide(survivalMap, survivalState);
    d.since = now;
    d.rewards = rewards;
    if (guid) {
        std::memcpy(d.guid, guid, 16);
        d.guidKnown = true;
    }
    return d;
}

inline bool GuidZero(const uint8_t* g) {
    for (int i = 0; i < 16; ++i) if (g[i]) return false;
    return true;
}

// One tick while down: true when the bot may come back now. `guid` is the death restart
// GUID now (nullptr when it could not be read). timerMs: the Timer rule's wait.
inline bool Ready(const Down& d, bool survivalMap, int survivalState, long rewards, const uint8_t* guid, uint32_t now, uint32_t timerMs) {
    switch (d.rule) {
    case Rule::None: return true;
    case Rule::Timer: return now - d.since >= timerMs;
    case Rule::Wave:
        // the wave is over, or this is no longer a survival map (the level changed)
        return rewards != d.rewards || survivalState != kStateWave || !survivalMap;
    case Rule::Checkpoint:
        if (survivalMap) return true;   // into a survival map: its own rules from here
        if (!guid || GuidZero(guid)) return false;
        if (!d.guidKnown) return true;  // nothing to compare with: the first restart point is a new one
        return std::memcmp(guid, d.guid, 16) != 0;
    }
    return true;
}

}  // namespace coop_bot_revive
