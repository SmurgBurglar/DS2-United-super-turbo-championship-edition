// Dead Space 2 United by Richard Hafer.
#pragma once
// Extra spawns: enemies a spawner brings along, placed where the designer
// stood. One row per placement in plugins\DS2ExtraSpawns.tsv:
//
//   source_guid  kind  count  chance  x  y  z  yaw  arrival  level
//
// source_guid is the spawner's identity (the placement readout lists the
// nearest ones), kind a family (Guardian, Stalker, Zombie ...) or a pool
// package name (super_slasher, stalker_crawling ...), count how many, chance
// in percent decided by the seed, x y z yaw the spot and facing from the
// readout, arrival "direct" (placed at x y z) or "here" (left wherever the
// spawner puts it, for vent spawners). Columns after chance may be empty;
// an empty arrival means direct when x y z are given and here otherwise.
//
// A row whose source_guid is `near` or `near:<metres>` (20.09.2026) is bound
// to no spawner at all: it fires once when the player comes within that many
// metres (default 20: close enough to be in the room, far enough not to
// watch it appear) of x y z, driven through whichever live spawner the
// session has seen whose own target still resolves. For rooms where nothing
// spawns when the door opens. Position required, arrival is always direct;
// the rules re-arm when the level's streams are torn down.
//
// 0.1.3.409 (the in-game Spawn Editor, runtime_coop_spawnedit.inc): an optional
// tenth column, level, names the level stream the row belongs to (the game's
// GameMainLoop stream, like ch04\ch04_a). A row with a level fires only there;
// an empty level fires on every level, as before. The old nine-column header is
// still read, and nine-column rows are read under the new one. Coordinates are
// finite and within 100 km, yaw within +-720 degrees; anything else refuses the
// file, so a hand edit can never place an enemy at NaN.
//
// 0.1.3.409 (the user: "the proximity spawn trigger can activate another spawn point rather
// than spawn an enemy and the enemy spawned can be randomized and multiplied themselves, and
// given a % chance of it being active in a playthrough determined by seed"): an eleventh
// column, options, `key=value` pairs split by `;`:
//   id=<name>          the point's name (letters, digits, _; 24 at most), unique per level
//   trigger=near       (default) fires when the player comes within the radius
//   trigger=chain      fires only when another point activates it
//   trigger=armed      needs another point to activate it, then fires on proximity
//   activate=<id>,...  when it fires, these points (same level) are activated (8 at most)
//   delay=<ms>         when activated, wait this long first (0 to 60000)
//   pick=K1|K2|...     with kind `random`: each enemy is drawn from these kinds (16 at most)
//   multiply=1         each enemy comes as many times as [MoreEnemies] gives its kind
//                      (with MoreEnemies on; 16 enemies per firing at most)
// kind `random` draws every enemy (from pick=, else from the ordinary necromorph kinds),
// kind `none` spawns nothing and only activates (needs activate=). chance is now also the
// chance that an area point is there at all in a playthrough, decided by the seed and the
// point's name (so the same seed gives the same points). Every point fires once per level
// (a checkpoint reload arms them again), so a chain that loops back stops by itself.
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "spawner_rules.h"

namespace ds2 {
enum class ExtraArrival { Here, Direct };
enum class ExtraTrigger { Near, Chain, Armed };
struct ExtraSpawnRule {
    std::string kind;
    unsigned count = 1, chance = 100;
    bool hasPosition = false;
    float position[3]{};
    bool hasYaw = false;
    float yaw = 0.0f;
    ExtraArrival arrival = ExtraArrival::Here;
    std::string level;   // 0.1.3.409: empty = every level
    // 0.1.3.409: the options column
    std::string id;
    ExtraTrigger trigger = ExtraTrigger::Near;
    std::vector<std::string> activate;
    std::vector<std::string> pick;
    bool multiply = false;
    unsigned delayMs = 0;
    bool spawns() const { return kind != "none"; }
    bool random() const { return kind == "random"; }
};
using ExtraSpawnRules = std::map<Guid, std::vector<ExtraSpawnRule>>;
struct ExtraAreaRule { ExtraSpawnRule rule; float radius = 20.0f; };
using ExtraAreaRules = std::vector<ExtraAreaRule>;

constexpr const char* kExtraSpawnsHeaderOld = "source_guid\tkind\tcount\tchance\tx\ty\tz\tyaw\tarrival";
constexpr const char* kExtraSpawnsHeader = "source_guid\tkind\tcount\tchance\tx\ty\tz\tyaw\tarrival\tlevel\toptions";
constexpr size_t kExtraIdMax = 24, kExtraActivateMax = 8, kExtraPickMax = 16, kExtraOptionsMax = 512;
constexpr unsigned kExtraDelayMaxMs = 60000;
constexpr unsigned kExtraCopiesMax = 16;   // enemies of one firing, after multiply
constexpr size_t kExtraSpawnsMaxBytes = 1024 * 1024;
constexpr size_t kExtraSpawnsMaxRows = 2048;
constexpr size_t kExtraLevelMax = 63;
constexpr float kExtraCoordinateMax = 100000.0f;

inline bool parseExtraNumber(const std::string& text, float& value) {
    if (text.empty() || text.size() > 32) return false;
    char* end = nullptr;
    value = std::strtof(text.c_str(), &end);
    return end && *end == '\0' && std::isfinite(value);
}

// A level stream name as the file keeps it: letters, digits and _ - . \ /, at most 63.
inline bool validExtraLevel(const std::string& level) {
    if (level.size() > kExtraLevelMax) return false;
    for (char c : level)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.' && c != '\\' && c != '/') return false;
    return true;
}
// Case does not matter and / is \ (the game's own streams use \).
inline bool sameExtraLevel(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char x = static_cast<char>(std::tolower(static_cast<unsigned char>(a[i])));
        char y = static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
        if (x == '/') x = '\\';
        if (y == '/') y = '\\';
        if (x != y) return false;
    }
    return true;
}
// A row's level against the level being played: an empty row level is every level; a
// level-bound row never fires while the level is not known.
inline bool extraLevelMatches(const std::string& rowLevel, const std::string& here) {
    if (rowLevel.empty()) return true;
    return !here.empty() && sameExtraLevel(rowLevel, here);
}

inline bool validExtraKind(const std::string& kind) {
    if (kind.empty() || kind.size() > 32) return false;
    for (char c : kind) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    return true;
}
inline bool validExtraId(const std::string& id) {
    if (id.empty() || id.size() > kExtraIdMax) return false;
    for (char c : id) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    return true;
}
inline std::vector<std::string> splitExtra(const std::string& text, char by) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const auto at = text.find(by, start);
        out.push_back(text.substr(start, at == std::string::npos ? at : at - start));
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}
// The options column into `rule`. False on anything unknown, repeated or out of range.
inline bool parseExtraOptions(const std::string& text, ExtraSpawnRule& rule) {
    if (text.size() > kExtraOptionsMax) return false;
    if (text.empty()) return true;
    bool seen[6]{};
    for (const auto& pair : splitExtra(text, ';')) {
        if (pair.empty()) continue;   // a trailing ;
        const auto eq = pair.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = pair.substr(0, eq), value = pair.substr(eq + 1);
        int k = key == "id" ? 0 : key == "trigger" ? 1 : key == "activate" ? 2 : key == "delay" ? 3 : key == "pick" ? 4 : key == "multiply" ? 5 : -1;
        if (k < 0 || seen[k]) return false;
        seen[k] = true;
        switch (k) {
        case 0:
            if (!validExtraId(value)) return false;
            rule.id = value;
            break;
        case 1:
            if (value == "near") rule.trigger = ExtraTrigger::Near;
            else if (value == "chain") rule.trigger = ExtraTrigger::Chain;
            else if (value == "armed") rule.trigger = ExtraTrigger::Armed;
            else return false;
            break;
        case 2: {
            const auto ids = splitExtra(value, ',');
            if (ids.size() > kExtraActivateMax) return false;
            for (const auto& id : ids) {
                if (!validExtraId(id)) return false;
                for (const auto& other : rule.activate) if (other == id) return false;
                rule.activate.push_back(id);
            }
            break;
        }
        case 3: {
            if (value.empty() || value.size() > 5) return false;
            for (char c : value) if (c < '0' || c > '9') return false;
            const unsigned long ms = std::strtoul(value.c_str(), nullptr, 10);
            if (ms > kExtraDelayMaxMs) return false;
            rule.delayMs = static_cast<unsigned>(ms);
            break;
        }
        case 4: {
            const auto kinds = splitExtra(value, '|');
            if (kinds.size() > kExtraPickMax) return false;
            for (const auto& kind : kinds) {
                if (!validExtraKind(kind) || kind == "random" || kind == "none") return false;
                rule.pick.push_back(kind);
            }
            break;
        }
        case 5:
            if (value != "0" && value != "1") return false;
            rule.multiply = value == "1";
            break;
        }
    }
    return true;
}
inline std::string formatExtraOptions(const ExtraSpawnRule& rule) {
    std::string out;
    auto add = [&](const std::string& part) { if (!out.empty()) out += ";"; out += part; };
    if (!rule.id.empty()) add("id=" + rule.id);
    if (rule.trigger == ExtraTrigger::Chain) add("trigger=chain");
    if (rule.trigger == ExtraTrigger::Armed) add("trigger=armed");
    if (!rule.activate.empty()) {
        std::string ids;
        for (const auto& id : rule.activate) ids += (ids.empty() ? "" : ",") + id;
        add("activate=" + ids);
    }
    if (rule.delayMs) add("delay=" + std::to_string(rule.delayMs));
    if (!rule.pick.empty()) {
        std::string kinds;
        for (const auto& k : rule.pick) kinds += (kinds.empty() ? "" : "|") + k;
        add("pick=" + kinds);
    }
    if (rule.multiply) add("multiply=1");
    return out;
}

// One line of the file as the Spawn Editor keeps it: a row (bound to a spawner or an area
// row) or anything else (a comment, a blank line), which is written back as it was.
struct ExtraSpawnLine {
    enum class Type { Other, Spawner, Area };
    Type type = Type::Other;
    std::string raw;   // the line as read; empty for a row the editor made
    Guid source{};     // Spawner rows
    float radius = 20.0f;   // Area rows
    ExtraSpawnRule rule;
};

// One data row (not a comment, not blank). False when the plugin would refuse it.
inline bool parseExtraSpawnRow(const std::string& line, ExtraSpawnLine& out) {
    std::string columns[11];
    size_t count = 0, start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (count >= 11) return false;
        columns[count++] = line.substr(start, tab == std::string::npos ? tab : tab - start);
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    if (count < 2) return false;
    ExtraSpawnLine row;
    row.raw = line;
    if (columns[0] == "near" || columns[0].rfind("near:", 0) == 0) {
        row.type = ExtraSpawnLine::Type::Area;
        if (columns[0].size() > 5) {
            if (!parseExtraNumber(columns[0].substr(5), row.radius) || row.radius < 0.5f || row.radius > 100.0f) return false;
        }
    } else {
        row.type = ExtraSpawnLine::Type::Spawner;
        if (!parseSpawnerGuid(columns[0], row.source)) return false;
    }
    ExtraSpawnRule& rule = row.rule;
    rule.kind = columns[1];
    if (!validExtraKind(rule.kind)) return false;
    auto whole = [](const std::string& text, long low, long high, unsigned& value) {
        if (text.empty() || text.size() > 4) return false;
        for (char c : text) if (c < '0' || c > '9') return false;
        const long v = std::strtol(text.c_str(), nullptr, 10);
        if (v < low || v > high) return false;
        value = static_cast<unsigned>(v);
        return true;
    };
    if (!columns[2].empty() && !whole(columns[2], 1, 8, rule.count)) return false;
    if (!columns[3].empty() && !whole(columns[3], 1, 100, rule.chance)) return false;
    const bool anyCoordinate = !columns[4].empty() || !columns[5].empty() || !columns[6].empty();
    if (anyCoordinate) {
        for (unsigned i = 0; i < 3; ++i)
            if (!parseExtraNumber(columns[4 + i], rule.position[i]) || std::fabs(rule.position[i]) > kExtraCoordinateMax) return false;
        rule.hasPosition = true;
    }
    if (!columns[7].empty()) {
        if (!parseExtraNumber(columns[7], rule.yaw) || std::fabs(rule.yaw) > 720.0f) return false;
        rule.hasYaw = true;
    }
    // An explicit "here" wins over a position: the editor fills x y z from
    // the readout whatever arrival is picked.
    if (columns[8] == "direct") rule.arrival = ExtraArrival::Direct;
    else if (columns[8] == "here") rule.arrival = ExtraArrival::Here;
    else if (columns[8].empty()) rule.arrival = rule.hasPosition ? ExtraArrival::Direct : ExtraArrival::Here;
    else return false;
    // "direct" without a spot has nowhere to go
    if (rule.arrival == ExtraArrival::Direct && !rule.hasPosition) return false;
    if (!validExtraLevel(columns[9])) return false;
    rule.level = columns[9];
    if (!parseExtraOptions(columns[10], rule)) return false;
    if (!rule.pick.empty() && !rule.random()) return false;          // pick= is for kind random
    if (!rule.spawns() && rule.activate.empty()) return false;       // none and nothing to activate
    for (const auto& id : rule.activate) if (id == rule.id) return false;   // never itself
    if (row.type == ExtraSpawnLine::Type::Area) {
        // a spot is the whole point of an area rule, and it is placed there
        if (!rule.hasPosition) return false;
        rule.arrival = ExtraArrival::Direct;
        // only a named point can be activated
        if (rule.trigger != ExtraTrigger::Near && rule.id.empty()) return false;
    } else if (rule.trigger != ExtraTrigger::Near || !rule.id.empty() || rule.delayMs) {
        // a spawner row fires with its spawner; it can activate points, not be one
        return false;
    }
    out = std::move(row);
    return true;
}

// Every line of the file, in order. False (and `output` untouched) when the header or
// any row is refused, the file is over 1 MiB or has more than 2048 rows.
inline bool parseExtraSpawnLines(const std::string& text, std::vector<ExtraSpawnLine>& output) {
    if (text.size() > kExtraSpawnsMaxBytes) return false;
    std::istringstream input(text);
    std::string line;
    auto next = [&]() {
        if (!std::getline(input, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    if (!next() || (line != kExtraSpawnsHeader && line != kExtraSpawnsHeaderOld)) return false;
    std::vector<ExtraSpawnLine> parsed;
    size_t rows = 0;
    while (next()) {
        if (line.empty() || line[0] == '#') {
            ExtraSpawnLine other;
            other.raw = line;
            parsed.push_back(std::move(other));
            continue;
        }
        if (++rows > kExtraSpawnsMaxRows) return false;
        ExtraSpawnLine row;
        if (!parseExtraSpawnRow(line, row)) return false;
        parsed.push_back(std::move(row));
    }
    // a point's name is unique on its level (an empty level is every level)
    for (size_t i = 0; i < parsed.size(); ++i) {
        const auto& a = parsed[i].rule;
        if (parsed[i].type != ExtraSpawnLine::Type::Area || a.id.empty()) continue;
        for (size_t j = i + 1; j < parsed.size(); ++j) {
            const auto& b = parsed[j].rule;
            if (parsed[j].type == ExtraSpawnLine::Type::Area && b.id == a.id &&
                (a.level.empty() || b.level.empty() || sameExtraLevel(a.level, b.level))) return false;
        }
    }
    // a trailing newline is not a blank line of its own
    while (!parsed.empty() && parsed.back().type == ExtraSpawnLine::Type::Other && parsed.back().raw.empty()) parsed.pop_back();
    output = std::move(parsed);
    return true;
}

inline bool parseExtraSpawns(const std::string& text, ExtraSpawnRules& output, ExtraAreaRules* areasOut = nullptr) {
    std::vector<ExtraSpawnLine> lines;
    if (!parseExtraSpawnLines(text, lines)) return false;
    ExtraSpawnRules parsed;
    ExtraAreaRules areas;
    for (auto& line : lines) {
        if (line.type == ExtraSpawnLine::Type::Area) areas.push_back(ExtraAreaRule{std::move(line.rule), line.radius});
        else if (line.type == ExtraSpawnLine::Type::Spawner) parsed[line.source].push_back(std::move(line.rule));
    }
    output = std::move(parsed);
    if (areasOut) *areasOut = std::move(areas);
    return true;
}

inline size_t extraSpawnCount(const ExtraSpawnRules& rules) {
    size_t total = 0;
    for (const auto& entry : rules) total += entry.second.size();
    return total;
}

// "12.5", "20": the shortest text that reads back as the same float.
inline std::string extraNumberText(float value, int decimals) {
    char text[48];
    std::snprintf(text, sizeof(text), "%.*f", decimals, static_cast<double>(value));
    std::string s = text;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}
// A row as the file keeps it (no line end).
inline std::string formatExtraSpawnRow(const ExtraSpawnLine& line) {
    const ExtraSpawnRule& r = line.rule;
    std::string out;
    if (line.type == ExtraSpawnLine::Type::Area) {
        out = line.radius == 20.0f ? "near" : "near:" + extraNumberText(line.radius, 1);
    } else {
        char guid[40];
        std::snprintf(guid, sizeof(guid), "%08X-%08X-%08X-%08X", line.source[0], line.source[1], line.source[2], line.source[3]);
        out = guid;
    }
    out += "\t" + r.kind + "\t" + std::to_string(r.count) + "\t" + std::to_string(r.chance) + "\t";
    if (r.hasPosition) out += extraNumberText(r.position[0], 2) + "\t" + extraNumberText(r.position[1], 2) + "\t" + extraNumberText(r.position[2], 2);
    else out += "\t\t";
    out += "\t" + (r.hasYaw ? extraNumberText(r.yaw, 0) : std::string());
    out += "\t";
    out += r.arrival == ExtraArrival::Direct ? "direct" : "here";
    const std::string options = formatExtraOptions(r);
    if (!r.level.empty() || !options.empty()) out += "\t" + r.level;
    if (!options.empty()) out += "\t" + options;
    return out;
}
// The whole file under the new header: untouched lines as they were read.
inline std::string formatExtraSpawnLines(const std::vector<ExtraSpawnLine>& lines) {
    std::string out = std::string(kExtraSpawnsHeader) + "\n";
    for (const auto& line : lines) {
        out += line.type == ExtraSpawnLine::Type::Other || !line.raw.empty() ? line.raw : formatExtraSpawnRow(line);
        out += "\n";
    }
    return out;
}

// Two area rules that are the same rule (a reload keeps what such a rule already did).
inline bool sameExtraArea(const ExtraAreaRule& a, const ExtraAreaRule& b) {
    const auto& x = a.rule;
    const auto& y = b.rule;
    if (x.id != y.id || x.trigger != y.trigger || x.activate != y.activate || x.pick != y.pick || x.multiply != y.multiply || x.delayMs != y.delayMs) return false;
    if (x.kind != y.kind || x.count != y.count || x.chance != y.chance || std::fabs(a.radius - b.radius) > 0.01f ||
        x.hasYaw != y.hasYaw || (x.hasYaw && std::fabs(x.yaw - y.yaw) > 0.5f) || !sameExtraLevel(x.level, y.level)) return false;
    for (unsigned i = 0; i < 3; ++i) if (std::fabs(x.position[i] - y.position[i]) > 0.01f) return false;
    return true;
}

// An area rule's state in a level. A rule read while the game runs (the Spawn Editor just
// saved it where the player stands) waits until the player has been outside its radius once,
// so saving a spawn never drops the enemy on the player; ResetExtraAreas (a new level, a
// checkpoint reload) arms every rule again.
struct ExtraAreaArm { bool fired = false, waitLeave = false; };
inline bool extraAreaDue(ExtraAreaArm& arm, bool inside) {
    if (arm.fired) return false;
    if (arm.waitLeave) {
        if (!inside) arm.waitLeave = false;
        return false;
    }
    return inside;
}

// ---------------------------------------------------------------- 0.1.3.409: seed and chains
// FNV-1a over the seed and a text: the same seed and point always give the same answer.
inline uint64_t extraHash(uint32_t seed, const std::string& text, uint32_t a = 0, uint32_t b = 0) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint8_t byte) { h ^= byte; h *= 1099511628211ull; };
    for (int i = 0; i < 4; ++i) mix(static_cast<uint8_t>(seed >> (8 * i)));
    for (char c : text) mix(static_cast<uint8_t>(std::tolower(static_cast<unsigned char>(c)) == '/' ? '\\' : std::tolower(static_cast<unsigned char>(c))));
    for (int i = 0; i < 4; ++i) mix(static_cast<uint8_t>(a >> (8 * i)));
    for (int i = 0; i < 4; ++i) mix(static_cast<uint8_t>(b >> (8 * i)));
    h ^= h >> 33; h *= 0xff51afd7ed558ccdull; h ^= h >> 33;
    return h;
}
// What names an area point for the seed: its level and its id, else its kind and spot.
inline std::string extraPointIdentity(const ExtraAreaRule& area) {
    const auto& r = area.rule;
    std::string level = r.level;
    for (auto& c : level) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!r.id.empty()) return level + "|" + r.id;
    char spot[96];
    std::snprintf(spot, sizeof(spot), "|%s@%.1f,%.1f,%.1f", r.kind.c_str(), static_cast<double>(r.position[0]), static_cast<double>(r.position[1]), static_cast<double>(r.position[2]));
    return level + spot;
}
// Is this point there in this playthrough? chance in percent, by the seed.
inline bool extraPointActive(uint32_t seed, const ExtraAreaRule& area) {
    if (area.rule.chance >= 100) return true;
    return extraHash(seed, extraPointIdentity(area), 0x41435456u) % 100 < area.rule.chance;
}
// The kind of one enemy of a random point: the firing's number and the copy make each
// enemy its own draw, the seed makes the whole run repeatable.
inline std::string extraPickKind(uint32_t seed, const std::string& identity, uint32_t firing, uint32_t copy, const std::vector<std::string>& kinds) {
    if (kinds.empty()) return std::string();
    return kinds[extraHash(seed, identity, firing * 0x9E3779B9u + 0x5049434Bu, copy) % kinds.size()];
}
// How many enemies one firing makes: count, times the MoreEnemies total for multiply=1, at most 16.
inline unsigned extraCopies(unsigned count, bool multiply, unsigned familyTotal) {
    unsigned n = count ? count : 1;
    if (multiply && familyTotal > 1) n *= familyTotal;
    return n > kExtraCopiesMax ? kExtraCopiesMax : n;
}

// The kinds of every enemy one firing makes, in order: count enemies, each drawn from the
// point's pick (or `ordinary` when it has none) for kind random, each multiplied by
// totalFor(kind) with multiply=1; 16 at most. Empty for kind none.
template <class TotalFor>
inline std::vector<std::string> extraFiringKinds(const ExtraSpawnRule& rule, uint32_t seed, const std::string& identity, uint32_t firing,
                                                 const std::vector<std::string>& ordinary, TotalFor totalFor) {
    std::vector<std::string> out;
    if (!rule.spawns()) return out;
    const auto& kinds = rule.pick.empty() ? ordinary : rule.pick;
    const unsigned count = rule.count ? rule.count : 1;
    for (unsigned c = 0; c < count && out.size() < kExtraCopiesMax; ++c) {
        const std::string kind = rule.random() ? extraPickKind(seed, identity, firing, c, kinds) : rule.kind;
        if (kind.empty()) break;
        const unsigned n = rule.multiply ? extraCopies(1, true, totalFor(kind)) : 1;
        for (unsigned k = 0; k < n && out.size() < kExtraCopiesMax; ++k) out.push_back(kind);
    }
    return out;
}

// A level's area points as the chain sees them.
struct ExtraChainState {
    ExtraAreaArm arm;
    bool armed = false;     // trigger=armed: activated, now waits for the player
    bool pending = false;   // activated with a delay: fires at dueAt
    uint32_t dueAt = 0;
};
// Activate the named points on `here` (the level being played) at time `now`. A point fires
// at once (or after its delay); an armed point only becomes armed. Every point fires once,
// so a cycle (a activates b activates a) stops after one round. The points to spawn now are
// appended to `spawnNow`, in firing order. `active` says which points are there this run.
inline void extraChainFire(const ExtraAreaRules& points, const std::vector<bool>& active, std::vector<ExtraChainState>& states,
                           size_t start, const std::string& here, uint32_t now, std::vector<size_t>& spawnNow);
inline void extraChainActivate(const ExtraAreaRules& points, const std::vector<bool>& active, std::vector<ExtraChainState>& states,
                               const std::vector<std::string>& ids, size_t from, const std::string& here, uint32_t now,
                               std::vector<size_t>& work) {
    for (const auto& id : ids) {
        for (size_t j = 0; j < points.size() && j < states.size(); ++j) {
            const auto& r = points[j].rule;
            if (j == from || r.id != id || !extraLevelMatches(r.level, here)) continue;
            auto& st = states[j];
            if (st.arm.fired || j >= active.size() || !active[j]) continue;
            if (r.trigger == ExtraTrigger::Armed) { st.armed = true; continue; }
            if (r.delayMs) {
                if (!st.pending) { st.pending = true; st.dueAt = now + r.delayMs; }
                continue;
            }
            work.push_back(j);
        }
    }
}
inline void extraChainFire(const ExtraAreaRules& points, const std::vector<bool>& active, std::vector<ExtraChainState>& states,
                           size_t start, const std::string& here, uint32_t now, std::vector<size_t>& spawnNow) {
    std::vector<size_t> work{start};
    size_t steps = 0;
    const size_t limit = points.size() * 4 + 16;
    while (!work.empty() && steps++ < limit) {
        const size_t i = work.back();
        work.pop_back();
        if (i >= points.size() || i >= states.size() || states[i].arm.fired) continue;
        states[i].arm.fired = true;
        states[i].pending = false;
        if (i >= active.size() || !active[i]) continue;   // not there this run: no enemy, no chain
        const auto& r = points[i].rule;
        if (r.spawns()) spawnNow.push_back(i);
        // activated points go on the stack in reverse, so the first named fires first
        std::vector<size_t> next;
        extraChainActivate(points, active, states, r.activate, i, here, now, next);
        for (auto it = next.rbegin(); it != next.rend(); ++it) work.push_back(*it);
    }
}
// Delayed activations whose time has come.
inline void extraChainDue(const ExtraAreaRules& points, const std::vector<bool>& active, std::vector<ExtraChainState>& states,
                          const std::string& here, uint32_t now, std::vector<size_t>& spawnNow) {
    for (size_t i = 0; i < states.size() && i < points.size(); ++i)
        if (states[i].pending && !states[i].arm.fired && static_cast<int32_t>(now - states[i].dueAt) >= 0)
            extraChainFire(points, active, states, i, here, now, spawnNow);
}
// The player at `inside` of point i's radius: does it fire on proximity now?
inline bool extraProximityDue(const ExtraAreaRule& point, ExtraChainState& st, bool inside) {
    if (point.rule.trigger == ExtraTrigger::Chain) return false;
    if (point.rule.trigger == ExtraTrigger::Armed && !st.armed) {
        // still waiting for its activation; leaving the radius still counts for waitLeave
        if (st.arm.waitLeave && !inside) st.arm.waitLeave = false;
        return false;
    }
    return extraAreaDue(st.arm, inside);
}
}  // namespace ds2
