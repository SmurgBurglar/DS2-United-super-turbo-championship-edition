// Dead Space 2 United by Richard Hafer.
#pragma once
// Pure logic of the cutscene fast-forward (runtime_coop_scenespeed.inc, [CutsceneSpeed]):
// which speed the game runs at while the local Isaac is in a scene, and the wire packet
// that keeps every machine in a shared scene at the same speed. No game memory here.
#include <cstdint>

namespace coop_scenespeed {
enum Mode : int { kOff = 0, kHold = 1, kAlways = 2 };
constexpr float kMinFast = 1.25f, kMaxFast = 50.0f, kDefaultFast = 3.0f;   // 0.1.3.406: up to 50 (was 8)
// The wire accepts a little more than the cap, so a later build with a higher cap still talks to this one.
constexpr float kWireMax = 64.0f;
static_assert(kWireMax >= kMaxFast, "the wire must carry every speed the cap allows");
// The game step guard (0.1.3.406): the game step of one frame (real frame ms times the speed) stays
// under MaxStepMs, so a slow frame or a hitch at 30x does not hand the world seconds in one step.
// 0 = no guard; otherwise kMinStepMs .. kMaxStepMs. The ramp: the speed climbs from 1 to its
// target over RampMs real ms (0 = at once); it always drops at once.
constexpr int kMinStepMs = 100, kMaxStepMs = 5000, kDefaultMaxStepMs = 1000, kDefaultRampMs = 300, kMaxRampMs = 3000;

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
    uint8_t cap;             // 0.1.3.406: the highest speed its frame rate allows under its MaxStepMs (EncodeCap); 0 = no limit (and older builds)
};
static_assert(sizeof(Packet) == 28, "Unexpected scene speed wire layout");
inline bool Valid(const Packet& p) {
    return p.magic == kMagic && p.version == kVersion && p.token && p.applied == p.applied && p.applied >= 0.0f && p.applied <= kWireMax;
}

inline float ClampFast(float v) {
    if (!(v == v)) return kDefaultFast;
    if (v < kMinFast) return kMinFast;
    if (v > kMaxFast) return kMaxFast;
    return v;
}
inline int ClampMaxStep(int ms) {
    if (ms <= 0) return 0;
    if (ms < kMinStepMs) return kMinStepMs;
    return ms > kMaxStepMs ? kMaxStepMs : ms;
}
inline int ClampRamp(int ms) { return ms <= 0 ? 0 : (ms > kMaxRampMs ? kMaxRampMs : ms); }
// The highest speed a frame of frameMs real ms may run at under maxStepMs; 0 = no limit.
inline float FrameCap(float frameMs, int maxStepMs) {
    if (maxStepMs <= 0 || !(frameMs > 0.0f)) return 0.0f;
    const float cap = static_cast<float>(maxStepMs) / frameMs;
    return cap < 1.0f ? 1.0f : cap;
}
// A cap on the wire: whole speeds 1..255, 0 = none. Rounded down, so the wire never allows more.
inline uint8_t EncodeCap(float cap) {
    if (!(cap > 0.0f)) return 0;
    if (cap >= 255.0f) return 255;
    return cap < 1.0f ? 1 : static_cast<uint8_t>(cap);
}
inline float DecodeCap(uint8_t cap) { return static_cast<float>(cap); }
// The speed under a cap (0 = none); never below normal speed.
inline float UnderCap(float speed, float cap) {
    if (!(cap > 0.0f) || !(speed > cap)) return speed;
    return cap < 1.0f ? 1.0f : cap;
}
// The next speed on the way to target: up by (target - 1) / rampMs per real ms, down at once.
inline float Ramp(float current, float target, float elapsedMs, int rampMs) {
    if (!(target > current) || rampMs <= 0) return target;
    if (current < 1.0f) current = 1.0f;
    if (!(elapsedMs > 0.0f)) return current;
    const float next = current + (target - 1.0f) * elapsedMs / static_cast<float>(rampMs);
    return next > target ? target : next;
}

// QTEs while fast (0.1.3.453, the user: "make qte's automatically succeed when fast forwarded"):
// a TestInputEvent prompt (+0x58 the presses so far, a float; its attributes' +0x3C the presses
// it needs) passes once it holds one press more than it needs (the same field MarkerPatch's
// AlwaysSucceedQTE raises). The presses to write, or a negative number when nothing is to be
// written (enough already, or a need that is no number of presses).
inline float QtePresses(float count, float need) {
    if (!(need == need) || need < 0.0f || need > 1000.0f) return -1.0f;
    const float enough = need + 1.0f;
    return count == count && count >= enough ? -1.0f : enough;
}
// Whether the scene may keep running fast: a cinematic, or (with AutoQte) a QTE whose prompt this
// machine passes by itself. A QTE with no such prompt (a struggle, a shake-off) plays at normal speed.
inline bool FastKind(bool cinematic, bool qteKind, bool autoQte, bool promptActive) {
    return cinematic || (qteKind && autoQte && promptActive);
}

// A partner as the leader sees him: counted (connected, fresh, a human seat), and what his
// last packet said, if it is fresh.
struct Partner {
    bool counted = false;   // a connected human partner: with AllInScene he has to be in the scene
    bool fresh = false;     // his last packet is recent
    bool inScene = false, followsMe = false, wants = false;
    float cap = 0.0f;       // the highest speed his frame rate allows (DecodeCap), 0 = no limit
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
    // a partner in this scene whose frames are slow holds the scene to what his step guard allows
    for (unsigned i = 0; i < count; ++i)
        if (partners[i].counted && partners[i].fresh && partners[i].inScene && partners[i].followsMe) d.speed = UnderCap(d.speed, partners[i].cap);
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
