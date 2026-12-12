// Dead Space 2 United by Richard Hafer.
// Rivet Gun alt fire: a charged shotgun (0.1.3.334; coop_plugin.cpp includes this after
// runtime_detonator_mines.inc; solo and co-op, this machine's own Isaac only).
//
// The game's alt fire (RivetGun vtable 0x01B78A78 +0x2FC, 0x010C7E40) sets off the rivets
// stuck in the world. It is replaced: while Isaac aims the Rivet Gun and holds alt fire, the
// input filter (OnInputFilter, runtime_coop_cutscene.inc) blanks the alt-fire bit on his own
// pad, so the game never sees it, and times the hold. On release it presses fire for two
// frames: the game plays the primary shot (animation, sound, recoil, one rivet, its ammo).
// Right after that Gun::Shoot (0x00DC7D30, hooked in runtime_detonator_mines.inc, which calls
// AfterShoot) the extra rivets go out through the gun's fire routine 0x00DD46C0
// (thiscall(alt, const Matrix* aim, 0, 1, 0), ret 0x14: what the Rivet Gun's own +0x2F8 does,
// 0x00DDA530, with an aim of our own instead of 0). The aim is the gun's muzzle transform
// (vtable +0x2D8, 0x00DB07E0, thiscall(Matrix* out): rows right, up, forward, position, forward
// already turned to the crosshair) with the whole basis turned by a random angle inside a
// cone around forward. Two pellets go out per rivet spent: the game's own shot is the first
// pellet of the first rivet, and every second extra pellet pays one shot from the clip
// (gun+0x39C, spec+0x310).
//
// Rivets spent: kMinRivets for a tap, one more every kStepMs held, at most kMaxRivets, and never
// more than the clip holds; each rivet is worth kPelletsPerRivet pellets, every pellet at half
// damage. Releasing aim while charging cancels the shot.
namespace rivet_shotgun {
constexpr uint32_t kRivetVtableRva = 0x1778A78, kFireRva = 0x9D46C0, kRivetFireRva = 0x9DA530, kMuzzleRva = 0x9B07E0;
constexpr uint32_t kFireSlot = 0x2F8, kMuzzleSlot = 0x2D8;
constexpr uint32_t kPlayerGun = 0xCEC, kPlayerProxy = 0x68, kProxyFlags = 0x30, kProxyGhost = 2, kPlayerController = 0x41C;
constexpr uint32_t kGunSpec = 0xC, kGunClip = 0x39C, kSpecShotCost = 0x310, kRefToEntity = 0x10;
// spec+0x380: the per-rivet base-damage float the fire routine multiplies into every shot
// (0xDBA370: owner scale (1.0 default) x spec base x gun+0x3F4 + flat bonuses). Halved while
// a burst goes out so every pellet does half; two pellets per rivet keep one rivet's full worth.
// The original goes back when the burst is out or the 500 ms window lapses without a shot.
constexpr uint32_t kSpecDamage = 0x380;
constexpr float kDamageFactor = 0.5f;
constexpr unsigned kMinRivets = 3, kMaxRivets = 5, kPelletsPerRivet = 2;   // 0.1.3.337: max 9 -> 5
constexpr DWORD kStepMs = 500, kPendingMs = 500;   // 0.1.3.337: one more rivet every 0.5 s held (was 150 ms); the pressed shot comes within a few frames
constexpr float kHalfAngleDeg = 6.0f;

bool installed = false;
// Game thread only (input filter and the Gun::Shoot hook).
bool charging = false, cancelled = false;
DWORD chargeStart = 0, pendingUntil = 0;
unsigned pendingRivets = 0, injectFrames = 0;
uint32_t pendingGun = 0, rng = 0x9E3779B9u;
volatile LONG shots = 0, pellets = 0, short_ = 0, cancels = 0, faults = 0, lastCharged = 0, lastHeldMs = 0;

uint32_t Deref(uint32_t ref) { return ref >= 0x10000 + kRefToEntity ? ref - kRefToEntity : 0; }
float Random01() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return static_cast<float>(rng >> 8) * (1.0f / 16777216.0f);
}

// This machine's Isaac holding the Rivet Gun: the gun and his pad's buttons, else 0.
uint32_t OwnRivetGun(uint32_t& slot) {
    slot = 0;
    const uint32_t me = coop::LocalCampaignPlayer();
    uint32_t ref = 0, gun = 0, vtable = 0, proxy = 0, flags = 0, controller = ~0u, dm = 0;
    if (!me || !Read(me + kPlayerGun, &ref, 4) || !(gun = Deref(ref)) || !Read(gun, &vtable, 4) || vtable != base + kRivetVtableRva) return 0;
    if (Read(me + kPlayerProxy, &proxy, 4) && proxy && Read(proxy + kProxyFlags, &flags, 4) && (flags & kProxyGhost)) return 0;
    if (!Read(me + kPlayerController, &controller, 4) || controller >= 16 || !Read(base + coop::bot::kDeviceManagerRva, &dm, 4) || !dm) return 0;
    slot = dm + coop::bot::kPadBase + controller * coop::bot::kPadSize;
    return gun;
}

// Input filter, game thread. It runs several times a frame and, after the first, reads back our
// own write, so the live buttons are read once per frame (detonator_mines::NewPadFrame) and the
// other calls only re-apply that frame's change: alt fire blanked, fire pressed.
// --- half damage for the burst ------------------------------------------------
// spec+0x380 is read when each rivet spawns, so halving it from the moment the charge
// releases until the burst is out covers the game's own shot and every extra pellet.
// Game thread only (PadTick and the Shoot hook both run there). DamageOpen is idempotent:
// it closes any open window first, so re-charging cannot halve an already-halved value.
uint32_t dmgSpec = 0;
float dmgOrig = 0;
bool dmgOpen = false;
volatile LONG halfDamage = 0;

void DamageClose() {
    if (!dmgOpen) return;
    dmgOpen = false;
    WriteBytes(dmgSpec + kSpecDamage, &dmgOrig, 4);
}

void DamageOpen(uint32_t gun) {
    DamageClose();
    uint32_t spec = 0;
    if (!Read(gun + kGunSpec, &spec, 4) || !spec) return;
    float orig = 0;
    if (!Read(spec + kSpecDamage, &orig, 4) || !(orig > 0.0f)) return;
    float half = orig * kDamageFactor;
    if (!WriteBytes(spec + kSpecDamage, &half, 4)) return;
    dmgSpec = spec;
    dmgOrig = orig;
    dmgOpen = true;
    InterlockedIncrement(&halfDamage);
}

void PadTick() {
    if (dmgOpen && static_cast<LONG>(GetTickCount() - pendingUntil) >= 0) DamageClose();   // no shot came: undo
    if (!installed) return;
    static bool blankAlt = false, pressFire = false, prevFire = false;
    static LONG lastFrame = -1;
    static DWORD lastAt = 0;
    // 0.1.3.387: [Loadout] RivetShotgun=0 (the Extra page): alt fire stays the game's own (the rivets go off)
    if (!coop::native_settings::rivetShotgunOn.load(std::memory_order_relaxed)) {
        charging = cancelled = blankAlt = pressFire = prevFire = false;
        injectFrames = 0;
        pendingGun = 0;
        DamageClose();
        return;
    }
    uint32_t slot = 0;
    const uint32_t gun = OwnRivetGun(slot);
    uint16_t b = 0;
    if (!gun || !Read(slot + 0x10, &b, 2)) { charging = cancelled = blankAlt = pressFire = prevFire = false; injectFrames = 0; return; }
    if (detonator_mines::NewPadFrame(lastFrame, lastAt)) {   // the live buttons
        const DWORD now = GetTickCount();
        const bool aim = (b & coop::bot::kAim) != 0, alt = (b & coop::bot::kAltFire) != 0, fire = (b & coop::bot::kFire) != 0;
        if (fire && !prevFire) pendingGun = 0;   // his own primary press: a plain shot, not a charged one
        prevFire = fire;
        blankAlt = false;
        if (alt && (aim || charging || cancelled)) {
            // Held: charge while aiming; aim let go mid-charge cancels (the button stays ours until it is up).
            if (aim && !charging && !cancelled) { charging = true; chargeStart = now; }
            if (!aim && charging) { charging = false; cancelled = true; InterlockedIncrement(&cancels); }
            blankAlt = true;
        } else if (!alt) {
            if (charging && aim) {   // released: the shot
                unsigned r = kMinRivets + static_cast<unsigned>((now - chargeStart) / kStepMs);
                if (r > kMaxRivets) r = kMaxRivets;
                pendingGun = gun;
                pendingRivets = r;
                InterlockedExchange(&lastCharged, LONG(r));
                InterlockedExchange(&lastHeldMs, LONG(now - chargeStart));
                pendingUntil = now + kPendingMs;
                DamageOpen(gun);
                injectFrames = 2;
            }
            charging = cancelled = false;
        }
        pressFire = injectFrames != 0;
        if (injectFrames) --injectFrames;
    }
    uint16_t out = b;
    if (blankAlt) out = static_cast<uint16_t>(out & ~coop::bot::kAltFire);
    if (pressFire) out = static_cast<uint16_t>(out | coop::bot::kFire);
    if (out != b) WriteBytes(slot + 0x10, &out, 2);
}

// SEH and C++ objects do not share a frame, so each engine call lives alone.
__declspec(noinline) bool CallMuzzle(uint32_t gun, float* out) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, float*)>(base + kMuzzleRva)(reinterpret_cast<void*>(gun), out);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) bool CallFire(uint32_t gun, const float* aim) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, int, const float*, int, int, int)>(base + kFireRva)(reinterpret_cast<void*>(gun), 0, aim, 0, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// v turned about the unit axis k by the angle with this cosine and sine (Rodrigues).
void Turn(float* v, const float* k, float c, float s) {
    const float kv = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
    const float x = k[1] * v[2] - k[2] * v[1], y = k[2] * v[0] - k[0] * v[2], z = k[0] * v[1] - k[1] * v[0];
    const float r[3] = {v[0] * c + x * s + k[0] * kv * (1 - c), v[1] * c + y * s + k[1] * kv * (1 - c), v[2] * c + z * s + k[2] * kv * (1 - c)};
    v[0] = r[0]; v[1] = r[1]; v[2] = r[2];
}

// After every Gun::Shoot: the pending Rivet Gun shot gets its extra pellets.
void AfterShoot(uint32_t gun) {
    if (!pendingGun || gun != pendingGun || static_cast<LONG>(GetTickCount() - pendingUntil) >= 0) return;
    const unsigned rivets = pendingRivets;                             // spent, the game's own shot included
    const unsigned extra = rivets ? kPelletsPerRivet * rivets - 1 : 0;  // pellets past the game's own
    pendingGun = 0;
    InterlockedIncrement(&shots);
    struct HalfDamageGuard { ~HalfDamageGuard() { DamageClose(); } } halfGuard;
    alignas(16) float muzzle[16]{};
    if (!extra || !CallMuzzle(gun, muzzle)) return;
    const float* right = muzzle;
    const float* up = muzzle + 4;
    const float* fwd = muzzle + 8;
    uint32_t spec = 0, cost = 1;
    if (Read(gun + kGunSpec, &spec, 4) && spec) Read(spec + kSpecShotCost, &cost, 4);
    if (!cost) cost = 1;
    rng ^= GetTickCount() * 2654435761u;
    const float tanMax = std::tan(kHalfAngleDeg * 3.14159265f / 180.0f);
    for (unsigned i = 0; i < extra; ++i) {
        if (i % kPelletsPerRivet == 1) {   // one pellet of every pair pays for its rivet
            int32_t clip = 0;
            if (!Read(gun + kGunClip, &clip, 4) || clip < static_cast<int32_t>(cost)) { InterlockedIncrement(&short_); break; }
            clip -= static_cast<int32_t>(cost);
            if (!WriteBytes(gun + kGunClip, &clip, 4)) break;
        }
        // A direction inside the cone: an even spread over the disc it cuts at one metre.
        const float rad = tanMax * std::sqrt(Random01()), phi = 6.2831853f * Random01();
        const float a = rad * std::cos(phi), bb = rad * std::sin(phi);
        float d[3] = {fwd[0] + right[0] * a + up[0] * bb, fwd[1] + right[1] * a + up[1] * bb, fwd[2] + right[2] * a + up[2] * bb};
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (!(len > 0.0f)) continue;
        d[0] /= len; d[1] /= len; d[2] /= len;
        // The axis that takes forward onto d, and the angle between them.
        float k[3] = {fwd[1] * d[2] - fwd[2] * d[1], fwd[2] * d[0] - fwd[0] * d[2], fwd[0] * d[1] - fwd[1] * d[0]};
        const float s = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);
        const float c = fwd[0] * d[0] + fwd[1] * d[1] + fwd[2] * d[2];
        alignas(16) float aim[16];
        std::memcpy(aim, muzzle, sizeof(aim));
        if (s > 1e-6f) {
            k[0] /= s; k[1] /= s; k[2] /= s;
            Turn(aim, k, c, s);
            Turn(aim + 4, k, c, s);
            Turn(aim + 8, k, c, s);
        }
        if (CallFire(gun, aim)) InterlockedIncrement(&pellets);
        else { InterlockedIncrement(&faults); break; }
    }
}

void Install(FILE* log) {
    static const unsigned char fireExpected[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x14, 0x01, 0x00, 0x00};
    static const unsigned char muzzleExpected[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00};
    unsigned char actual[16]{};
    uint32_t fireSlot = 0, muzzleSlot = 0;
    const char* why = nullptr;
    if (!Read(base + kFireRva, actual, sizeof(fireExpected)) || std::memcmp(actual, fireExpected, sizeof(fireExpected))) why = "fire routine signature mismatch";
    else if (!Read(base + kMuzzleRva, actual, sizeof(muzzleExpected)) || std::memcmp(actual, muzzleExpected, sizeof(muzzleExpected))) why = "muzzle signature mismatch";
    else if (!Read(base + kRivetVtableRva + kFireSlot, &fireSlot, 4) || fireSlot != base + kRivetFireRva ||
             !Read(base + kRivetVtableRva + kMuzzleSlot, &muzzleSlot, 4) || muzzleSlot != base + kMuzzleRva)
        why = "Rivet Gun vtable is not the expected one";
    else if (!detonator_mines::shootHook) why = "no Gun::Shoot hook (see the detonator_mines lines)";
    if (why) {
        std::fprintf(log, "rivet_shotgun off: %s; alt fire stays the game's\n", why);
        return;
    }
    detonator_mines::afterShoot = AfterShoot;
    coop::rivetShotgunPad = PadTick;
    installed = true;
    std::fprintf(log, "rivet_shotgun on: aimed alt fire spends %u to %u rivets (+1 per %lu ms) as %u pellets per rivet, %.1f degree cone, each pellet at half damage\n",
                 kMinRivets, kMaxRivets, static_cast<unsigned long>(kStepMs), kPelletsPerRivet, kHalfAngleDeg);
}

void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG sum = shots + pellets + short_ + cancels + faults + lastCharged + lastHeldMs;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "rivet_shotgun shots=%ld extra_pellets=%ld clip_short=%ld cancelled=%ld faults=%ld | last charge %ld rivets (%ld pellets) after %ld ms held\n", shots, pellets,
                 short_, cancels, faults, lastCharged, lastCharged * 2, lastHeldMs);
}
}  // namespace rivet_shotgun
