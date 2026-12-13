// Dead Space 2 United by Richard Hafer.
// 0.1.3.409 (the user: "create a tool for the more enemy's feature to add new spawns to the game
// via an overlay", then "extend the feature for more complex spawns so the proximity spawn trigger
// can activate another spawn point rather than spawn an enemy and the enemy spawned can be
// randomized and multiplied themselves, and given a % chance of it being active in a playthrough
// determined by seed"): the Spawn Editor's model, without Windows. The overlay
// (runtime_coop_spawnedit.inc) shows a Draft as rows, steps its values and writes it into
// DS2ExtraSpawns.tsv through these, so the file the randomizer reads is always one that
// extra_spawns.h accepts.
#pragma once
#include "extra_spawns.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ds2 {
namespace spawnedit {

enum class KindChoice { Named, Random, None };
struct Draft {
    // where: Isaac's spot, or this far ahead of him (0 = where he stands)
    float ahead = 0.0f;
    KindChoice choice = KindChoice::Named;
    std::string kind;                 // KindChoice::Named
    std::vector<std::string> pick;    // KindChoice::Random: empty = the ordinary kinds
    unsigned count = 1;               // 1..8
    bool multiply = false;
    unsigned chance = 100;            // 1..100: % of playthroughs (by the seed) the point is there
    ExtraTrigger trigger = ExtraTrigger::Near;
    float radius = 10.0f;             // 1..100 m
    std::string id;                   // the point's name
    std::vector<std::string> activate;
    unsigned delayMs = 0;
    bool thisLevel = true;            // false: every level
    // a point being edited keeps its spot until MOVE HERE
    bool keepSpot = false;
    float position[3]{};
    float yaw = 0.0f;
};

constexpr float kAheadSteps[] = {0.0f, 2.0f, 4.0f, 8.0f, 12.0f};
constexpr unsigned kCountMax = 8;

inline float normalYaw(float yaw) {
    while (yaw > 180.0f) yaw -= 360.0f;
    while (yaw <= -180.0f) yaw += 360.0f;
    return yaw;
}
// The spot and facing of a new point from Isaac's position and forward vector: at his feet it
// faces where he faces, ahead of him it faces back at him (an enemy that comes at the player).
inline void placeFrom(const float position[3], const float forward[3], float ahead, float out[3], float& yaw) {
    double fx = forward[0], fz = forward[2];
    const double length = std::sqrt(fx * fx + fz * fz);
    if (length > 1e-4) { fx /= length; fz /= length; } else { fx = 0.0; fz = 1.0; }
    out[0] = position[0] + static_cast<float>(fx * ahead);
    out[1] = position[1];
    out[2] = position[2] + static_cast<float>(fz * ahead);
    const float facing = static_cast<float>(std::atan2(fx, fz) * 180.0 / 3.14159265358979);
    yaw = normalYaw(ahead > 0.0f ? facing + 180.0f : facing);
}

// The first free name p1, p2, ... among `used` (case sensitive, like the file).
inline std::string freeId(const std::vector<std::string>& used, const char* prefix = "p") {
    for (unsigned n = 1; n < 100000; ++n) {
        const std::string id = prefix + std::to_string(n);
        if (std::find(used.begin(), used.end(), id) == used.end()) return id;
    }
    return std::string();
}

// "a, b,c" -> {"a","b","c"}; false (and why) on a bad or repeated name.
inline bool parseIdList(const std::string& text, std::vector<std::string>& out, std::string& why) {
    out.clear();
    std::string clean;
    for (char c : text) if (c != ' ') clean += c;
    if (clean.empty()) return true;
    for (const auto& id : splitExtra(clean, ',')) {
        if (id.empty()) continue;
        if (!validExtraId(id)) { why = "A name is letters, digits and _ (24 at most): " + id.substr(0, 24); return false; }
        if (std::find(out.begin(), out.end(), id) != out.end()) { why = id + " is named twice"; return false; }
        out.push_back(id);
    }
    if (out.size() > kExtraActivateMax) { why = "8 names at most"; return false; }
    return true;
}
inline std::string joinIds(const std::vector<std::string>& ids, const char* by = ",") {
    std::string out;
    for (const auto& id : ids) out += (out.empty() ? "" : by) + id;
    return out;
}

// The file line a draft makes at `spot`/`yaw` on `level` (empty: every level). False (and why)
// when the draft cannot be a point; the line it makes always passes parseExtraSpawnRow.
inline bool buildLine(const Draft& d, const float spot[3], float yaw, const std::string& level, ExtraSpawnLine& out, std::string& why) {
    ExtraSpawnLine line;
    line.type = ExtraSpawnLine::Type::Area;
    line.radius = d.radius;
    ExtraSpawnRule& r = line.rule;
    r.kind = d.choice == KindChoice::Random ? "random" : d.choice == KindChoice::None ? "none" : d.kind;
    r.count = d.count;
    r.chance = d.chance;
    r.hasPosition = true;
    r.position[0] = spot[0]; r.position[1] = spot[1]; r.position[2] = spot[2];
    r.hasYaw = true;
    r.yaw = std::round(normalYaw(yaw));
    r.arrival = ExtraArrival::Direct;
    r.level = d.thisLevel ? level : std::string();
    r.id = d.id;
    r.trigger = d.trigger;
    r.activate = d.activate;
    r.delayMs = d.delayMs;
    if (d.choice == KindChoice::Random) r.pick = d.pick;
    r.multiply = d.multiply && d.choice != KindChoice::None;
    if (d.choice == KindChoice::Named && !validExtraKind(d.kind)) { why = "Pick an enemy kind"; return false; }
    if (d.choice == KindChoice::None && d.activate.empty()) { why = "A point with no enemy has to activate another point"; return false; }
    if (d.trigger != ExtraTrigger::Near && d.id.empty()) { why = "A point another one activates needs a name"; return false; }
    if (!d.id.empty() && std::find(d.activate.begin(), d.activate.end(), d.id) != d.activate.end()) { why = "A point cannot activate itself"; return false; }
    if (d.thisLevel && level.empty()) { why = "The level is not known yet: set Level to every level, or wait"; return false; }
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(spot[i]) || std::fabs(spot[i]) > kExtraCoordinateMax) { why = "Isaac's position could not be read"; return false; }
    // the row through the file's own reader: whatever it refuses, the editor never writes
    ExtraSpawnLine check;
    if (!parseExtraSpawnRow(formatExtraSpawnRow(line), check)) { why = "That point would not read back (a value is out of range)"; return false; }
    out = check;
    out.raw.clear();   // written from the rule, never from a text that was read
    return true;
}
// A draft from a file line, to edit it.
inline Draft draftFrom(const ExtraSpawnLine& line) {
    Draft d;
    const ExtraSpawnRule& r = line.rule;
    d.choice = r.kind == "random" ? KindChoice::Random : r.kind == "none" ? KindChoice::None : KindChoice::Named;
    if (d.choice == KindChoice::Named) d.kind = r.kind;
    d.pick = r.pick;
    d.count = r.count ? r.count : 1;
    d.multiply = r.multiply;
    d.chance = r.chance ? r.chance : 100;
    d.trigger = r.trigger;
    d.radius = line.radius;
    d.id = r.id;
    d.activate = r.activate;
    d.delayMs = r.delayMs;
    d.thisLevel = !r.level.empty();
    d.keepSpot = true;
    d.position[0] = r.position[0]; d.position[1] = r.position[1]; d.position[2] = r.position[2];
    d.yaw = r.hasYaw ? r.yaw : 0.0f;
    return d;
}

// The names of the area points on `level` (and on every level), but the line at `skip`.
inline std::vector<std::string> idsOn(const std::vector<ExtraSpawnLine>& lines, const std::string& level, size_t skip = SIZE_MAX) {
    std::vector<std::string> out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i == skip || lines[i].type != ExtraSpawnLine::Type::Area || lines[i].rule.id.empty()) continue;
        const auto& l = lines[i].rule.level;
        if (l.empty() || level.empty() || sameExtraLevel(l, level)) out.push_back(lines[i].rule.id);
    }
    return out;
}

// Put `line` into the file's lines: a new one at the end (at: SIZE_MAX) or in place of the line
// at `at`. Refused when a name would be taken twice on a level or the file would grow too big.
// The text to write comes from formatExtraSpawnLines, which parseExtraSpawnLines reads back.
inline bool putLine(std::vector<ExtraSpawnLine>& lines, const ExtraSpawnLine& line, size_t at, std::string& why) {
    if (at != SIZE_MAX && (at >= lines.size() || lines[at].type != ExtraSpawnLine::Type::Area)) { why = "That point is no longer in the file"; return false; }
    size_t rows = 0;
    for (const auto& l : lines) rows += l.type != ExtraSpawnLine::Type::Other;
    if (at == SIZE_MAX && rows >= kExtraSpawnsMaxRows) { why = "The file is full (2048 rows)"; return false; }
    if (!line.rule.id.empty()) {
        const auto taken = idsOn(lines, line.rule.level, at);
        if (std::find(taken.begin(), taken.end(), line.rule.id) != taken.end()) { why = "The name " + line.rule.id + " is taken on this level"; return false; }
    }
    auto next = lines;
    if (at == SIZE_MAX) next.push_back(line); else next[at] = line;
    const std::string text = formatExtraSpawnLines(next);
    std::vector<ExtraSpawnLine> back;
    if (text.size() > kExtraSpawnsMaxBytes || !parseExtraSpawnLines(text, back)) { why = "The file would not read back"; return false; }
    lines.swap(next);
    return true;
}
// Take the line at `at` out. Points that activated it keep the name (a name that names no point
// does nothing); the count of those is returned in `orphans` so the panel can say so.
inline bool removeLine(std::vector<ExtraSpawnLine>& lines, size_t at, unsigned& orphans, std::string& why) {
    orphans = 0;
    if (at >= lines.size() || lines[at].type != ExtraSpawnLine::Type::Area) { why = "That point is no longer in the file"; return false; }
    const std::string id = lines[at].rule.id;
    lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(at));
    if (!id.empty())
        for (const auto& l : lines)
            if (std::find(l.rule.activate.begin(), l.rule.activate.end(), id) != l.rule.activate.end()) ++orphans;
    return true;
}

// The file as the editor reads it: what parseExtraSpawnLines accepts, or an empty file (only
// blank space), which the editor fills with the header on its first save.
inline bool parseFileText(const std::string& text, std::vector<ExtraSpawnLine>& out) {
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) { out.clear(); return true; }
    return parseExtraSpawnLines(text, out);
}

// One line of the SPAWNS list for a point: name, enemy, count, chance, trigger.
inline std::string describe(const ExtraSpawnLine& line) {
    const auto& r = line.rule;
    std::string what = r.kind == "random" ? (r.pick.empty() ? std::string("RANDOM") : "RANDOM " + joinIds(r.pick, "/")) : r.kind == "none" ? std::string("NO ENEMY") : r.kind;
    if (r.kind != "none") what += " x" + std::to_string(r.count ? r.count : 1) + (r.multiply ? "+" : "");
    if (what.size() > 30) what = what.substr(0, 29) + "~";
    return what;
}
inline const char* triggerName(ExtraTrigger t) {
    return t == ExtraTrigger::Chain ? "ACTIVATED" : t == ExtraTrigger::Armed ? "ARMED, THEN NEAR" : "NEAR";
}

// 0.1.3.415 (the user: "give spawn zones an on screen effect with the overlay"): each point of
// this level drawn on the screen as a ring on the floor at its radius, with its name, kind,
// distance and state. [SpawnEditor] ShowZones: 0 never, 1 while the Spawn Editor is open,
// 2 also while playing, when [DS2Randomizer] ExtraSpawns is on (the points can fire).
enum ZonesSetting : int { kZonesOff = 0, kZonesWithEditor = 1, kZonesAlways = 2 };
inline int clampZonesSetting(int v) { return v < kZonesOff || v > kZonesAlways ? kZonesAlways : v; }
inline bool zonesShown(int setting, bool editorOpen, bool extraOn) {
    if (setting == kZonesOff) return false;
    return editorOpen || (setting == kZonesAlways && extraOn);
}
// At most this many zones, the nearest, and none farther than kZoneRange.
constexpr int kZonesMax = 16;
constexpr float kZoneRange = 60.0f;
// The colour (0xAARRGGBB) for a point's state letter (DS2Randomizer_SpawnEditorState): waiting
// or armed cyan, starting orange, fired grey, not there this run dim red; 0 = not drawn
// (another level). '?' (the states do not line up with the file yet) white.
inline uint32_t zoneColor(char state) {
    switch (state) {
    case 'L': return 0;
    case 'F': return 0xFF8C949Cu;
    case 'P': return 0xFFFFB040u;
    case 'O': return 0xFFB04848u;
    case 'A': case 'W': return 0xFF40D8FFu;
    default: return 0xFFF0F0F0u;
    }
}
inline const char* zoneStateText(char state) {
    switch (state) {
    case 'F': return "FIRED";
    case 'A': return "ARMED";
    case 'P': return "STARTING";
    case 'O': return "OFF THIS RUN";
    case 'W': return "WAITING";
    default: return "";
    }
}
// A point that waits pulses; a fired or absent one stays dim.
inline bool zonePulses(char state) { return state == 'A' || state == 'W' || state == 'P'; }

}  // namespace spawnedit
}  // namespace ds2
