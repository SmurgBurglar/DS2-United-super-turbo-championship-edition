// Dead Space 2 United by Richard Hafer.
// Line Gun bench Special upgrade (0.1.3.329; runtime_rig_special.inc appends the cell): once it is
// filled in single-player story, glowing dots link each placed Line Gun mine to its nearest other
// mine, so a laid line reads as one laser ([Loadout] LineGunMineLasers).
// The class of a placed mine is not known up front. While Isaac holds the Line Gun we watch for new
// SimManager objects that appear within 3 s of an alt-fire press near him and stay put for 1.6 s;
// that class is saved to DS2LineGunMine.txt next to DS2United.ini (the cyst mine probe's way, 0.1.3.240)
// and reused from then on. The global list of placed mines the Detonator reads (base+0x1C976B8,
// 64 slots x 0xC, count at base+0x1C979B8; runtime_coop_bot.inc only ever reads the count) is probed
// too: if its entries share that class it counts as a second source. Everything logs with "linegun".
namespace lineLasers {
constexpr uint32_t kLineGunVtableRva = 0x17511B8;   // runtime_coop_bot.inc: the Line Gun's gun class
constexpr uint32_t kMineListRva = 0x1C976B8, kMineCountRva = 0x1C979B8;
constexpr unsigned kMaxMines = 12, kMaxSegs = 12, kMaxDots = 96, kBuildPerTick = 24;
constexpr float kRange = 45.0f;        // metres from Isaac: mines further than this are not linked
constexpr float kLinkRange = 20.0f;    // a mine links to its nearest neighbour only within this
constexpr float kWatchRadius = 15.0f;  // discovery: new objects this close to Isaac are watched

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

// Isaac's own pad record (his controller index, Player +0x41C; runtime_coop_bot.inc).
uint32_t PadSlot() {
    const uint32_t me = LocalCampaignPlayer();
    uint32_t dm = 0, controller = ~0u;
    if (!me || !Read(me + 0x41C, &controller, 4) || controller >= 16 || !Read(base + bot::kDeviceManagerRva, &dm, 4) || !dm) return 0;
    return dm + bot::kPadBase + controller * bot::kPadSize;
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
constexpr unsigned kMaxWatch = 48, kMaxSeen = 512;
struct Watch { uint32_t object = 0, vt = 0; float x = 0, y = 0, z = 0; DWORD seenAt = 0; };
Watch watch[kMaxWatch];
unsigned watchCount = 0;
uint32_t prevSeen[kMaxSeen];   // the objects at the last scan, to spot new ones
unsigned prevSeenCount = 0;
bool havePrev = false;
DWORD scanAt = 0, listProbeAt = 0, altEdgeAt = 0;
bool prevAlt = false;

void RecordKind(uint32_t vt, const char* how) {
    mineVtableRva = vt - static_cast<uint32_t>(base);
    watchCount = 0; havePrev = false;
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "w") == 0 && f) { std::fprintf(f, "%08X\n", mineVtableRva); std::fclose(f); }
    }
    Line("mine: class %08X recorded (%s); the bench Special fills give the lasers", vt - static_cast<uint32_t>(base), how);
}

void DiscoveryTick(DWORD now) {
    if (mineVtableRva || !enabled) return;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !inLevel) { watchCount = 0; havePrev = false; prevAlt = false; return; }

    // A fresh alt-fire press with the Line Gun in hand starts a window for new objects.
    const uint32_t slot = PadSlot();
    uint16_t b = 0;
    if (slot && Read(slot + 0x10, &b, 2)) {
        const bool alt = (b & bot::kAltFire) != 0;
        if (alt && !prevAlt && HoldingLineGun(me)) altEdgeAt = now;
        prevAlt = alt;
    }

    // The Detonator's list of placed mines: what class are its entries?
    if (now - listProbeAt > 2000) {
        listProbeAt = now;
        uint32_t count = 0;
        if (Read(base + kMineCountRva, &count, 4) && count >= 1 && count <= 64) {
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t ref = 0, vt = 0;
                float p[3]{};
                if (!Read(base + kMineListRva + i * 0xC + 4, &ref, 4) || ref <= 0x10010) continue;
                const uint32_t o = ref - 0x10;
                if (!Read(o, &vt, 4) || vt < base + gate::kRdataLo || vt >= base + 0x1880000) continue;
                static uint32_t seenList[8]{};
                bool known = false;
                for (unsigned s = 0; s < 8; ++s) if (seenList[s] == vt) known = true;
                if (!known && ObjectPos(o, p)) {
                    unsigned j = 0; while (j < 8 && seenList[j]) ++j; if (j < 8) seenList[j] = vt;
                    Line("probe: mine-list slot %u object %08X class %08X at %.1f %.1f %.1f", i, o, vt - static_cast<uint32_t>(base), p[0], p[1], p[2]);
                }
                for (unsigned w = 0; w < watchCount; ++w)
                    if (watch[w].object && watch[w].vt == vt) { RecordKind(vt, "also in the mine list"); return; }
            }
        }
    }

    // Every 750 ms: which objects are new since the last scan?
    if (now - scanAt < 750) return;
    scanAt = now;
    float ip[3]{};
    const bool haveIsaacPos = ObjectPos(me, ip);
    uint32_t cur[kMaxSeen]; unsigned curCount = 0;
    EachObject([&](uint32_t o, uint32_t) { if (curCount < kMaxSeen) cur[curCount++] = o; });
    if (havePrev) {
        EachObject([&](uint32_t o, uint32_t vt) {
            for (unsigned i = 0; i < prevSeenCount; ++i) if (prevSeen[i] == o) return;   // was already there
            float p[3]{};
            if (!ObjectPos(o, p)) return;
            const float dx = p[0] - ip[0], dy = p[1] - ip[1], dz = p[2] - ip[2];
            if (haveIsaacPos && std::sqrt(dx * dx + dy * dy + dz * dz) > kWatchRadius) return;
            for (unsigned w = 0; w < watchCount; ++w) if (watch[w].object == o) return;
            if (watchCount >= kMaxWatch) return;
            Watch& w = watch[watchCount++];
            w.object = o; w.vt = vt; w.x = p[0]; w.y = p[1]; w.z = p[2]; w.seenAt = now;
            Line("scan: new object %08X class %08X at %.1f %.1f %.1f", o, vt - static_cast<uint32_t>(base), p[0], p[1], p[2]);
        });
    }
    prevSeenCount = curCount > kMaxSeen ? kMaxSeen : curCount;
    for (unsigned i = 0; i < prevSeenCount; ++i) prevSeen[i] = cur[i];
    havePrev = true;

    // A watch that is still there, still the same class and has not moved for 1.6 s right after an
    // alt-fire press with the Line Gun in hand is a placed mine.
    for (unsigned w = 0; w < watchCount;) {
        uint32_t vt = 0;
        float p[3]{};
        if (!Read(watch[w].object, &vt, 4) || vt != watch[w].vt || !ObjectPos(watch[w].object, p)) {
            watch[w] = watch[--watchCount];   // gone: drop it (order does not matter)
            continue;
        }
        const float dx = p[0] - watch[w].x, dy = p[1] - watch[w].y, dz = p[2] - watch[w].z;
        if (static_cast<LONG>(now - watch[w].seenAt) >= 1600 && dx * dx + dy * dy + dz * dz < 0.4f * 0.4f &&
            altEdgeAt && static_cast<LONG>(watch[w].seenAt - altEdgeAt) <= 500 && static_cast<LONG>(now - altEdgeAt) <= 6000) {
            RecordKind(vt, "placed after an alt-fire press");
            return;
        }
        ++w;
    }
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

void RenderTick(DWORD now) {
    const uint32_t me = LocalCampaignPlayer();
    if (!enabled || !(rigSpecial::lineOwned || force) || !inLevel || !me) { ReleaseAll("off"); return; }
    if (static_cast<LONG>(now - refreshAt) < 500) return;
    refreshAt = now;

    CollectMines(me);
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

void Install(const std::string& ini) {
    enabled = GetPrivateProfileIntA("Loadout", "LineGunMineLasers", 1, ini.c_str()) != 0;
    const size_t slash = ini.find_last_of("\\/");
    kindFile = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2LineGunMine.txt";
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "r") == 0 && f) {
            unsigned v = 0;
            if (std::fscanf(f, "%x", &v) == 1 && v) mineVtableRva = v;
            std::fclose(f);
        }
    }
    if (!enabled) return;
    Line("lasers: %s (%s)", mineVtableRva ? "the mine class is known" : "watching for the mine class", kindFile.c_str());
}

void Tick(DWORD now) {
    DiscoveryTick(now);
    RenderTick(now);
}
}
