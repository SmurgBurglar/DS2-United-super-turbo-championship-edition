// Dead Space 2 United by Richard Hafer.
// Cutscene fast-forward ([CutsceneSpeed], 13.12., the user: "how can the cutscenes be
// skipped? can they be sped up?" ... "Add a fast-forward").
// - The speed: the game speed float 0x01EC51F0 the trailer camera's slow motion uses
//   (runtime_coop_camtools.inc; read only by the frame timer at 0x0076FA14). Above 1 the
//   frame timer hands every system a longer step, so the whole world, the scene with it,
//   runs faster. It is only raised while the local Isaac is in a cinematic
//   (scenekind::kCinematic: a scripted sequence on a scene camera, no button prompt, no
//   QTE, no aiming part), and back to 1 the moment that stops being true.
// - Co-op: every machine runs its own copy of a shared scene, so all of them must run it
//   at the same speed. Each one sends a 'CSFF' packet while its Isaac is in a scene: whom it
//   follows, whether its player holds fast-forward, and its speed. The leader of the scene
//   speeds it up when anybody in it holds the key (and, with AllInScene, only while every
//   partner follows this scene: a partner elsewhere keeps the leader's world at normal
//   speed); a follower takes the leader's speed.
// - Never written blind: the float is only raised from 1.0, and given up the moment it
//   holds anything else than what was written here (the trailer camera's slow motion wins).
// - Evidence for the next run: every scene that ran fast logs its real time against the
//   game's own clock ("scene speed: ... game ms / real ms"), so a frame timer that caps the
//   step (and so the speed) shows as a lower measured factor.
namespace scenespeed {
using coop_scenespeed::Mode;
Mode mode = coop_scenespeed::kHold;
float fast = coop_scenespeed::kDefaultFast;
int key = VK_SPACE;
coop_camtools::PadBind pad;
std::string padText = "Y";
bool allInScene = true, showNote = true, installed = false, speedOk = false;

constexpr uint32_t kSpeedReadRva = 0x36FA14, kSpeedRva = 0x1AC51F0;
const unsigned char kSpeedReadBytes[] = {0xF3, 0x0F, 0x10, 0x05, 0xF0, 0x51, 0xEC, 0x01};   // movss xmm0,[0x01EC51F0]
constexpr DWORD kSendMs = 100, kFreshMs = 400, kAfterSceneMs = 1000, kPausedMs = 300, kNoteMs = 700, kNoteEveryMs = 400;

// What the partners said last (filed by the token's slot).
struct PartnerState { DWORD at; uint32_t token, sequence, followsToken; float applied; bool inScene, wants, cinematic; };
PartnerState partners[coop_peers::kMaxPeers]{};
std::mutex lock;   // packets arrive on the network poll, the decision is made on the game thread

// The local side.
bool touched = false;     // the float holds our value
float written = 1.0f;     // what we wrote last
float applied = 1.0f;     // the speed this machine runs at now (sent to the partners)
bool localWants = false;
coop_scenespeed::Why blockedWhy = coop_scenespeed::Why::Off;
uint32_t sendSequence = 0;
DWORD lastSendAt = 0, sceneSeenAt = 0, noteAt = 0;
uint32_t lastSim = 0;
DWORD simStillSince = 0;
bool wasPaused = false;
// The scene that ran fast: real ms and game ms while fast, for the log line at its end.
DWORD fastRealFrom = 0;
uint32_t fastSimFrom = 0;
DWORD fastRealMs = 0;
uint32_t fastSimMs = 0;
float fastMax = 1.0f;
bool sceneWasFast = false;
volatile LONG writes = 0, restores = 0, takenBack = 0, sent = 0, received = 0, rejected = 0, fastScenes = 0, blockedLines = 0, held = 0, notNormal = 0, pauseLines = 0;

bool Held() {
    if (mode == coop_scenespeed::kAlways) return true;
    if (mode != coop_scenespeed::kHold) return false;
    if (!necro::GameWindowFocused() || chat::typing) return false;
    if (key > 0 && key <= 255 && (GetAsyncKeyState(key) & 0x8000) != 0) return true;
    if (!pad.buttons) return false;
    coop_camtools::Pad state{};   // the camera tools' XInput reader (runtime_coop_camtools.inc)
    return camtools::ReadPad(state) && coop_camtools::Held(pad, state.buttons);
}
float GameSpeed() {
    float v = 1.0f;
    return Read(base + kSpeedRva, &v, 4) ? v : -1.0f;
}
// The float back to 1 if it still holds our value; someone else's value is left alone.
void Restore(const char* why) {
    if (!touched) return;
    touched = false;
    const float now = GameSpeed();
    if (now == written) {
        const float one = 1.0f;
        if (WriteBytes(base + kSpeedRva, &one, 4)) InterlockedIncrement(&restores);
        gate::Event("scene speed: back to normal (%s)", why);
    } else {
        InterlockedIncrement(&takenBack);
        gate::Event("scene speed: the game speed is %.2f, not our %.2f: left alone (%s)", now, written, why);
    }
    written = 1.0f;
}
void Apply(float want, const char* why) {
    if (!speedOk) return;
    if (want <= 1.0f) { Restore(why); return; }
    const float now = GameSpeed();
    if (!touched) {
        // only from the normal speed: the trailer camera's slow motion (or anything else) keeps its value
        if (now != 1.0f) {
            if (InterlockedIncrement(&notNormal) <= 10) gate::Event("scene speed: the game speed is %.2f, not 1: fast-forward not started", now);
            return;
        }
    } else if (now != written) {
        touched = false;
        InterlockedIncrement(&takenBack);
        gate::Event("scene speed: the game speed became %.2f (we had %.2f): someone else has it now", now, written);
        written = 1.0f;
        return;
    }
    if (touched && now == want) return;
    if (WriteBytes(base + kSpeedRva, &want, 4)) {
        if (!touched) gate::Event("scene speed: x%.2f (%s)", want, why);
        touched = true;
        written = want;
        InterlockedIncrement(&writes);
    }
}

void Send(DWORD now, bool inScene, bool cinematic) {
    coop_scenespeed::Packet p{};
    p.magic = coop_scenespeed::kMagic;
    p.version = coop_scenespeed::kVersion;
    p.token = peerReadiness.token;
    p.sequence = ++sendSequence;
    const unsigned leader = cutscene::leader;
    p.followsToken = cutscene::Following() && leader < coop_peers::kMaxPeers ? peerTable.peers[leader].token : 0;
    p.applied = applied;
    p.inScene = inScene ? 1 : 0;
    p.wants = localWants ? 1 : 0;
    p.cinematic = cinematic ? 1 : 0;
    if (SendToPeers(&p, sizeof(p))) InterlockedIncrement(&sent);
    lastSendAt = now;
}
// Network poll. True when the bytes were ours.
bool OnBytes(const void* data, int size, unsigned slot, DWORD now) {
    if (size != static_cast<int>(sizeof(coop_scenespeed::Packet))) return false;
    coop_scenespeed::Packet p{};
    std::memcpy(&p, data, sizeof(p));
    if (p.magic != coop_scenespeed::kMagic) return false;
    if (!coop_scenespeed::Valid(p) || !KnownPeerToken(p.token)) { InterlockedIncrement(&rejected); return true; }
    const unsigned from = SlotForToken(p.token, slot, static_cast<uint32_t>(now));
    if (from >= coop_peers::kMaxPeers) { InterlockedIncrement(&rejected); return true; }
    std::lock_guard<std::mutex> guard(lock);
    PartnerState& s = partners[from];
    // the clients are meshed and the host relays too: the same packet can come twice
    if (s.token == p.token && s.at && static_cast<int32_t>(p.sequence - s.sequence) <= 0 && now - s.at < 2000) return true;
    s = PartnerState{now ? now : 1, p.token, p.sequence, p.followsToken, p.applied, p.inScene != 0, p.wants != 0, p.cinematic != 0};
    InterlockedIncrement(&received);
    return true;
}

void Note(const char* text) {
    if (!showNote) return;
    overlay::ShowNote(text, kNoteMs);
}

// Game thread, from Poll (after scenekind and the cutscene module).
void Tick(DWORD now) {
    if (!installed) return;
    const bool level = inLevel && LocalCampaignPlayer();
    if (!level) {
        Restore("no level");
        localWants = false;
        applied = 1.0f;
        return;
    }
    const bool inScene = cutscene::running;
    const bool cinematic = scenekind::local == scenekind::kCinematic;
    localWants = inScene && Held();
    if (localWants) InterlockedIncrement(&held);
    if (inScene) sceneSeenAt = now ? now : 1;

    // the game clock: a pause stops it, and a paused game goes back to normal speed
    const uint32_t sim = turret::SimMs();
    if (sim != lastSim) { lastSim = sim; simStillSince = 0; }
    else if (!simStillSince) simStillSince = now ? now : 1;
    const bool paused = sim && simStillSince && now - simStillSince > kPausedMs;
    if (paused != wasPaused) {
        wasPaused = paused;
        if (inScene && InterlockedIncrement(&pauseLines) <= 20)
            gate::Event("scene speed: the game clock %s in a scene (%u ms)", paused ? "stands still (a pause): normal speed" : "runs again", sim);
    }

    // who decides: a follower takes his leader's speed, everybody else decides himself
    coop_scenespeed::Decision d;
    const unsigned leader = cutscene::leader;
    const bool following = cutscene::Following() && leader < coop_peers::kMaxPeers;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (following) {
            const PartnerState& l = partners[leader];
            const bool fresh = l.at && l.token == peerTable.peers[leader].token && TicksSince(now, l.at) <= netclock::Window(kFreshMs, 1000);
            d = coop_scenespeed::Follow(mode, cinematic, fresh, l.applied);
        } else {
            coop_scenespeed::Partner view[coop_peers::kMaxPeers]{};
            for (unsigned s = 0; s < coop_peers::kMaxPeers; ++s) {
                const auto& peer = peerTable.peers[s];
                if (!peer.used || !peer.token || now - peer.lastSeen > 10000) continue;
                view[s].counted = true;
                const PartnerState& ps = partners[s];
                view[s].fresh = ps.at && ps.token == peer.token && TicksSince(now, ps.at) <= netclock::Window(kFreshMs, 1000);
                view[s].inScene = ps.inScene;
                view[s].followsMe = ps.followsToken && ps.followsToken == peerReadiness.token;
                view[s].wants = ps.wants;
            }
            d = coop_scenespeed::Lead(mode, inScene, cinematic, localWants, view, coop_peers::kMaxPeers, fast, allInScene);
        }
    }
    float want = d.speed;
    if (paused) want = 1.0f;

    // a wish that is held back says why, once per reason and scene
    const bool blocked = localWants && want <= 1.0f && !paused &&
        (d.why == coop_scenespeed::Why::PartnerOutside || d.why == coop_scenespeed::Why::PartnerSilent || d.why == coop_scenespeed::Why::LeaderSilent);
    if (blocked && d.why != blockedWhy) {
        blockedWhy = d.why;
        if (InterlockedIncrement(&blockedLines) <= 40) {
            if (d.partner < coop_peers::kMaxPeers)
                gate::Event("scene speed: held at normal speed: %s (partner %u: in scene %d, follows us %d)", coop_scenespeed::WhyName(d.why), d.partner,
                            partners[d.partner].inScene ? 1 : 0, partners[d.partner].followsToken == peerReadiness.token ? 1 : 0);
            else
                gate::Event("scene speed: held at normal speed: %s", coop_scenespeed::WhyName(d.why));
        }
    }
    if (blocked && d.why == coop_scenespeed::Why::PartnerOutside) Note("FAST FORWARD: A PARTNER IS NOT IN THIS SCENE");
    if (!inScene) blockedWhy = coop_scenespeed::Why::Off;

    const bool camtoolsBusy = camtools::speedTouched;
    if (camtoolsBusy) {
        if (touched) { touched = false; written = 1.0f; InterlockedIncrement(&takenBack); gate::Event("scene speed: the trailer camera's slow motion has the game speed"); }
        want = 1.0f;
    } else {
        Apply(want, paused ? "the game is paused" : coop_scenespeed::WhyName(d.why));
    }
    applied = touched ? written : 1.0f;

    // the measurement of a scene that ran fast
    if (applied > 1.0f) {
        if (!fastRealFrom) { fastRealFrom = now ? now : 1; fastSimFrom = sim; }
        if (applied > fastMax) fastMax = applied;
        sceneWasFast = true;
        if (showNote && now - noteAt >= kNoteEveryMs) {
            noteAt = now;
            char text[48];
            std::snprintf(text, sizeof(text), "FAST FORWARD x%.3g", applied);
            Note(text);
        }
    } else if (fastRealFrom) {
        fastRealMs += now - fastRealFrom;
        fastSimMs += sim - fastSimFrom;
        fastRealFrom = 0;
    }
    if (!inScene && sceneWasFast && now - sceneSeenAt > kAfterSceneMs) {
        InterlockedIncrement(&fastScenes);
        gate::Event("scene speed: the scene ran fast for %lu real ms = %lu game ms (x%.2f measured, up to x%.2f asked)", static_cast<unsigned long>(fastRealMs),
                    static_cast<unsigned long>(fastSimMs), fastRealMs ? static_cast<double>(fastSimMs) / fastRealMs : 0.0, fastMax);
        sceneWasFast = false;
        fastRealMs = 0; fastSimMs = 0; fastMax = 1.0f;
    }

    // the partners hear it while a scene runs here and for a moment after
    if (peerTable.Count() && mode != coop_scenespeed::kOff && (inScene || now - sceneSeenAt < kAfterSceneMs) && now - lastSendAt >= kSendMs)
        Send(now, inScene, cinematic);
}

void ReadSettings(const std::string& ini) {
    const char* f = ini.c_str();
    int m = GetPrivateProfileIntA("CutsceneSpeed", "Mode", 1, f);
    if (m < 0 || m > 2) m = 1;
    mode = static_cast<Mode>(m);
    char text[48]{};
    GetPrivateProfileStringA("CutsceneSpeed", "Speed", "3", text, sizeof(text), f);
    fast = coop_scenespeed::ClampFast(static_cast<float>(std::atof(text)));
    key = GetPrivateProfileIntA("CutsceneSpeed", "Key", VK_SPACE, f);
    if (key < 0 || key > 255) key = 0;
    GetPrivateProfileStringA("CutsceneSpeed", "Pad", "Y", text, sizeof(text), f);
    if (!coop_camtools::ParseBind(text, pad)) { coop_camtools::ParseBind("Y", pad); padText = "Y (the ini's value is no button name)"; }
    else padText = text;
    allInScene = GetPrivateProfileIntA("CutsceneSpeed", "AllInScene", 1, f) != 0;
    showNote = GetPrivateProfileIntA("CutsceneSpeed", "ShowNote", 1, f) != 0;
    if (mode == coop_scenespeed::kOff) Restore("[CutsceneSpeed] Mode=0");
}
void Install(FILE* log, const std::string& ini) {
    ReadSettings(ini);
    unsigned char seen[sizeof(kSpeedReadBytes)]{};
    speedOk = Read(base + kSpeedReadRva, seen, sizeof(seen)) && std::memcmp(seen, kSpeedReadBytes, sizeof(kSpeedReadBytes)) == 0;
    installed = true;
    std::fprintf(log, "scene speed: mode %d (0 off, 1 hold, 2 every cinematic), x%.2f, key %d, pad %s, all in scene %d, note %d; speed float %s\n",
                 static_cast<int>(mode), fast, key, padText.c_str(), allInScene ? 1 : 0, showNote ? 1 : 0,
                 speedOk ? "ok" : "MISMATCH (no fast-forward: the frame timer is not where it was)");
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    std::fprintf(log, "scene_speed mode=%d x%.2f applied=%.2f touched=%d writes=%ld restores=%ld taken_back=%ld fast_scenes=%ld sent=%ld received=%ld rejected=%ld held_polls=%ld\n",
                 static_cast<int>(mode), fast, applied, touched ? 1 : 0, InterlockedCompareExchange(&writes, 0, 0), InterlockedCompareExchange(&restores, 0, 0),
                 InterlockedCompareExchange(&takenBack, 0, 0), InterlockedCompareExchange(&fastScenes, 0, 0), InterlockedCompareExchange(&sent, 0, 0),
                 InterlockedCompareExchange(&received, 0, 0), InterlockedCompareExchange(&rejected, 0, 0), InterlockedCompareExchange(&held, 0, 0));
}
}  // namespace scenespeed
