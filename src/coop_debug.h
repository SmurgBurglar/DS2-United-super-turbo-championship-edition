// Dead Space 2 United by Richard Hafer.
#pragma once
// Pure logic of the debug menu (runtime_coop_debugmenu.inc): tabs, the cursor,
// the checkpoint rows from map.txt (generated_checkpoints.h), the cheat rows and
// the second-press confirmation. No game memory is touched here.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include "generated_checkpoints.h"

namespace coop_debug {
using ds2checkpoints::kChapterCount;
using ds2checkpoints::kChapters;
using ds2checkpoints::kCheckpointCount;
using ds2checkpoints::kCheckpoints;

enum Tab : int { kLevels, kWeapons, kSupplies, kSuits, kCheats, kGameplay, kHost, kTest, kTabCount };   // 0.1.3.272: GAMEPLAY
inline const char* TabName(int t) {
    static const char* const kNames[kTabCount] = {"LEVELS", "WEAPONS", "SUPPLIES", "SUITS", "CHEATS", "GAMEPLAY", "HOST", "TEST"};
    return t >= 0 && t < kTabCount ? kNames[t] : "?";
}

// --- the HOST tab: the director's tools, then the ones every machine applies ---
enum HostRow : int {
    kStartRun, kJumpWave, kEndWave, kSpawnEnemy, kSpawnCount, kHoldDirector, kMaxAlive, kRestartRun, kKillAll,
    kHealAll, kReviveAll, kSupplyAll, kCreditsAll, kGatherAll, kGodAll, kRestartCheckpoint, kHostRowCount
};
inline const char* HostRowName(int r) {
    static const char* const kNames[kHostRowCount] = {
        "Start the run now", "Jump to wave", "End this wave / skip the break", "Spawn enemy", "Spawn how many", "Director hold", "Max alive", "Restart the run",
        "Kill all enemies", "Heal everyone", "Respawn the downed now", "Supply drop for everyone", "Credits for everyone", "Everyone to me",
        "God mode for everyone", "Restart at the checkpoint"};
    return r >= 0 && r < kHostRowCount ? kNames[r] : "?";
}
// The director's half goes through DS2Survival_Admin; the rest is applied on every machine.
inline bool HostRowIsDirector(int r) { return r >= kStartRun && r <= kRestartRun; }
inline bool HostRowIsEveryone(int r) { return r >= kHealAll && r <= kGodAll; }
// 0.1.3.266 (the user: "remove the need to select an option twice in the debug except for loading
// checkpoints"): only Restart checkpoint (a checkpoint load) asks for a second press
inline bool HostRowNeedsConfirm(int r) { return r == kRestartCheckpoint; }
// The rows Q/E change instead of paging.
inline bool HostRowHasValue(int r) { return r == kJumpWave || r == kSpawnEnemy || r == kSpawnCount || r == kMaxAlive; }
struct HostValues {
    int wave = 5, family = 0, maxAlive = 0, count = 1;
};
// Q/E on a value row; `families` is how many kinds the director offers.
inline void StepHostValue(HostValues& v, int row, int d, int families) {
    if (row == kJumpWave) {
        v.wave += d;
        if (v.wave < 1) v.wave = 1;
        if (v.wave > 999) v.wave = 999;
    } else if (row == kSpawnEnemy && families > 0) {
        v.family = ((v.family + d) % families + families) % families;
    } else if (row == kSpawnCount) {
        v.count += d;
        if (v.count < 1) v.count = 1;
        if (v.count > 10) v.count = 10;
    } else if (row == kMaxAlive) {
        v.maxAlive += d;
        if (v.maxAlive < 0) v.maxAlive = 0;
        if (v.maxAlive > 40) v.maxAlive = 40;
    }
}
// The wire commands of the tools every machine applies (SVNT kind 12).
// kCmdJump: the host's LEVELS jump, value = checkpoint row, pos = its GUID's first three words.
enum EveryoneCommand : int { kCmdHeal = 1, kCmdRevive, kCmdSupply, kCmdCredits, kCmdGather, kCmdGod, kCmdJump };
inline int EveryoneCommandFor(int row) {
    switch (row) {
    case kHealAll: return kCmdHeal;
    case kReviveAll: return kCmdRevive;
    case kSupplyAll: return kCmdSupply;
    case kCreditsAll: return kCmdCredits;
    case kGatherAll: return kCmdGather;
    case kGodAll: return kCmdGod;
    default: return 0;
    }
}

enum Cheat : int {
    kGodMode, kInfiniteStasis, kShowEnemies, kZeroG, kPhasingEnemies, kTwitchyEnemies, kFullHealth, kRefillStasis, kAddCredits, kAddNodes,
    kSuperKinesisZone, kModelScale, kEndlessStasis,
    // 0.1.3.284 (the user: "move powerups into the ingame gameplay tab"): the power-ups come last; the
    // CHEATS tab shows the rows before them, the GAMEPLAY tab them after its curse rows
    kPowerMaxAmmo, kPowerNuke, kPowerDoublePoints, kPowerInvulnerable, kPowerHandCannon, kPowerBerserk, kPowerSuperKinesis, kPowerChaos, kPowerCloak, kPowerRepellant, kPowerStasisCoat, kCheatCount
};
constexpr int kCheatTabRows = kPowerMaxAmmo, kPowerRows = kCheatCount - kPowerMaxAmmo;
// 0.1.3.415 (the user: "from cheats remove super kinesis zone, model scale, phasing and twitchy"):
// the CHEATS tab shows these, in this order. The others keep their code and numbers.
constexpr int kCheatTabShown[] = {kGodMode, kInfiniteStasis, kShowEnemies, kZeroG, kFullHealth, kRefillStasis, kAddCredits, kAddNodes, kEndlessStasis};
constexpr int kCheatTabShownCount = static_cast<int>(sizeof(kCheatTabShown) / sizeof(kCheatTabShown[0]));
// The cheat on CHEATS tab row `row`; -1 past the end.
constexpr int CheatOnTab(int row) { return row >= 0 && row < kCheatTabShownCount ? kCheatTabShown[row] : -1; }
inline const char* CheatName(int c) {
    static const char* const kNames[kCheatCount] = {"God mode", "Infinite stasis", "Show all enemies", "Zero G", "Phasing enemies", "Twitchy enemies", "Full health", "Refill stasis", "Add credits", "Add power nodes",
                                                    "Super Kinesis zone", "Model scale (enemy in the aim)", "Endless stasis",
                                                    "Power-up: Endless Mag", "Power-up: Super Stasis", "Power-up: Double Points", "Power-up: Invulnerable",
                                                    "Power-up: Hand Cannon", "Power-up: Berserk", "Power-up: Super Kinesis", "Power-up: Chaos", "Power-up: See No Evil", "Power-up: Repellant", "Power-up: Stasis Coating" };
    return c >= 0 && c < kCheatCount ? kNames[c] : "?";
}
// The power-up rows: the buff (survival_buffs.h numbers), 0 for any other row. The director gives it
// as if the host had walked into its beacon ([Buffs], DS2Survival_Admin command 8).
constexpr int CheatBuff(int c) {
    switch (c) {
    case kPowerMaxAmmo: return 1;        // survival_buffs::kMaxAmmo
    case kPowerNuke: return 2;           // kNuke
    case kPowerDoublePoints: return 3;   // kDoublePoints
    case kPowerInvulnerable: return 4;   // kInvulnerable
    case kPowerHandCannon: return 6;     // kHandCannon
    case kPowerBerserk: return 5;        // kBerserk
    case kPowerSuperKinesis: return 7;   // kSuperKinesis
    case kPowerChaos: return 9;          // kChaos
    case kPowerCloak: return 10;         // kCloak
    case kPowerRepellant: return 11;     // kRepellant (0.222)
    case kPowerStasisCoat: return 12;    // kStasisCoat (0.230)
    default: return 0;
    }
}
// The spawn's wire value: the kind in the low byte, how many (1..10) in the next.
constexpr int SpawnValue(int family, int count) { return (family & 0xFF) | ((count < 1 ? 1 : count > 10 ? 10 : count) << 8); }
constexpr int SpawnFamily(int value) { return value & 0xFF; }
constexpr int SpawnCount(int value) { return ((value >> 8) & 0xFF) < 1 ? 1 : ((value >> 8) & 0xFF) > 10 ? 10 : ((value >> 8) & 0xFF); }
constexpr int kAdminBuff = 8;   // DS2Survival_Admin: give a power-up
constexpr int kAdminBuffHold = 10;   // DS2Survival_Admin: a power-up held on (value buff + 100) or let go (value buff)
constexpr int kAdminTwitchy = 9;   // DS2Survival_Admin: the curse TWITCHY forced on (1) or off (0)
constexpr int kAdminCurse = 11;   // DS2Survival_Admin: every survival wave gets curse `value` (survival_curses.h), 0 = the schedule again
// 0.1.3.272: the GAMEPLAY tab (it replaced the CHEATS tab's "Curse" row): one row per curse (row + 1 =
// survival_curses.h's number), its level: 0 AUTO (the schedule's), 1..10, 11 OFF (survival_curses::kLevelOff).
constexpr int kAdminCurseLevel = 12;   // DS2Survival_Admin: value = curse | level << 8
constexpr int kCurseRows = 13, kCurseLevelOff = 11, kCurseLevelCount = 12;
inline int NextCurseLevel(int level, int d) { return ((level + d) % kCurseLevelCount + kCurseLevelCount) % kCurseLevelCount; }
constexpr int CurseLevelValue(int curse, int level) { return (curse & 0xFF) | ((level & 0xFF) << 8); }
// The curses only the director's survival waves bring (Horde, Twitchy, Play Time!, POP!, Hunted).
constexpr bool CurseSurvivalOnly(int curse) { return curse == 6 || curse == 8 || curse == 9 || curse == 10 || curse == 11; }
inline bool CheatIsToggle(int c) { return c == kGodMode || c == kInfiniteStasis || c == kShowEnemies || c == kPhasingEnemies || c == kTwitchyEnemies || c == kSuperKinesisZone || c == kEndlessStasis; }   // 0.1.3.252: the test rows went to the TEST tab
// 0.1.3, merged in 0.227: the Zero G cheat (kZeroG above).
// Zero G steps AUTO (the map's own gravity) -> ON -> OFF (gravity in zero-G rooms) -> AUTO.
enum ZeroGMode : int { kZeroGAuto, kZeroGOn, kZeroGOff, kZeroGModeCount };
inline int NextZeroG(int m) { return m >= 0 && m + 1 < kZeroGModeCount ? m + 1 : kZeroGAuto; }
inline const char* ZeroGName(int m) { return m == kZeroGOn ? "ON" : m == kZeroGOff ? "OFF" : "AUTO"; }
// What the movement component gets: whether its vector is replaced by zero or by `gravity`.
enum ZeroGAction : int { kZeroGLeave, kZeroGClear, kZeroGWeight };
inline ZeroGAction ZeroGFor(int mode, float fieldLength) {
    if (mode == kZeroGOn) return kZeroGClear;
    if (mode == kZeroGOff && !(fieldLength > 0.1f)) return kZeroGWeight;
    return kZeroGLeave;
}
// Usable without a local Isaac of one's own.
inline bool CheatNeedsNoIsaac(int c) { return CheatIsToggle(c); }

struct Cursor {
    int tab = kLevels;
    int row[kTabCount]{};
    int top[kTabCount]{};
};
inline void StepTab(Cursor& c, int d) { c.tab = ((c.tab + d) % kTabCount + kTabCount) % kTabCount; }
// Rows wrap around at both ends.
inline void StepRow(Cursor& c, int d, int count) {
    if (count <= 0) { c.row[c.tab] = 0; return; }
    c.row[c.tab] = ((c.row[c.tab] + d) % count + count) % count;
}
// The window of `visible` rows keeps the selection in view.
inline void Fit(Cursor& c, int count, int visible) {
    int& row = c.row[c.tab];
    int& top = c.top[c.tab];
    if (count <= 0) { row = top = 0; return; }
    if (row >= count) row = count - 1;
    if (row < 0) row = 0;
    if (visible < 1) visible = 1;
    if (row < top) top = row;
    if (row >= top + visible) top = row - visible + 1;
    if (top > count - visible) top = count - visible > 0 ? count - visible : 0;
    if (top < 0) top = 0;
}

// --- checkpoints ---
// "CH04  stalker room debug": the chapter label and the name with spaces.
inline void CheckpointLabel(unsigned index, char* out, size_t size) {
    if (!out || !size) return;
    if (index >= kCheckpointCount) { std::snprintf(out, size, "?"); return; }
    const auto& cp = kCheckpoints[index];
    const char* chapter = cp.chapter < kChapterCount ? kChapters[cp.chapter].label : "?";
    size_t n = static_cast<size_t>(std::snprintf(out, size, "%s  ", chapter));
    if (n >= size) return;
    for (const char* s = cp.name; *s && n + 1 < size; ++s) out[n++] = *s == '_' ? ' ' : *s;
    out[n] = 0;
}
// The first row of the next (dir > 0) or the previous chapter.
inline int ChapterJump(int row, int dir) {
    if (row < 0 || static_cast<unsigned>(row) >= kCheckpointCount) return 0;
    const unsigned here = kCheckpoints[row].chapter;
    if (dir > 0) {
        for (unsigned i = static_cast<unsigned>(row) + 1; i < kCheckpointCount; ++i)
            if (kCheckpoints[i].chapter != here) return static_cast<int>(i);
        return 0;
    }
    const unsigned first = kChapters[here].first;
    if (static_cast<unsigned>(row) != first) return static_cast<int>(first);
    const unsigned prev = here ? here - 1 : kChapterCount - 1;
    return static_cast<int>(kChapters[prev].first);
}

// A second press on the same row within the window confirms.
struct Confirm {
    int tab = -1, row = -1;
    uint32_t at = 0;
    bool Press(int t, int r, uint32_t now, uint32_t windowMs) {
        const bool second = t == tab && r == row && now - at <= windowMs;
        if (second) { tab = row = -1; at = 0; return true; }
        tab = t;
        row = r;
        at = now;
        return false;
    }
    bool Armed(int t, int r, uint32_t now, uint32_t windowMs) const { return t == tab && r == row && now - at <= windowMs; }
};
}  // namespace coop_debug
