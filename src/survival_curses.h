// Dead Space 2 United by Richard Hafer.
#pragma once
// Curses ([Curses] in DS2Survival.ini): some survival waves are cursed, a hardship for that wave
// only. Pure logic, no game memory. The curse of a wave follows from its number and the settings
// alone, so every machine with the same settings knows it without a message: the director
// (runtime_survival.inc: Drought, Horde, the HUD) and the co-op plugin (runtime_coop_escalation.inc:
// Frail, Thick Skin, Poverty, Stasis Jam, the notice) each ask DS2Survival_CurseFor.
//   Frail        players take FrailDamage percent of the damage (200: twice)
//   Thick Skin   enemies take ThickSkinDamage percent of the players' damage (50: half)
//   Drought      no power-up drops in the wave
//   Poverty      the store costs PovertyPrices percent (200: twice)
//   Stasis Jam   stasis on an enemy lasts StasisJamPercent percent as long (25: a quarter)
//   Horde        HordeExtra percent more enemies in the wave (50: half as many again)
//   Phantom      the enemies phase in and out of sight on irregular rhythms (each machine its own,
//                runtime_coop_phasing.inc)
//   Twitchy      now and then an enemy bursts into TwitchySpeed percent speed for a moment
//                (the director, runtime_survival.inc: its animation playback, which its moves follow)
//   Play Time!   a pack round: only packs come, PlayTimePercent of the wave's regular count (200: twice)
//   POP!         an exploder and crawler round: only exploders and crawlers (TubeBeetle), as many
//                as the wave's regular count
//                (both: the wave's enemies replaced before it is queued, runtime_survival.inc
//                StartWave; an Ubermorph the wave brings stays)
// Survival waves only (not Mercenaries, Objective, Hold the Zone or Versus).
#include <cstdint>

namespace survival_curses {

enum Curse : uint8_t { kNone = 0, kFrail = 1, kThickSkin = 2, kDrought = 3, kPoverty = 4, kStasisJam = 5, kHorde = 6, kPhantom = 7, kTwitchy = 8, kPlayTime = 9, kPop = 10, kHunted = 11, kMiasma = 12, kRegeneration = 13, kCurseEnd = 14 };
constexpr unsigned kCurseCount = 13;

inline bool Valid(int c) { return c > kNone && c < kCurseEnd; }
inline const char* Name(int c) {
    switch (c) {
    case kFrail: return "FRAIL";
    case kThickSkin: return "THICK SKIN";
    case kDrought: return "DROUGHT";
    case kPoverty: return "POVERTY";
    case kStasisJam: return "STASIS JAM";
    case kHorde: return "HORDE";
    case kPhantom: return "PHANTOM";
    case kTwitchy: return "TWITCHY";
    case kPlayTime: return "PLAY TIME!";
    case kPop: return "POP!";
    case kHunted: return "HUNTED";
    case kMiasma: return "MIASMA";
    case kRegeneration: return "REGENERATION";
    default: return "?";
    }
}
inline const char* Line(int c) {
    switch (c) {
    case kFrail: return "You take more damage";
    case kThickSkin: return "The enemies take less damage";
    case kDrought: return "No power-ups drop";
    case kPoverty: return "The store costs more";
    case kStasisJam: return "Stasis barely holds them";
    case kHorde: return "More enemies come";
    case kPhantom: return "They phase in and out of sight";
    case kTwitchy: return "They lunge without warning";
    case kPlayTime: return "Only packs, and twice as many";
    case kPop: return "Some carry a crawler";
    case kHunted: return "The Ubermorph hunts you";
    case kMiasma: return "Their poison fills the air";
    case kRegeneration: return "Some will not stay down";
    default: return "";
    }
}

struct Config {
    bool enabled = true;
    // 0.193: the schedule (the user): Schedule=1: a wave has (wave / 10) curses, one more on the
    // waves ending in 3, 6 and 8 (3, 6, 8: one; 10 on: one each wave; 13, 16, 18: two; 20 on: two;
    // ...). Schedule=0: one curse on FromWave, then every EveryWaves waves.
    bool decades = true;
    unsigned fromWave = 5;           // the first cursed wave
    unsigned everyWaves = 5;         // then every this many waves (5: 5, 10, 15, ...)
    unsigned seed = 0;               // which curse a wave gets (the same on every machine with the same seed)
    unsigned weights[kCurseCount] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};   // Miasma 0 (27.11. (12): until poison is visible)   // Frail, Thick Skin, Drought, Poverty, Stasis Jam, Horde, Phantom, Twitchy, Play Time!, POP!, Hunted, Miasma, Regeneration
    unsigned frailPercent = 200, thickSkinPercent = 50, povertyPercent = 200, stasisPercent = 25, hordeExtra = 50;
    unsigned twitchySpeed = 250;     // Twitchy: a burst's speed in percent
    unsigned twitchySpread = 20;     // Twitchy: each burst's speed varies this many percent either way
    unsigned twitchyBurstMinMs = 250, twitchyBurstMaxMs = 1100;   // how long a burst lasts
    unsigned twitchyGapMinMs = 1800, twitchyGapMaxMs = 6000;      // the pause before the next one
    unsigned twitchyQuickChance = 25;                             // percent: the next one comes soon instead
    unsigned twitchyQuickMinMs = 500, twitchyQuickMaxMs = 1200;   // that soon
    unsigned twitchyFirstMinMs = 800, twitchyFirstMaxMs = 4500;   // a new enemy's first burst
    float twitchyCalmMeters = 3.0f;  // weaker while a player is this close (0: never)
    unsigned popCrawlerPercent = 300;   // POP!: crawlers in percent of the half of the wave they would be
    unsigned popSpeedPercent = 150;   // POP!: the exploders' and crawlers' speed in percent (100 = their own)
    unsigned twitchyNearPercent = 40;   // how strong it stays that close: bursts this much of their extra speed, pauses longer (0: none at all, 100: full)
    unsigned twitchyCalmHitMs = 2000;   // normal this long after a hit (0: never)
    unsigned playTimePercent = 200;  // Play Time!: packs, this percent of the wave's regular count
    // 0.191: curse levels (the user). A curse's n-th cursed wave curses LevelBase + LevelStep * (n-1)
    // percent of that wave's enemies (15, 20, 25, 30); from its PermanentFrom-th wave on it is on in
    // every wave at PermanentStart percent, PermanentStep more with each later cursed wave, at most
    // PermanentCap. Hunted: one Ubermorph per level (the permanent one: one more with each), at most
    // HuntersCap. Levels=0: the old whole-wave curses.
    bool levels = true;
    unsigned levelBase = 15, levelStep = 5, permanentFrom = 5, permanentStart = 5, permanentStep = 5, permanentCap = 50, huntersCap = 6;
};

inline uint32_t Mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
// How many curses survival wave `wave` has.
inline unsigned CountFor(unsigned wave, const Config& c) {
    if (!c.enabled) return 0;
    if (c.decades) {
        const unsigned u = wave % 10;
        return wave / 10 + (u == 3 || u == 6 || u == 8 ? 1u : 0u);
    }
    return c.everyWaves && wave >= c.fromWave && (wave - c.fromWave) % c.everyWaves == 0 ? 1u : 0u;
}
// The curses of survival wave `wave`, all different, drawn by weight (the same on every machine with
// the same seed); how many (at most `max`, at most the curses that can come).
inline unsigned CursesFor(unsigned wave, const Config& c, Curse* out, unsigned max) {
    unsigned want = CountFor(wave, c), n = 0;
    unsigned weights[kCurseCount];
    unsigned total = 0;
    for (unsigned i = 0; i < kCurseCount; ++i) { weights[i] = c.weights[i]; total += weights[i]; }
    uint32_t state = wave * 2654435761u ^ (c.seed + 0x9E3779B9u);
    while (n < want && n < max && total) {
        state = Mix(state + n * 0x632BE5ABu);
        unsigned r = state % total;
        for (unsigned i = 0; i < kCurseCount; ++i) {
            if (r < weights[i]) { out[n++] = static_cast<Curse>(i + 1); total -= weights[i]; weights[i] = 0; break; }
            r -= weights[i];
        }
    }
    return n;
}
inline bool HasCurse(unsigned wave, const Config& c, int curse) {
    Curse list[kCurseCount];
    const unsigned n = CursesFor(wave, c, list, kCurseCount);
    for (unsigned i = 0; i < n; ++i) if (list[i] == curse) return true;
    return false;
}
// The (first) curse of survival wave `wave` (kNone: not cursed).
inline Curse CurseFor(unsigned wave, const Config& c) {
    Curse list[1];
    return CursesFor(wave, c, list, 1) ? list[0] : kNone;
}
// How many of a curse's cursed waves came up to and with `wave` (a debug-forced curse counts as
// one more on its wave). Every machine works this out from the schedule alone.
inline unsigned Occurrences(int curse, unsigned wave, const Config& c, int forced = 0) {
    unsigned n = 0;
    if (c.enabled)
        for (unsigned w = 1; w <= wave; ++w)
            if (HasCurse(w, c, curse)) ++n;
    if (forced == curse && !HasCurse(wave, c, curse)) ++n;
    return n;
}
// The share of the wave's enemies `curse` takes in `wave` (0: off). Levels off: 100 on its own wave.
inline unsigned PercentFor(int curse, unsigned wave, const Config& c, int forced = 0) {
    if (!Valid(curse)) return 0;
    const bool now = forced == curse || HasCurse(wave, c, curse);
    if (!c.levels) return now ? 100u : 0u;
    const unsigned n = Occurrences(curse, wave, c, forced);
    if (!n) return 0;
    if (n < c.permanentFrom) return now ? c.levelBase + c.levelStep * (n - 1) : 0u;
    const unsigned p = c.permanentStart + c.permanentStep * (n - c.permanentFrom);
    return p > c.permanentCap ? c.permanentCap : p;
}
// 0.1.3.272 (the user: "replace the curse cheat with options to set the level of each curse"): the
// debug menu's GAMEPLAY tab sets a curse's level by hand. 0: the schedule's; 1..kLevelMax: that level
// in every wave and in the campaign (its share as on its n-th cursed wave; from PermanentFrom on the
// permanent share); kLevelOff: never.
constexpr int kLevelMax = 10, kLevelOff = 11;
inline unsigned PercentOfLevel(int level, const Config& c) {
    if (level <= 0 || level >= kLevelOff) return 0;
    if (!c.levels) return 100;
    const unsigned n = static_cast<unsigned>(level);
    if (n < c.permanentFrom) {
        const unsigned p = c.levelBase + c.levelStep * (n - 1);
        return p > 100 ? 100 : p;
    }
    const unsigned p = c.permanentStart + c.permanentStep * (n - c.permanentFrom);
    return p > c.permanentCap ? c.permanentCap : p;
}
// Hunted at a level set by hand: its Ubermorphs (as HuntersFor on its own wave).
inline unsigned HuntersOfLevel(int level, const Config& c) {
    if (level <= 0 || level >= kLevelOff) return 0;
    if (!c.levels) return 1;
    const unsigned n = static_cast<unsigned>(level);
    const unsigned h = n < c.permanentFrom ? n : 1 + (n - c.permanentFrom);
    return h > c.huntersCap ? c.huntersCap : h;
}
// The level the curse has reached by `wave` (0: never came), for the cards.
inline unsigned LevelFor(int curse, unsigned wave, const Config& c, int forced = 0) { return Occurrences(curse, wave, c, forced); }
inline bool Permanent(int curse, unsigned wave, const Config& c, int forced = 0) { return c.levels && Occurrences(curse, wave, c, forced) >= c.permanentFrom; }
// Hunted: how many Ubermorphs come in `wave`: one per level on its own waves, and once permanent one
// in every wave, one more with each later Hunted wave; at most HuntersCap.
inline unsigned HuntersFor(unsigned wave, const Config& c, int forced = 0) {
    const bool now = forced == kHunted || HasCurse(wave, c, kHunted);
    if (!c.levels) return now ? 1u : 0u;
    const unsigned n = Occurrences(kHunted, wave, c, forced);
    unsigned h = 0;
    if (n && n < c.permanentFrom) h = now ? n : 0u;
    else if (n >= c.permanentFrom) h = 1 + (n - c.permanentFrom);
    return h > c.huntersCap ? c.huntersCap : h;
}
// The share of `regular` enemies a curse takes (at least one when it is on at all).
inline unsigned ShareOf(unsigned regular, unsigned percent) {
    if (!percent || !regular) return 0;
    const unsigned n = (regular * percent + 50) / 100;
    return n < 1 ? 1 : n > regular ? regular : n;
}
// Per enemy: is this one of the cursed share? A hash of the enemy's key, the curse and the wave.
inline bool Picked(uint32_t key, int curse, unsigned wave, unsigned percent) {
    if (!percent) return false;
    if (percent >= 100) return true;
    return Mix(key * 0x9E3779B1u ^ static_cast<uint32_t>(curse) * 0x85EBCA77u ^ wave * 0xC2B2AE3Du) % 100u < percent;
}
// A curse that replaces the wave's enemies (Play Time!; 0.1.3.275: no longer POP!, whose share of the
// enemies carries a crawler instead, runtime_coop_buffs.inc rider).
inline bool ReplacesWave(int c) { return c == kPlayTime; }
// Play Time!: how many packs for a wave of `regular` enemies (at most 120, at least 1).
inline unsigned PlayTimeCount(unsigned regular, const Config& c) {
    const unsigned n = (regular * c.playTimePercent + 50) / 100;
    return n < 1 ? 1 : n > 120 ? 120 : n;
}
// POP!: exploders and crawlers for a wave of `regular` enemies, half each (the odd one an exploder).
// POP!: the wave's count split between exploders and crawlers, the crawlers' half then times
// PopCrawlerPercent (300: three times as many crawlers).
inline void PopCounts(unsigned regular, unsigned& exploders, unsigned& crawlers, unsigned crawlerPercent = 300) {
    const unsigned n = regular < 1 ? 1 : regular > 120 ? 120 : regular;
    const unsigned half = n / 2;
    exploders = n - half;
    crawlers = (half * crawlerPercent + 50) / 100;
}
// 0.1.3.388: the campaign curse's draw (runtime_coop_escalation.inc, campaigncurse::Tick): one curse
// by the weights w[1..13] (0: left out), another one than `avoid` (the curse the last turn drew,
// whether its CampaignChance let it come or not) if another one has a weight; `r` a random number.
// kNone when no curse has a weight.
inline int DrawAvoiding(const unsigned* w, int avoid, uint32_t r) {
    unsigned others = 0, all = 0;
    for (int c = kFrail; c < kCurseEnd; ++c) { all += w[c]; if (c != avoid) others += w[c]; }
    const bool skip = others > 0;
    const unsigned total = skip ? others : all;
    if (!total) return kNone;
    r %= total;
    for (int c = kFrail; c < kCurseEnd; ++c) {
        if ((skip && c == avoid) || !w[c]) continue;
        if (r < w[c]) return c;
        r -= w[c];
    }
    return kNone;
}
// How many extra enemies Horde adds to a queue of `queued`.
inline unsigned HordeExtra(unsigned queued, const Config& c) { return (queued * c.hordeExtra + 50) / 100; }

}  // namespace survival_curses
