// Dead Space 2 United by Richard Hafer.
#pragma once
// Pure logic of the cutscene fast-forward (runtime_coop_scenespeed.inc, [CutsceneSpeed]):
// which speed the game runs at while the local Isaac is in a scene, and the wire packet
// that keeps every machine in a shared scene at the same speed. No game memory here.
#include <cstdint>

namespace coop_scenespeed {
enum Mode : int { kOff = 0, kHold = 1, kAlways = 2 };
constexpr float kMinFast = 1.25f, kMaxFast = 8.0f, kDefaultFast = 3.0f;

// Every machine sends one of these while its Isaac is in a scene (and a moment after):
// who it follows, whether its player holds the fast-forward, and the speed it runs at.
constexpr uint32_t kMagic = 0x46465343u;   // 'CSFF'
constexpr uint32_t kVersion = 1;
struct Packet {
    uint32_t magic, version, token, sequence;
    uint32_t followsToken;   // the leader this machine follows in its scene, 0 = none (it leads or is in none)
    float applied;           // the speed this machine runs at now (a leader's speed is the scene's)
    uint8_t inScene;         // its Isaac runs a scripted sequence (cutscene::running)
    uint8_t wants;           // its player holds the key or pad button (or Mode=2)
    uint8_t cinematic;       // its scene kind is a cinematic (no prompt, no aiming part)
    uint8_t spare;
};
static_assert(sizeof(Packet) == 28, "Unexpected scene speed wire layout");
inline bool Valid(const Packet& p) {
    return p.magic == kMagic && p.version == kVersion && p.token && p.applied == p.applied && p.applied >= 0.0f && p.applied <= 64.0f;
}

inline float ClampFast(float v) {
    if (!(v == v)) return kDefaultFast;
    if (v < kMinFast) return kMinFast;
    if (v > kMaxFast) return kMaxFast;
    return v;
}

// A partner as the leader sees him: counted (connected, fresh, a human seat), and what his
// last packet said, if it is fresh.
struct Partner {
    bool counted = false;   // a connected human partner: with AllInScene he has to be in the scene
    bool fresh = false;     // his last packet is recent
    bool inScene = false, followsMe = false, wants = false;
};

enum class Why : uint8_t { Off, NoScene, NotCinematic, NotWanted, PartnerOutside, PartnerSilent, Leader, LeaderSilent, Fast };
inline const char* WhyName(Why w) {
    switch (w) {
        case Why::Off: return "off";
        case Why::NoScene: return "no scene";
        case Why::NotCinematic: return "not a cinematic (a prompt, an aiming part or gameplay)";
        case Why::NotWanted: return "nobody holds fast-forward";
        case Why::PartnerOutside: return "a partner is not in this scene";
        case Why::PartnerSilent: return "a partner sends no scene speed (older build?)";
        case Why::Leader: return "the scene's leader decides";
        case Why::LeaderSilent: return "the scene's leader sends no speed";
        case Why::Fast: return "fast-forward";
    }
    return "?";
}
struct Decision { float speed = 1.0f; Why why = Why::Off; unsigned partner = 0xFFu; };

// The machine that leads its scene (or plays alone): its own wish, or any follower's,
// speeds the scene up; with allInScene every counted partner must follow this scene.
inline Decision Lead(Mode mode, bool inScene, bool cinematic, bool localWants, const Partner* partners, unsigned count, float fast, bool allInScene) {
    Decision d;
    if (mode == kOff) { d.why = Why::Off; return d; }
    if (!inScene) { d.why = Why::NoScene; return d; }
    if (!cinematic) { d.why = Why::NotCinematic; return d; }
    bool wants = localWants;
    for (unsigned i = 0; i < count; ++i)
        if (partners[i].counted && partners[i].fresh && partners[i].inScene && partners[i].followsMe && partners[i].wants) wants = true;
    if (!wants) { d.why = Why::NotWanted; return d; }
    if (allInScene) {
        for (unsigned i = 0; i < count; ++i) {
            if (!partners[i].counted) continue;
            if (!partners[i].fresh) { d.why = Why::PartnerSilent; d.partner = i; return d; }
            if (!partners[i].inScene || !partners[i].followsMe) { d.why = Why::PartnerOutside; d.partner = i; return d; }
        }
    }
    d.speed = ClampFast(fast);
    d.why = Why::Fast;
    return d;
}
// A follower runs at the leader's speed, as long as its own Isaac is in the same kind of
// moment (a prompt or an aiming part on this machine plays at normal speed).
inline Decision Follow(Mode mode, bool cinematic, bool leaderFresh, float leaderApplied) {
    Decision d;
    if (mode == kOff) { d.why = Why::Off; return d; }
    if (!cinematic) { d.why = Why::NotCinematic; return d; }
    if (!leaderFresh) { d.why = Why::LeaderSilent; return d; }
    if (!(leaderApplied > 1.0f)) { d.why = Why::Leader; return d; }
    d.speed = leaderApplied > kMaxFast ? kMaxFast : leaderApplied;
    d.why = Why::Fast;
    return d;
}
}  // namespace coop_scenespeed
