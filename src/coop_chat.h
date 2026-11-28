// Dead Space 2 United by Richard Hafer.
#pragma once
// Text chat between the players ([Chat] in DS2United.ini): the wire packet, what may be in a line,
// the duplicate filter and the history the overlay shows. Pure logic, no game memory or sockets:
// runtime_coop_chat.inc sends, receives and draws.
// A line goes from its sender to every peer it knows (SendToPeers) and the host passes what a
// partner sent on to the others (RelayToOthers); with a mesh a line can come twice, so each one
// carries its sender's token and a sequence number and is shown once.
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace coop_chat {

constexpr uint32_t kMagic = 0x54414843u;   // 'CHAT'
constexpr uint8_t kVersion = 1;
constexpr size_t kNameBytes = 24, kTextBytes = 120;
#pragma pack(push, 1)
struct Packet {
    uint32_t magic = kMagic;
    uint8_t version = kVersion, flags = 0;
    uint16_t pad = 0;
    uint32_t token = 0;   // the sender's peer token
    uint32_t seq = 0;     // the sender's line number
    char name[kNameBytes]{};
    char text[kTextBytes]{};
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 160, "chat packet size");

// Printable ASCII only (the overlay's font), runs of spaces folded, both ends trimmed.
inline void Clean(const char* in, char* out, size_t size) {
    if (!out || !size) return;
    size_t n = 0;
    bool space = true;   // no leading space
    for (const char* p = in ? in : ""; *p && n + 1 < size; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == ' ' || c == '\t') {
            if (!space) { out[n++] = ' '; space = true; }
            continue;
        }
        if (c < 0x20 || c > 0x7E) continue;
        out[n++] = static_cast<char>(c);
        space = false;
    }
    while (n && out[n - 1] == ' ') --n;
    out[n] = 0;
}
inline bool Valid(const Packet& p) {
    if (p.magic != kMagic || p.version != kVersion || !p.token || !p.seq) return false;
    if (std::memchr(p.name, 0, sizeof(p.name)) == nullptr || std::memchr(p.text, 0, sizeof(p.text)) == nullptr) return false;
    return p.text[0] != 0;
}
inline Packet Make(uint32_t token, uint32_t seq, const char* name, const char* text) {
    Packet p;
    p.token = token;
    p.seq = seq;
    Clean(name, p.name, sizeof(p.name));
    Clean(text, p.text, sizeof(p.text));
    return p;
}

// The lines seen lately, by sender and number: each shown once.
struct Seen {
    static constexpr unsigned kSlots = 64;
    uint32_t token[kSlots]{}, seq[kSlots]{};
    unsigned next = 0;
    bool Check(uint32_t t, uint32_t s) {   // true the first time
        for (unsigned i = 0; i < kSlots; ++i)
            if (token[i] == t && seq[i] == s) return false;
        token[next % kSlots] = t;
        seq[next % kSlots] = s;
        ++next;
        return true;
    }
};

// The last lines, newest last, each with when it came (the overlay fades the old ones).
struct History {
    static constexpr unsigned kLines = 8;
    char line[kLines][kNameBytes + kTextBytes + 4]{};
    uint32_t color[kLines]{};
    uint32_t at[kLines]{};
    unsigned count = 0;
    void Add(const char* name, const char* text, uint32_t argb, uint32_t now) {
        if (count == kLines) {
            for (unsigned i = 1; i < kLines; ++i) {
                std::memcpy(line[i - 1], line[i], sizeof(line[i]));
                color[i - 1] = color[i];
                at[i - 1] = at[i];
            }
            --count;
        }
        std::snprintf(line[count], sizeof(line[count]), "%s: %s", name && name[0] ? name : "?", text ? text : "");
        color[count] = argb;
        at[count] = now ? now : 1;
        ++count;
    }
};

// A name's colour, the same on every machine (from the name's letters): one of eight.
inline uint32_t NameColor(const char* name) {
    static const uint32_t kColors[8] = {0xFF8FEAFFu, 0xFFFFC266u, 0xFF8CFFB4u, 0xFFFF9AC8u, 0xFFB4A8FFu, 0xFFFFE08Au, 0xFF7FD8FFu, 0xFFFFA070u};
    uint32_t h = 2166136261u;
    for (const char* p = name ? name : ""; *p; ++p) h = (h ^ static_cast<unsigned char>(*p)) * 16777619u;
    return kColors[h % 8u];
}

}  // namespace coop_chat
