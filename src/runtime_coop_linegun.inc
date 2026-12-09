// Dead Space 2 United by Richard Hafer.
// 0.1.3.347: the kinesis hit machinery the mine pull reuses (hitmsg's template, superk's CallHit and
// JointOf) is defined further down runtime_coop_buffs.inc; forward declarations so this file, which
// buffs.inc includes at line 57, can call it. Same signatures as the definitions below.
namespace hitmsg { const unsigned char* Template(); }
namespace superk { __declspec(noinline) int CallHit(uint32_t npc, uint32_t component, uint32_t dd); __declspec(noinline) int JointOf(uint32_t entity, uint32_t zone); }
// Line Gun bench Special upgrade (0.1.3.329; runtime_rig_special.inc appends the cell): once it is
// filled in single-player story, glowing dots link each placed Line Gun mine to its nearest other
// mine, so a laid line reads as one laser ([Loadout] LineGunMineLasers).
// The class of a placed mine is read off the Line Gun itself (0.1.3.332): its alt fire keeps the object
// it just fired at gun+0x374. The class is saved to DS2LineGunMine.txt next to DS2United.ini ("v2 <rva>")
// and reused from then on. The global list of placed mines the Detonator reads (base+0x1C976B8,
// 64 slots x 0xC, count at base+0x1C979B8) is a second source when its entries share that class.
// Everything logs with "linegun".
namespace lineLasers {
constexpr uint32_t kLineGunVtableRva = 0x17511B8;   // runtime_coop_bot.inc: the Line Gun's gun class
constexpr uint32_t kMineListRva = 0x1C976B8, kMineCountRva = 0x1C979B8;
constexpr unsigned kMaxMines = 12, kMaxSegs = 12, kMaxDots = 96, kBuildPerTick = 24;
constexpr float kRange = 45.0f;        // metres from Isaac: mines further than this are not linked
constexpr float kLinkRange = 20.0f;    // a mine links to its nearest neighbour only within this

bool enabled = true;
volatile LONG force = 0;   // the TEST tab shows the lasers even without the bench Special filled
uint32_t mineVtableRva = 0;   // the learned class, file-backed; 0 while unknown
std::string kindFile;
LONG logLines = 0;
void Line(const char* format, ...) {
    if (++logLines > 150) return;
    char buffer[320];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("linegun: %s", buffer);
}

// The gun in his hands right now (Player+0xCEC holds a reference; the object is value - 0x10).
bool HoldingLineGun(uint32_t me) {
    uint32_t activeRef = 0, vt = 0;
    if (!me || !Read(me + bot::kActiveItem, &activeRef, 4) || activeRef <= 0x10010) return false;
    return Read(activeRef - 0x10, &vt, 4) && vt == base + kLineGunVtableRva;
}

bool ObjectPos(uint32_t object, float* p) {
    if (!Read(object + 0xC0, p, 12)) return false;
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

// The SimManager's object table (the cyst mine probe's walk: buckets at sim+0x70, the object at node+0x40).
template <typename F> void EachObject(F f) {
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + gate::kRdataLo && vt < base + 0x1880000) f(object, vt);
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}

// --- discovery: which class is a placed Line Gun mine? ---
// 0.1.3.332: read it off the gun. LineGun::ShootAlt (0xDC99D0, the Line Gun vtable's +0x2B4) runs the
// base alt fire and then writes the gun's fuse (+0x448) into the object it just fired, which it holds
// at gun+0x374 (a reference; the object is value - 0x10). So whatever sits at gun+0x374 while Isaac
// holds the Line Gun is a Line Gun mine. 0.1.3.329-331 guessed the class from new objects near Isaac
// after a press and on the Deck settled on 0175D5F0, something that moves, so the dots kept being
// torn down ("the mines moved") and no line showed. Files written by that guess carry no "v2" tag
// and are ignored.
constexpr uint32_t kLineGunFired = 0x374;
DWORD discoverAt = 0;

void RecordKind(uint32_t vt, const char* how) {
    mineVtableRva = vt - static_cast<uint32_t>(base);
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "w") == 0 && f) { std::fprintf(f, "v2 %08X\n", mineVtableRva); std::fclose(f); }
    }
    Line("mine: class %08X recorded (%s); the bench Special fills give the lasers", mineVtableRva, how);
}

void DiscoveryTick(DWORD now) {
    if (!enabled || !inLevel || static_cast<LONG>(now - discoverAt) < 250) return;
    discoverAt = now;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !HoldingLineGun(me)) return;
    uint32_t activeRef = 0, fired = 0, vt = 0;
    if (!Read(me + bot::kActiveItem, &activeRef, 4) || activeRef <= 0x10010) return;
    if (!Read(activeRef - 0x10 + kLineGunFired, &fired, 4) || fired <= 0x10010) return;
    if (!Read(fired - 0x10, &vt, 4) || vt < base + gate::kRdataLo || vt >= base + 0x1880000) return;
    if (vt == base + mineVtableRva) return;
    if (mineVtableRva) Line("mine: class %08X replaces %08X (read from the gun)", vt - static_cast<uint32_t>(base), mineVtableRva);
    RecordKind(vt, "the Line Gun's last alt-fire object");
}
// --- the beams ---
struct Mine { uint32_t object; float x, y, z; };
Mine mines[kMaxMines];
unsigned mineCount = 0;
float segAx[kMaxSegs], segAy[kMaxSegs], segAz[kMaxSegs], segBx[kMaxSegs], segBy[kMaxSegs], segBz[kMaxSegs];
unsigned segCount = 0;
struct Dot { uint32_t handle = 0; };
Dot dots[kMaxDots];
float dotX[kMaxDots], dotY[kMaxDots], dotZ[kMaxDots];
unsigned dotCount = 0, builtIndex = 0;
uint32_t sig = 1;
DWORD refreshAt = 0;
const uint32_t* beamGuid = nullptr;

void CollectMines(uint32_t me) {
    mineCount = 0;
    if (!mineVtableRva) return;
    float ip[3]{};
    const bool haveIsaacPos = ObjectPos(me, ip);
    EachObject([&](uint32_t o, uint32_t vt) {
        if (vt != base + mineVtableRva || mineCount >= kMaxMines) return;
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        const float dx = p[0] - ip[0], dy = p[1] - ip[1], dz = p[2] - ip[2];
        if (haveIsaacPos && std::sqrt(dx * dx + dy * dy + dz * dz) > kRange) return;
        for (unsigned i = 0; i < mineCount; ++i) if (mines[i].object == o) return;
        mines[mineCount++] = Mine{o, p[0], p[1], p[2]};
    });
    // The Detonator's list as a second source once its class is the recorded one.
    uint32_t count = 0;
    if (Read(base + kMineCountRva, &count, 4) && count >= 1 && count <= 64) {
        for (uint32_t i = 0; i < count && mineCount < kMaxMines; ++i) {
            uint32_t ref = 0, vt = 0;
            if (!Read(base + kMineListRva + i * 0xC + 4, &ref, 4) || ref <= 0x10010) continue;
            const uint32_t o = ref - 0x10;
            if (!Read(o, &vt, 4) || vt != base + mineVtableRva) continue;
            float p[3]{};
            if (!ObjectPos(o, p)) continue;
            bool dup = false;
            for (unsigned j = 0; j < mineCount; ++j) if (mines[j].object == o) dup = true;
            if (!dup) mines[mineCount++] = Mine{o, p[0], p[1], p[2]};
        }
    }
}

void ReleaseAll(const char* why) {
    segCount = 0;   // 0.1.3.342: the beams are gone, so the damage pass has nothing left to cut with
    unsigned live = 0;
    for (unsigned i = 0; i < kMaxDots; ++i) {
        if (!dots[i].handle) continue;
        if (turret::HandleLive(&dots[i].handle)) turret::SoftKillRaw(&dots[i].handle);
        dots[i].handle = 0;
        ++live;
    }
    dotCount = builtIndex = 0;
    sig = 1;
    if (live) Line("lasers: released %u dot(s) (%s)", live, why);
}

void PlanBeams() {
    // Each mine to its nearest other mine within kLinkRange; pairs deduped.
    segCount = 0;
    float total = 0.0f;
    for (unsigned i = 0; i < mineCount && segCount < kMaxSegs; ++i) {
        int best = -1; float bestD = kLinkRange * kLinkRange;
        for (unsigned j = 0; j < mineCount; ++j) {
            if (j == i) continue;
            const float dx = mines[j].x - mines[i].x, dy = mines[j].y - mines[i].y, dz = mines[j].z - mines[i].z;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 >= bestD) continue;
            bool done = false;
            for (unsigned s = 0; s < segCount; ++s)
                if ((segAx[s] == mines[i].x && segBx[s] == mines[j].x) || (segAx[s] == mines[j].x && segBx[s] == mines[i].x)) done = true;
            if (done) continue;
            best = int(j); bestD = d2;
        }
        if (best < 0) continue;
        const Mine& a = mines[i]; const Mine& bm = mines[best];
        segAx[segCount] = a.x; segAy[segCount] = a.y; segAz[segCount] = a.z;
        segBx[segCount] = bm.x; segBy[segCount] = bm.y; segBz[segCount] = bm.z;
        total += std::sqrt(bestD);
        ++segCount;
    }
    // Dots along the segments, spaced so the whole set fits in kMaxDots.
    float spacing = 0.7f;
    if (total > 0.0f) { const float s = total / float(kMaxDots); if (s > spacing) spacing = s; }
    dotCount = 0;
    for (unsigned s = 0; s < segCount && dotCount < kMaxDots; ++s) {
        const float dx = segBx[s] - segAx[s], dy = segBy[s] - segAy[s], dz = segBz[s] - segAz[s];
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(len > 0.2f)) continue;
        if (len < spacing * 2.5f) {   // too short for a chain: one dot in the middle
            dotX[dotCount] = segAx[s] + dx * 0.5f; dotY[dotCount] = segAy[s] + dy * 0.5f; dotZ[dotCount] = segAz[s] + dz * 0.5f; ++dotCount;
            continue;
        }
        for (float t = spacing; t < len - spacing * 0.5f && dotCount < kMaxDots; t += spacing) {
            const float f = t / len;
            dotX[dotCount] = segAx[s] + dx * f; dotY[dotCount] = segAy[s] + dy * f; dotZ[dotCount] = segAz[s] + dz * f;
            ++dotCount;
        }
    }
    // Which effect to use: the stasis pickup's glow if it is resident, else its hologram stand-in.
    beamGuid = turret::Resident(gadgets::mineRingGuid) == 1 ? gadgets::mineRingGuid : gadgets::kStasisHologram;
    static const uint32_t* loggedGuid = nullptr;
    if (beamGuid != loggedGuid) {
        loggedGuid = beamGuid;
        Line("lasers: effect %08X-%08X-%08X-%08X, %.1f m spacing over %u link(s)", beamGuid[0], beamGuid[1], beamGuid[2], beamGuid[3], spacing, segCount);
    }
}

// Collect the placed mines (from the gun's last alt-fire object and the Detonator's list), off its
// own 500 ms refresh. Runs whenever the lasers OR the pull are active, so the drag has mines even
// with the lasers off (the user: LineGunMineLasers=0 keeps the pull on). Returns true if one exists.
// 0.1.3.354 build fix: 'pull' is defined ~308 but used here; declare it up front so the pull's own
// globals stay visible (they were moved down with the kinesis machinery in 0.1.3.347).
extern bool pull;
bool RefreshMines(uint32_t me, DWORD now) {
    if (!(enabled || pull) || !(rigSpecial::lineOwned || force) || !inLevel) return false;
    if (static_cast<LONG>(now - refreshAt) < 500) return mineCount > 0;
    refreshAt = now;
    CollectMines(me);
    return mineCount > 0;
}
void RenderTick(DWORD now) {
    const uint32_t me = LocalCampaignPlayer();
    if (!RefreshMines(me, now)) { if (enabled) ReleaseAll("off"); return; }
    if (!enabled) return;   // lasers off: mines are collected for the pull, no beams are built
    if (mineCount < 2) { ReleaseAll(mineVtableRva ? "fewer than two mines" : "the mine class is not known yet"); return; }

    // Re-plan only when the set of mines actually changed.
    uint32_t s = mineCount * 2654435761u;
    for (unsigned i = 0; i < mineCount; ++i) {
        const int q = int(mines[i].x * 8.0f), r = int(mines[i].y * 8.0f), t = int(mines[i].z * 8.0f);
        s ^= uint32_t(q) * 73856093u ^ uint32_t(r) * 19349663u ^ uint32_t(t) * 83492791u;
    }
    if (s != sig) { ReleaseAll("the mines moved"); sig = s; PlanBeams(); }

    // Create the dots, a few per tick so a fresh line cannot hitch.
    unsigned made = 0;
    while (builtIndex < dotCount && made < kBuildPerTick) {
        alignas(16) float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, dotX[builtIndex], dotY[builtIndex], dotZ[builtIndex], 1 };
        uint32_t handle = 0;
        if (!turret::CreateRaw(&handle, beamGuid, m) || !handle)
            turret::CreateRaw(&handle, gadgets::kStasisHologram, m);   // stand-in when the glow is not resident now
        if (handle) { dots[builtIndex].handle = handle; ++made; }
        ++builtIndex;
    }
    if (builtIndex < dotCount && !made) sig = 0;   // nothing could be created: re-plan and re-pick the effect next refresh
}

// --- the damage (0.1.3.342, #11b): the beams cut ---
// Every living enemy of a known kind within laserRadius of any current segment takes laserDamage
// once per damageMs. The hits module's own SetHealth path runs the death, the drops and the door
// counters exactly as it would for a shot; a ghost copy on a machine that does not own the enemy
// is left alone, as the hit reports are. [Loadout] LineGunLaserDamage / LineGunLaserRadius /
// LineGunLaserTickMs; damage 0 turns the cutting off and keeps the show.
float laserDamage = 20.0f;
float laserRadius = 1.0f;
DWORD damageMs = 500;
DWORD damageAt = 0;
volatile LONG damageLines = 0;

// Squared distance from p to the segment a-b.
float SegDist2(float ax, float ay, float az, float bx, float by, float bz, const float* p) {
    const float dx = bx - ax, dy = by - ay, dz = bz - az;
    const float len2 = dx * dx + dy * dy + dz * dz;
    float t = len2 > 0.0f ? ((p[0] - ax) * dx + (p[1] - ay) * dy + (p[2] - az) * dz) / len2 : 0.0f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float cx = ax + dx * t - p[0], cy = ay + dy * t - p[1], cz = az + dz * t - p[2];
    return cx * cx + cy * cy + cz * cz;
}

void DamageTick(DWORD now) {
    if (!(laserDamage > 0.0f) || !segCount || static_cast<LONG>(now - damageAt) < static_cast<LONG>(damageMs)) return;
    damageAt = now;
    const float r2 = laserRadius * laserRadius;
    // One pass over the sim's objects, the crawler riders' walk: each enemy is visited once, so a
    // crossing of several segments still cuts once. Dead enemies and hallucinations drop out; the
    // hits module refuses anything without health anyway.
    EachObject([&](uint32_t o, uint32_t vt) {
        if (bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || IsPlayerOrNecroEntity(o) || phantom::Is(o)) return;
        uint32_t proxy = 0;
        if (Read(o + bot_sense::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) && proxy && !hits::Authoritative(proxy)) return;
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        for (unsigned s = 0; s < segCount; ++s) {
            if (SegDist2(segAx[s], segAy[s], segAz[s], segBx[s], segBy[s], segBz[s], p) > r2) continue;
            hits::ApplyDamage(o, laserDamage);
            if (InterlockedIncrement(&damageLines) <= 20)
                Line("lasers: %08X took %.0f from a beam segment %u", o, laserDamage, s);
            return;
        }
    });
}

// --- the pull (0.1.3.347, the user: "special final linegun node upgrade makes it's mines pull
// enemys toward them"): the mines drag ---
// While the bench Special is filled (rigSpecial::lineOwned, or the TEST tab's force), every living
// enemy within LineGunPullRadius metres of a placed mine takes a kinesis-marked hit every
// LineGunPullMs milliseconds: the hit's direction (+0x70) points at that mine, its push (+0x7C) is
// LineGunPullForce and its amount is LineGunPullDamage (default 0 - it drags, it does not cut).
// The same machinery as Repellant (repel::Strike in runtime_coop_buffs.inc) with the direction
// reversed: the game's own knockback carries the enemy to the mine, the hit reaction with it.
// Ghost copies on machines that do not own the enemy are skipped, as the laser pass skips them.
// [Loadout] LineGunPull (0 = off, the lasers keep running) / LineGunPullRadius / LineGunPullForce /
// LineGunPullMs / LineGunPullDamage.
// 0.1.3.349 (the user: the mines' pull "never did" work): the first game log of 0.1.3.347 answered
// the backlog's open question - a 0-amount hit carries no push (the one hit taken came without a
// drag, the rest the game's gate refused). The drag is the body's own now, the way Repellant's
// throw is (bot::MoveEntity): the scan runs at 20 Hz and moves every living enemy in reach a step
// toward its nearest mine (LineGunPullForce/4 metres per second, stopping 0.45 m short of it).
// The kinesis-marked hit keeps its per-enemy pullMs throttle and rides along as the bonus it
// always was: the game's reaction when its gate takes it, and LineGunPullDamage's cut.
float pullRadius = 6.0f, pullForce = 12.0f, pullDamage = 0.0f;
bool pull = true;
bool vacuumProbe = true;   // 0.1.3.357: [Debug] DecompressionProbe, the vacuum probe below
DWORD pullMs = 400, pullAt = 0;
volatile LONG pullLines = 0;
DWORD dragAt = 0;                 // 0.1.3.349: the drag's own 20 Hz gate
volatile LONG dragLines = 0;
constexpr unsigned kPullDdBytes = 0x100;         // hitmsg::kTemplateBytes, defined further down buffs.inc
constexpr uint32_t kPullInflictor = 0x40000;     // superk's kTkInflictor: the hit reads as kinesis
alignas(16) unsigned char pullDd[kPullDdBytes]{};
struct PullSeen { uint32_t e; DWORD at; };
PullSeen pulled[32]{};
// At most one pull per enemy per pullMs (the table is small and recycles stale slots, as PartTryDue's is).
// 0.1.3.356 (the user: the mine's kinesis "should initially stagger and stay connected with them
// within the radius of the mine's grab range"): the hit lands once, when an enemy is caught - in reach
// after 1.5 s or more out of it - and the kinesis look (tklook) stays on it for as long as it is in reach.
struct Caught { uint32_t e; DWORD seen; };
Caught caught[32]{};
bool FirstCatch(uint32_t e, DWORD now) {
    for (Caught& c : caught) if (c.e == e) { const bool again = now - c.seen > 1500; c.seen = now; return again; }
    Caught* s = nullptr;
    for (Caught& c : caught) if (!c.e || now - c.seen > 1500) { s = &c; break; }
    if (!s) { s = &caught[0]; for (Caught& c : caught) if (c.seen < s->seen) s = &c; }
    *s = Caught{e, now};
    return true;
}
bool PullDue(uint32_t e, DWORD now) {
    for (PullSeen& s : pulled) if (s.e == e) { if (static_cast<LONG>(now - s.at) < static_cast<LONG>(pullMs)) return false; s.at = now; return true; }
    for (PullSeen& s : pulled) if (!s.e || static_cast<LONG>(now - s.at) > 30000) { s = PullSeen{e, now}; return true; }
    return false;
}

void Install(const std::string& ini) {
    enabled = GetPrivateProfileIntA("Loadout", "LineGunMineLasers", 1, ini.c_str()) != 0;
    const size_t slash = ini.find_last_of("\\/");
    kindFile = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2LineGunMine.txt";
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "r") == 0 && f) {
            unsigned v = 0;
            if (std::fscanf(f, "v2 %x", &v) == 1 && v) mineVtableRva = v;   // untagged files are 0.1.3.329-331 guesses
            std::fclose(f);
        }
    }
    // 0.1.3.342: the cutting settings, read whether or not the lasers are on
    {
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", "LineGunLaserDamage", "20", text, sizeof(text), ini.c_str());
        const float d = static_cast<float>(std::atof(text));
        laserDamage = std::isfinite(d) && d > 0.0f ? (d > 500.0f ? 500.0f : d) : 0.0f;
        GetPrivateProfileStringA("Loadout", "LineGunLaserRadius", "1", text, sizeof(text), ini.c_str());
        const float r = static_cast<float>(std::atof(text));
        laserRadius = std::isfinite(r) && r > 0.0f ? (r > 5.0f ? 5.0f : r) : 1.0f;
        const int ms = GetPrivateProfileIntA("Loadout", "LineGunLaserTickMs", 500, ini.c_str());
        damageMs = static_cast<DWORD>(ms < 100 ? 100 : (ms > 5000 ? 5000 : ms));
    }
    // 0.1.3.347: the pull settings, read whether or not the lasers are on
    pull = GetPrivateProfileIntA("Loadout", "LineGunPull", 1, ini.c_str()) != 0;
    vacuumProbe = GetPrivateProfileIntA("Debug", "DecompressionProbe", 1, ini.c_str()) != 0;   // 0.1.3.357
    {
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", "LineGunPullRadius", "6", text, sizeof(text), ini.c_str());
        const float pr = static_cast<float>(std::atof(text));
        pullRadius = std::isfinite(pr) && pr > 0.0f ? (pr > 50.0f ? 50.0f : pr) : 6.0f;
        GetPrivateProfileStringA("Loadout", "LineGunPullForce", "12", text, sizeof(text), ini.c_str());
        const float pf = static_cast<float>(std::atof(text));
        pullForce = std::isfinite(pf) && pf > 0.0f ? (pf > 200.0f ? 200.0f : pf) : 12.0f;
        GetPrivateProfileStringA("Loadout", "LineGunPullDamage", "0", text, sizeof(text), ini.c_str());
        const float pd = static_cast<float>(std::atof(text));
        pullDamage = std::isfinite(pd) && pd >= 0.0f ? (pd > 500.0f ? 500.0f : pd) : 0.0f;
        const int pms = GetPrivateProfileIntA("Loadout", "LineGunPullMs", 400, ini.c_str());
        pullMs = static_cast<DWORD>(pms < 100 ? 100 : (pms > 5000 ? 5000 : pms));
        if (pull) Line("pull: the mines drag within %.1f m at %.1f m/s (force %.0f), the hit every %u ms (damage %.0f)", pullRadius, pullForce * 0.25f, pullForce, pullMs, pullDamage);
    }
    if (!enabled) return;
    Line("lasers: %s (%s)", mineVtableRva ? "the mine class is known" : "watching for the mine class", kindFile.c_str());
    if (laserDamage > 0.0f) Line("lasers: the beams cut %.0f per %u ms within %.1f m of a segment", laserDamage, damageMs, laserRadius);
}

// --- the vacuum probe (0.1.3.357, the user: "make enemies affected by the kinesis mine play their
// 'being blown out into vacuum' animation") ---
// What the exe says (unpacked deadspace2.exe, 09.12.): an enemy's state table goes to
// "decompressionPulled" when flag 0x24 of its flag set (entity+0x298, bit 4 of +0x29C) is raised -
// the same set the game's death raises 0x25 ("dead") in (0x00EB55D5); the setter is 0x00EA52F0,
// thiscall(entity, id). The state's DecompressionReactSM (0x00B9D2E0) drives everything through the
// enemy's DecompressionReactComponent (component type byte 0x0209001A, looked up as 0x007CF080 does)
// and that component is given its pull source - the window's entity, vtable 0x01B43D98, handler
// 0x00BA8C00 - through its own vtable +0x20 before the flag goes up. Raising the flag without a
// source would run that machine on nothing, so nothing is raised yet: the first caught enemy of
// each kind logs its component and the component's vtable slots, which is what the trigger needs
// (what +0x20 reads from the source, so a mine can stand in for the window). Read-only.
// [Debug] DecompressionProbe (on by default; also the campaign probe in runtime_coop_phasing.inc).
constexpr uint32_t kDecompTypeByteRva = 0x1C9001A, kCompMap = 0x44, kCompTable = 0x48, kFlagSet = 0x298;
uint32_t probedKinds[8]{};
unsigned probedCount = 0;
void VacuumProbe(uint32_t enemy, uint32_t vt) {
    if (!vacuumProbe || probedCount >= std::size(probedKinds)) return;
    for (unsigned i = 0; i < probedCount; ++i) if (probedKinds[i] == vt) return;
    probedKinds[probedCount++] = vt;
    const uint32_t kindRva = vt - static_cast<uint32_t>(base);
    uint32_t flags[2]{}, table = 0, map = 0, comp = 0, compVt = 0;
    unsigned char type = 0, index = 0xFF;
    Read(enemy + kFlagSet, flags, 8);
    const bool haveType = Read(base + kDecompTypeByteRva, &type, 1);
    if (haveType && Read(enemy + kCompTable, &table, 4) && table > 0x10000 && Read(enemy + kCompMap, &map, 4) && map > 0x10000 &&
        Read(map + type + 0xC, &index, 1) && index < 0x80)
        Read(table + index * 4u, &comp, 4);
    if (!comp || comp < 0x10000 || !Read(comp, &compVt, 4)) {
        gate::Event("linegun: vacuum probe: enemy %08X (class %08X, flags %08X %08X, decompressing %d): no DecompressionReactComponent (type %u, table %08X, map %08X, index %u)",
             enemy, kindRva, flags[0], flags[1], (flags[1] >> 4) & 1, type, table, map, index);
        return;
    }
    char slots[260];
    size_t used = 0;
    for (uint32_t off = 0x0; off <= 0x60 && used < sizeof(slots) - 16; off += 4) {
        uint32_t fn = 0;
        Read(compVt + off, &fn, 4);
        used += static_cast<size_t>(std::snprintf(slots + used, sizeof(slots) - used, " +%02X=%08X", off, fn));
    }
    uint32_t words[16]{};
    Read(comp, words, sizeof(words));
    char dump[200];
    size_t u2 = 0;
    for (uint32_t w : words) u2 += static_cast<size_t>(std::snprintf(dump + u2, sizeof(dump) - u2, " %08X", w));
    gate::Event("linegun: vacuum probe: enemy %08X (class %08X, flags %08X %08X, decompressing %d) DecompressionReactComponent %08X vtable %08X (type %u, index %u)",
         enemy, kindRva, flags[0], flags[1], (flags[1] >> 4) & 1, comp, compVt, type, index);
    gate::Event("linegun: vacuum probe: component vtable slots:%s", slots);
    gate::Event("linegun: vacuum probe: component words:%s", dump);
}

void PullTick(DWORD now) {
    if (!pull || !(rigSpecial::lineOwned || force) || !inLevel) return;   // 0.1.3.352: the pull no longer needs the lasers on
    // 0.1.3.349: the drag (20 Hz) and the hit (per-enemy, pullMs) run off their own gates now; the
    // hit's PullDue is only consulted on a hit gate so the throttle is not spent on drag scans.
    const bool dragNow = static_cast<LONG>(now - dragAt) >= 50;
    const bool hitNow = static_cast<LONG>(now - pullAt) >= static_cast<LONG>(pullMs);
    if (!dragNow && !hitNow) return;
    if (dragNow) dragAt = now;
    if (hitNow) pullAt = now;
    const uint32_t me = LocalCampaignPlayer();
    if (!me) return;
    if (!RefreshMines(me, now)) return;   // 0.1.3.352: collect the mines for the drag (works with the lasers off)
    const float r2 = pullRadius * pullRadius;
    const float dragSpeed = pullForce * 0.25f;   // m/s: the default 12 drags at 3
    EachObject([&](uint32_t o, uint32_t vt) {
        if (bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || IsPlayerOrNecroEntity(o) || phantom::Is(o)) return;
        uint32_t proxy = 0;
        if (Read(o + bot_sense::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) && proxy && !hits::Authoritative(proxy)) return;
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        int best = -1; float bestD2 = r2;
        for (unsigned i = 0; i < mineCount; ++i) {
            const float dx = mines[i].x - p[0], dy = mines[i].y - p[1], dz = mines[i].z - p[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD2) { bestD2 = d2; best = static_cast<int>(i); }
        }
        if (best < 0) return;
        const uint32_t hc = hits::FindHealthComponent(o);
        float health = 0.0f;
        if (!hc || !Read(hc + hits::kHealthCurrent, &health, 4) || !(health > 0.0f)) return;   // the dead are not dragged
        const Mine& m = mines[best];
        tklook::Touch(o, now);   // 0.1.3.356: the kinesis look stays on whatever is in reach, moving or not
        const bool caughtNow = FirstCatch(o, now);   // every scan: keeps it caught while in reach
        if (caughtNow) VacuumProbe(o, vt);   // 0.1.3.357: read-only, the first of each kind
        // 0.1.3.349: the drag itself - a step toward the mine, stopping 0.45 m short of it
        if (dragNow) {
            const float dist = std::sqrt(bestD2);
            if (dist > 0.5f) {
                float step = dragSpeed * 0.05f;
                const float maxStep = dist - 0.45f;
                if (step > maxStep) step = maxStep;
                if (step > 0.001f) {
                    const float nx = p[0] + (m.x - p[0]) / dist * step;
                    const float ny = p[1] + (m.y - p[1]) / dist * step;
                    const float nz = p[2] + (m.z - p[2]) / dist * step;
                    if (bot::MoveEntity(o, coop_bot::Vec3{nx, ny, nz}, 0.0f) && InterlockedIncrement(&dragLines) <= 12)
                        Line("pull: %08X dragged toward mine %08X (%.1f m, %.1f m/s, the body moved)", o, m.object, dist, dragSpeed);
                }
            }
        }
        if (!caughtNow) return;   // 0.1.3.356: one stagger when caught (was a hit every LineGunPullMs)
        coop_bot::Vec3 at{p[0], p[1], p[2]}, dir = coop_bot::Sub(coop_bot::Vec3{m.x, m.y + 0.3f, m.z}, at);
        const float len = coop_bot::Length(dir);
        if (!(len > 0.05f)) return;
        dir = coop_bot::Scale(dir, 1.0f / len);
        std::memset(pullDd, 0, sizeof(pullDd));
        const unsigned char* tp = hitmsg::Template();
        for (unsigned off : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x90u}) std::memcpy(pullDd + off, tp + off, 4);
        const float where[4] = {at.x, at.y + 1.0f, at.z, 1.0f};
        const float d[3] = {dir.x, dir.y, dir.z};
        const float amount = pullDamage >= 1.0f ? pullDamage : 1.0f;   // 0.1.3.356: at least 1, so the gate takes it and it staggers
        const float forceNow = pullForce;
        const int joint = superk::JointOf(o, 10);
        const uint32_t part = joint >= 0 ? static_cast<uint32_t>(joint) : 0u;
        const uint32_t attacker = me + 0x10;
        std::memcpy(pullDd + 0x40, where, 16);
        std::memcpy(pullDd + 0x50, &amount, 4);
        std::memcpy(pullDd + 0x58, &part, 4);
        std::memcpy(pullDd + 0x70, d, 12);
        std::memcpy(pullDd + 0x7C, &forceNow, 4);
        std::memcpy(pullDd + 0x80, &attacker, 4);
        std::memcpy(pullDd + 0x94, &kPullInflictor, 4);
        const int r = superk::CallHit(o, hc, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pullDd)));
        if (InterlockedIncrement(&pullLines) <= 20)
            Line("pull: %08X dragged toward mine %08X (%.1f m, force %.0f, damage %.0f, hit %s)", o, m.object,
                std::sqrt(bestD2), pullForce, pullDamage, r == 1 ? "taken" : r == 0 ? "refused" : "FAULT");
    });
}

void Tick(DWORD now) {
    DiscoveryTick(now);
    RenderTick(now);
    DamageTick(now);   // 0.1.3.342: the segments planned by RenderTick cut whatever crosses them
    PullTick(now);     // 0.1.3.347: the mines drag whatever stands near them
}
}
