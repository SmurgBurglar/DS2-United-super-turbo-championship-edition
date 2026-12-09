// Dead Space 2 United by Richard Hafer.
#pragma once
// The scoreboard on the RIG menu's mission (objectives) page: every player's tracked stats.
// Pure logic, no game memory: the packet each machine sends with its player's run (kills by way,
// chain reactions, accuracy, health lost), the board of everyone's latest packet, and the texts
// the page shows (a row per player on the left: the name and kills; the selected player's stats
// in the detail panel on the right). runtime_coop_missionboard.inc puts them on the page.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "coop_killstats.h"

namespace coop_scoreboard {

constexpr uint32_t kMagic = 0x524F4353u;   // 'SCOR'
constexpr uint8_t kVersion = 1;
#pragma pack(push, 1)
struct Packet {
    uint32_t magic = kMagic;
    uint8_t version = kVersion, pad[3]{};
    uint32_t token = 0;      // the sender's peer token
    uint32_t sequence = 0;   // counts up with every packet the sender makes
    char name[24]{};
    uint16_t wave = 0;       // the Survival wave running (0: none)
    uint16_t waveKills = 0;  // kills in that wave
    uint16_t total = 0, melee = 0, kinesis = 0, other = 0;
    uint16_t gun[coop_killstats::kGuns]{};
    uint16_t chain = 0, longestChain = 0;
    uint32_t shots = 0, hits = 0;
    float damage = 0.0f;     // health lost in the run
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 92, "scoreboard packet size");

inline uint16_t Clamp16(unsigned v) { return static_cast<uint16_t>(v > 65535u ? 65535u : v); }

inline Packet Make(uint32_t token, uint32_t sequence, const char* name, const coop_killstats::Tally& run, unsigned wave, unsigned waveKills,
                   unsigned shots, unsigned hits, float damage) {
    Packet p;
    p.token = token;
    p.sequence = sequence;
    std::snprintf(p.name, sizeof(p.name), "%s", name && name[0] ? name : "?");
    p.wave = Clamp16(wave);
    p.waveKills = Clamp16(waveKills);
    p.total = Clamp16(run.total);
    p.melee = Clamp16(run.melee);
    p.kinesis = Clamp16(run.kinesis);
    p.other = Clamp16(run.other);
    for (int i = 0; i < coop_killstats::kGuns; ++i) p.gun[i] = Clamp16(run.gun[i]);
    p.chain = Clamp16(run.chain);
    p.longestChain = Clamp16(run.longestChain);
    p.shots = shots;
    p.hits = hits > shots ? shots : hits;
    p.damage = damage >= 0.0f && damage < 1e7f ? damage : 0.0f;
    return p;
}

inline bool Valid(const Packet& p) {
    return p.magic == kMagic && p.version == kVersion && p.token && std::memchr(p.name, 0, sizeof(p.name)) && p.name[0] && p.damage == p.damage &&
           p.damage >= 0.0f && p.damage < 1e7f && p.hits <= p.shots;
}

// Everyone's latest packet, by token. A sequence lower than the one kept is an old packet (the
// host relays, so one can arrive twice or late) unless the sender started over (much lower).
struct Board {
    static constexpr int kMax = 8;
    struct Entry { Packet p; uint32_t at; };
    Entry e[kMax]{};
    int n = 0;
    bool Put(const Packet& p, uint32_t now) {
        for (int i = 0; i < n; ++i) {
            if (e[i].p.token != p.token) continue;
            const bool older = p.sequence < e[i].p.sequence && e[i].p.sequence - p.sequence < 1000u;
            if (older) return false;
            e[i] = Entry{p, now};
            return true;
        }
        int at = n < kMax ? n++ : -1;
        if (at < 0) {   // full: the one heard from longest ago goes
            at = 0;
            for (int i = 1; i < n; ++i) if (now - e[i].at > now - e[at].at) at = i;
        }
        e[at] = Entry{p, now};
        return true;
    }
    void Forget(uint32_t token) {
        for (int i = 0; i < n; ++i)
            if (e[i].p.token == token) { e[i] = e[--n]; return; }
    }
};

// Most kills first; equal kills: the local player first, then by name.
inline bool Before(const Packet& a, bool aLocal, const Packet& b, bool bLocal) {
    if (a.total != b.total) return a.total > b.total;
    if (aLocal != bLocal) return aLocal;
    return std::strcmp(a.name, b.name) < 0;
}

// The row on the left: "NAME  123".
inline void Row(const Packet& p, char* out, size_t size) {
    if (!out || !size) return;
    std::snprintf(out, size, "%s  %u", p.name, static_cast<unsigned>(p.total));
}

// The detail panel on the right, one stat per line.
inline void Detail(const Packet& p, char* out, size_t size) {
    if (!out || !size) return;
    out[0] = 0;
    size_t used = 0;
    auto add = [&](const char* format, auto... args) {
        if (used + 1 >= size) return;
        const int wrote = std::snprintf(out + used, size - used, format, args...);
        if (wrote > 0) used += static_cast<size_t>(wrote) < size - used ? static_cast<size_t>(wrote) : size - used - 1;
    };
    add("KILLS: %u", static_cast<unsigned>(p.total));
    if (p.wave) add("  (WAVE %u: %u)", static_cast<unsigned>(p.wave), static_cast<unsigned>(p.waveKills));
    // the ways, most first, at most five (the rest summed)
    struct Part { const char* name; unsigned n; };
    Part parts[coop_killstats::kGuns + 3];
    int count = 0;
    for (int i = 0; i < coop_killstats::kGuns; ++i) if (p.gun[i]) parts[count++] = {coop_killstats::GunName(i), p.gun[i]};
    if (p.melee) parts[count++] = {"Melee", p.melee};
    if (p.kinesis) parts[count++] = {"Kinesis", p.kinesis};
    if (p.other) parts[count++] = {"Other", p.other};
    for (int i = 1; i < count; ++i)
        for (int j = i; j > 0 && parts[j].n > parts[j - 1].n; --j) { const Part t = parts[j]; parts[j] = parts[j - 1]; parts[j - 1] = t; }
    unsigned rest = 0;
    for (int i = 0; i < count; ++i) {
        if (i >= 5) { rest += parts[i].n; continue; }
        add("%s%s %u", i ? ", " : "\n", parts[i].name, parts[i].n);
    }
    if (rest) add(", more %u", rest);
    add("\nCHAIN KILLS: %u (BEST %u)", static_cast<unsigned>(p.chain), static_cast<unsigned>(p.longestChain));
    if (p.shots) add("\nACCURACY: %u%% (%u OF %u)", static_cast<unsigned>((static_cast<uint64_t>(p.hits) * 100u + p.shots / 2u) / p.shots), p.hits, p.shots);
    else add("\nACCURACY: -");
    add("\nDAMAGE TAKEN: %u", static_cast<unsigned>(p.damage + 0.5f));
}

}  // namespace coop_scoreboard
