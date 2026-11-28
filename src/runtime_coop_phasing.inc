// Dead Space 2 United by Richard Hafer.
// Phasing enemies: the curse PHANTOM ([Curses] Phantom, survival_curses.h) and the debug menu's
// cheat "Phasing enemies". The enemies flicker in and out of sight on irregular rhythms of their
// own, a ghostly half-there look (Dead Space 2 has no opacity for a model: the fades it has are
// lights', 25.11.). Only how they look on this machine: every machine phases what it shows.
// How: the entity's own Hide / Show (vtable +0x68 / +0x6C; on the necromorphs 0x00754750 and
// 0x00FED050), a hide counter at entity +0x16D the game shares in balanced pairs, as
// runtime_coop_cutscene.inc hides a partner's body: every hide here is undone by exactly one show,
// and a show goes only to the entity that was hidden (still there, the same vtable).
// The enemies: the simulation's entity buckets, as the debug menu's "Kill all enemies" walks them
// (bosses, exploders and crawlers never), every 150 ms; a dead one is shown and left alone.
// A hurt one is solid for 2 s after the hit (its health went down), and one within 3 m of this
// machine's Isaac stays solid while it is that close (25.11.).
namespace phasing {
constexpr uint32_t kHideSlot = 0x68, kShowSlot = 0x6C, kSimRva = 0x1C1C0A0;
constexpr unsigned kMax = 64;
struct Phased { uint32_t entity, vtable; bool hidden, seen; DWORD nextAt; float health; DWORD calmUntil; uint8_t missed; float alpha; };
// Fading (26.11., [Curses] PhantomFade, default on): instead of the hide/show blink the enemy's
// own alpha (Entity::SetAlpha 0x007D10F0, the float at +0x158; runtime_coop_phasing.inc
// `translucent`) goes down to PhantomFadeLow and back up, smoothly; it stays hittable throughout.
bool fade = true;
float fadeLow = 0.06f, fadePerSecond = 7.0f;
constexpr uint32_t kSetAlphaRva = 0x3D10F0, kAlphaAt = 0x158;
volatile LONG alphaSets = 0, alphaFaults = 0;
bool SetAlpha(uint32_t entity, float a) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, float)>(base + kSetAlphaRva)(reinterpret_cast<void*>(entity), a);
        InterlockedIncrement(&alphaSets);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&alphaFaults);
        return false;
    }
}
constexpr DWORD kCalmAfterHitMs = 2000;
constexpr float kCalmMeters = 3.0f;
unsigned nearPercent = 40;   // [Curses] PhantomNearPercent (buffs::ReadSettings): how strong it stays close to Isaac (0: none)
Phased list[kMax]{};
unsigned count = 0;
bool cheat = false;          // the debug menu's toggle
DWORD scanAt = 0;
uint32_t rng = 0x2545F491u;
volatile LONG hides = 0, shows = 0, dropped = 0, faults = 0, active = 0, lastCount = 0, calmed = 0, rescued = 0;
int Filter(unsigned) { InterlockedIncrement(&faults); return EXCEPTION_EXECUTE_HANDLER; }
uint32_t Next() {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
unsigned Between(unsigned lo, unsigned hi) { return lo + Next() % (hi - lo + 1); }
// Irregular: mostly a short absence, sometimes a long one; the visible spells vary as much.
DWORD HiddenFor() { return (Next() % 7 == 0) ? Between(450, 900) : Between(40, 220); }
DWORD VisibleFor() { return (Next() % 5 == 0) ? Between(500, 1100) : Between(80, 450); }
bool Call(uint32_t entity, uint32_t slot) {
    uint32_t vtable = 0, fn = 0;
    if (!entity || !Read(entity, &vtable, 4) || !Read(vtable + slot, &fn, 4) || fn < base + 0x1000 || fn >= base + gate::kRdataLo) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(void*)>(fn)(reinterpret_cast<void*>(entity));
        return true;
    } __except (Filter(GetExceptionCode())) {
        return false;
    }
}
bool Alive(uint32_t entity) {
    const uint32_t hc = hits::FindHealthComponent(entity);
    float health = 0.0f;
    return hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f;
}
// Shown again if it is still the entity that was hidden.
void Unhide(Phased& p) {
    uint32_t vt = 0;
    if (fade) {   // fading: only the target changes; Solid() puts it back at once where it must
        if (p.hidden) InterlockedIncrement(&shows);
        p.hidden = false;
        return;
    }
    if (p.hidden && Read(p.entity, &vt, 4) && vt == p.vtable && Call(p.entity, kShowSlot)) InterlockedIncrement(&shows);
    p.hidden = false;
}
// Full opacity now (fading): a dropped one, the phasing ending.
void Solid(Phased& p) {
    uint32_t vt = 0;
    if (fade && p.alpha < 1.0f && Read(p.entity, &vt, 4) && vt == p.vtable) SetAlpha(p.entity, 1.0f);
    p.alpha = 1.0f;
}
void ShowAll() {
    for (unsigned i = 0; i < count; ++i) { Unhide(list[i]); Solid(list[i]); }
    count = 0;
}
void Scan(DWORD now) {
    for (unsigned i = 0; i < count; ++i) list[i].seen = false;
    uint32_t sim = 0;
    if (Read(base + kSimRva, &sim, 4) && sim) {
        for (uint32_t b = 0; b < 4096; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0, vtable = 0;
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4)) {
                    const auto kind = bot_sense::KindOf(vtable);
                    // exploders and crawlers never phase (26.11.: an unseen bomb is no fair fight)
                    if (kind != coop_bot::EnemyKind::Unknown && kind != coop_bot::EnemyKind::Boss && kind != coop_bot::EnemyKind::Exploder &&
                        kind != coop_bot::EnemyKind::TubeBeetle && !IsPlayerOrNecroEntity(object) && !phantom::Is(object) &&
                        (cheat || escalation::Picked(object, survival_curses::kPhantom))) {
                        unsigned i = 0;
                        while (i < count && list[i].entity != object) ++i;
                        if (i < count) { list[i].seen = true; list[i].missed = 0; }
                        else if (count < kMax && Alive(object)) list[count++] = Phased{object, vtable, false, true, now + VisibleFor(), -1.0f, 0, 0, 1.0f};
                    }
                }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    }
    // gone from the world (killed and removed, a level change): dropped after 3 scans in a row
    // without it (one scan can miss a live one moving between the buckets). One still hidden is
    // shown first when it is still the entity we hid (26.11.: a hidden enemy dropped while out of
    // sight stayed hidden for good, could not be hit, and the wave never ended; the Show is safe
    // on any count, 0x007D10C0 lowers the hide count only above 0).
    for (unsigned i = 0; i < count;) {
        Phased& p = list[i];
        if (!p.seen && ++p.missed >= 3) {
            if (p.hidden) { Unhide(p); InterlockedIncrement(&rescued); }
            Solid(p);
            InterlockedIncrement(&dropped);
            list[i] = list[--count];
        } else {
            ++i;
        }
    }
}
// Game thread, each tick. `now` is game time (turret::SimMs): it stands still in the pause, and
// so does the phasing (26.11.: it went on in the pause menu).
DWORD lastNow = 0;
void Tick(DWORD now) {
    if (now == lastNow && InterlockedCompareExchange(&active, 0, 0)) return;   // the game stands: nothing changes
    lastNow = now;
    const bool on = cheat || escalation::Share(survival_curses::kPhantom) > 0;   // 0.191: its share (Scan picks them)
    if (!on) {
        if (count) ShowAll();
        InterlockedExchange(&active, 0);
        return;
    }
    if (!InterlockedExchange(&active, 1)) {
        rng ^= now | 1;
        gate::Event("phasing: on (%s)", cheat ? "the debug menu" : "the curse PHANTOM");
    }
    if (now - scanAt >= 150) {
        scanAt = now;
        Scan(now);
        InterlockedExchange(&lastCount, static_cast<LONG>(count));
    }
    // the enemy holding a player of this machine in a grab (Isaac or a bot): always solid
    // (the PairedAttackCoordinator the player holds at +0x2A8: the attacker at +0x88, runtime_coop_bot.inc)
    uint32_t grabbers[1 + kMaxBots]{};
    unsigned grabberCount = 0;
    {
        uint32_t players[1 + kMaxBots]{};
        unsigned playerCount = 0;
        if (const uint32_t me0 = LocalCampaignPlayer()) players[playerCount++] = me0;
        for (unsigned b = 0; b < bot::wantedBots && b < kMaxBots; ++b)
            if (bot::units[b].entity) players[playerCount++] = bot::units[b].entity;
        for (unsigned i = 0; i < playerCount; ++i) {
            uint32_t coord = 0, vtable = 0, attackerRef = 0, defenderRef = 0;
            if (Read(players[i] + bot::kPairedControl, &coord, 4) && coord > 0x10000 && Read(coord, &vtable, 4) && vtable == base + 0x17731D4 &&
                Read(coord + 0x88, &attackerRef, 4) && Read(coord + 0x90, &defenderRef, 4) && defenderRef - 0x10 == players[i] && attackerRef > 0x10010)
                grabbers[grabberCount++] = attackerRef - 0x10;
        }
    }
    turret::V3 me{};
    const uint32_t isaac = LocalCampaignPlayer();
    const bool haveMe = isaac && turret::Pos(isaac, me);
    for (unsigned i = 0; i < count; ++i) {
        Phased& p = list[i];
        // missed by the last scan: maybe gone; only ever shown again, never hidden
        if (p.missed) {
            if (p.hidden) Unhide(p);
            continue;
        }
        // hurt (its health went down: 2 s solid) or close to Isaac (solid while close)
        const uint32_t hc = hits::FindHealthComponent(p.entity);
        float health = -1.0f;
        if (hc && Read(hc + hits::kHealthCurrent, &health, 4) && std::isfinite(health)) {
            if (p.health >= 0.0f && health < p.health) p.calmUntil = now + kCalmAfterHitMs;
            p.health = health;
        }
        bool nearby = false;
        turret::V3 at{};
        if (haveMe && turret::Pos(p.entity, at)) {
            const float dx = at.x - me.x, dy = at.y - me.y, dz = at.z - me.z;
            nearby = dx * dx + dy * dy + dz * dz <= kCalmMeters * kCalmMeters;
        }
        // hit: solid for a moment; close to Isaac: it phases less, shorter gone and longer seen
        // ([Curses] PhantomNearPercent; 0 = solid there too)
        bool grabbing = false;
        for (unsigned g = 0; g < grabberCount && !grabbing; ++g) grabbing = grabbers[g] == p.entity;
        if (grabbing || static_cast<LONG>(p.calmUntil - now) > 0 || (nearby && nearPercent == 0)) {
            if (p.hidden) { Unhide(p); InterlockedIncrement(&calmed); }
            if (static_cast<LONG>(p.nextAt - now) < 300) p.nextAt = now + 300;   // a moment seen once calm again
            continue;
        }
        const bool weaker = nearby && nearPercent < 100;
        // gone too long for this close: back at once (a hide that began farther away)
        if (weaker && p.hidden && static_cast<LONG>(p.nextAt - now) > static_cast<LONG>(220u * nearPercent / 100u + 40u)) p.nextAt = now;
        if (static_cast<LONG>(now - p.nextAt) < 0) continue;
        if (p.hidden) {
            Unhide(p);
            DWORD seen = VisibleFor();
            if (weaker) seen = seen * 100u / (nearPercent ? nearPercent : 1u);   // close: longer seen
            p.nextAt = now + (Alive(p.entity) ? seen : 0x7FFFFFFFu);   // a dead one stays seen
        } else if (Alive(p.entity)) {
            uint32_t vt = 0;
            if (Read(p.entity, &vt, 4) && vt == p.vtable && (fade || Call(p.entity, kHideSlot))) {
                p.hidden = true;
                InterlockedIncrement(&hides);
            }
            DWORD gone = HiddenFor();
            if (weaker) gone = gone * nearPercent / 100u + 20u;   // close: shorter gone
            p.nextAt = now + gone;
        } else {
            p.nextAt = now + 0x7FFFFFFFu;
        }
    }
    // fading: every enemy's alpha a step toward its target (gone: PhantomFadeLow; seen: full)
    if (fade) {
        static DWORD stepAt = 0;
        const DWORD dt = stepAt && now - stepAt < 500 ? now - stepAt : 16;
        stepAt = now;
        const float step = fadePerSecond * static_cast<float>(dt) / 1000.0f;
        for (unsigned i = 0; i < count; ++i) {
            Phased& p = list[i];
            const float target = p.hidden ? fadeLow : 1.0f;
            if (p.alpha == target) continue;
            p.alpha = p.alpha < target ? (p.alpha + step > target ? target : p.alpha + step) : (p.alpha - step < target ? target : p.alpha - step);
            uint32_t vt = 0;
            if (Read(p.entity, &vt, 4) && vt == p.vtable) SetAlpha(p.entity, p.alpha);
        }
    }
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = hides / 50 + dropped * 3 + faults * 7 + active * 11;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "phasing on=%ld (cheat %d, %s) enemies=%ld hides=%ld shows=%ld calmed=%ld (hit or near) dropped=%ld (shown first: %ld) faults=%ld alpha_sets=%ld alpha_faults=%ld\n",
                 active, cheat ? 1 : 0, fade ? "fading" : "blinking", lastCount, hides, shows, calmed, dropped, rescued, faults, alphaSets, alphaFaults);
}
}  // namespace phasing

// Translucent enemies (research probe, [Debug] EnemyAlpha in DS2United.ini, 26.11.): an entity's
// alpha is a float at +0x158 (0..1; +0x15C its fade speed per second, run by the fade step
// 0x007D2700), set through Entity::SetAlpha 0x007D10F0 (thiscall(entity, float), ret 4: clamped,
// stored, flag 0x100 at +0x168 marks it changed). The game uses it for the camera fade (Isaac
// goes see-through when the camera clips him, CameraInteractionComponent 0x00F5AAAB) and the
// delete fade of dead bodies; enemy code copies a body's alpha onto its parts (0x00DB1010,
// 0x00EA352B). With EnemyAlpha 1..99 every living enemy is held at that opacity (in percent)
// on this machine; 0 = off, and the ones touched get their full opacity back.
namespace translucent {
constexpr uint32_t kSetAlphaRva = 0x3D10F0, kAlpha = 0x158;
bool persistProbe = false;   // [Debug] PersistEnemies (below)
int percent = 0;
DWORD scanAt = 0;
uint32_t touched[64]{};
unsigned touchedCount = 0;
volatile LONG sets = 0, faults = 0, lastSeen = 0;
bool SetAlpha(uint32_t entity, float a) { return phasing::SetAlpha(entity, a); }
void Restore() {
    for (unsigned i = 0; i < touchedCount; ++i) {
        uint32_t vt = 0;
        float a = 1.0f;
        if (Read(touched[i], &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && Read(touched[i] + kAlpha, &a, 4) && a < 1.0f) SetAlpha(touched[i], 1.0f);
    }
    touchedCount = 0;
}
void PersistTick(uint32_t object);
void Tick(DWORD now) {
    if (persistProbe && now - scanAt >= 1000 && (percent <= 0 || percent >= 100)) {   // the persist probe alone: its own scan
        scanAt = now;
        uint32_t sim = 0;
        if (Read(base + phasing::kSimRva, &sim, 4) && sim)
            for (uint32_t b = 0; b < 4096; ++b) {
                uint32_t node = 0;
                if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
                for (unsigned guard = 0; node && guard < 64; ++guard) {
                    uint32_t object = 0, vtable = 0;
                    if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4) && bot_sense::KindOf(vtable) != coop_bot::EnemyKind::Unknown &&
                        !IsPlayerOrNecroEntity(object))
                        PersistTick(object);
                    if (!Read(node + 0x34, &node, 4)) break;
                }
            }
    }
    if (percent <= 0 || percent >= 100) { if (touchedCount) Restore(); return; }
    if (now - scanAt < 300) return;
    scanAt = now;
    const float want = static_cast<float>(percent) / 100.0f;
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    LONG seen = 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vtable = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4) && bot_sense::KindOf(vtable) != coop_bot::EnemyKind::Unknown &&
                !IsPlayerOrNecroEntity(object) && phasing::Alive(object)) {
                ++seen;
                PersistTick(object);
                float a = 1.0f;
                if (Read(object + kAlpha, &a, 4) && std::fabs(a - want) > 0.01f && SetAlpha(object, want)) {
                    InterlockedIncrement(&sets);
                    bool known = false;
                    for (unsigned i = 0; i < touchedCount && !known; ++i) known = touched[i] == object;
                    if (!known && touchedCount < 64) touched[touchedCount++] = object;
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    InterlockedExchange(&lastSeen, seen);
}
// Persistence probe ([Debug] PersistEnemies, 26.11.): the game's own CMD_SetPersistent is a bool at
// +0x114 of six NPC attribute templates (registered at 0x01062DF9 and five more; the Ubermorph's
// kind is among them: it follows Isaac from room to room). With the probe on, every living enemy's
// attributes (entity +0xC, shared by its whole kind) get it set, to see whether an enemy that
// leaves its room survives the room unloading. Log: "persist probe".
uint32_t persistDone[32]{};
unsigned persistCount = 0;
volatile LONG persistSets = 0;
void PersistTick(uint32_t object) {
    uint32_t attrs = 0;
    if (!persistProbe || !Read(object + 0xC, &attrs, 4) || attrs < 0x10000) return;
    for (unsigned i = 0; i < persistCount; ++i) if (persistDone[i] == attrs) return;
    unsigned char was = 0;
    const unsigned char on = 1;
    uint32_t vt = 0;
    Read(object, &vt, 4);
    if (Read(attrs + 0x114, &was, 1) && WriteBytes(attrs + 0x114, &on, 1)) {
        InterlockedIncrement(&persistSets);
        gate::Event("persist probe: enemy kind %d (vtable RVA %08X) attributes %08X: Persistent was %u, now 1", static_cast<int>(bot_sense::KindOf(vt)),
                    vt - static_cast<uint32_t>(base), attrs, was);
    }
    if (persistCount < std::size(persistDone)) persistDone[persistCount++] = attrs;
}
// Decompression probe (27.11., for the kinesis mine: the user wants the enemies pulled in with the
// game's own blown-out animation). An enemy's state table goes to "decompressionPulled" on event
// 0x24 (DecompressionReactST: knockback, struggle, survive, death anims; the pull multiplier at +0x10
// of its component's attributes); DecompressionReactSM (id 0x9F5F0C54) is made by 0x00BA8920
// (cdecl(a, b): 0x60 bytes, ctor 0x00B9D2E0). Each one made is logged with its arguments, the
// callers on the stack and its first 0x60 bytes: one real decompression in the campaign shows the
// trigger and where the window (the pull's target) is kept. [Debug] DecompressionProbe, 10 at most.
safetyhook::InlineHook decompHook;
volatile LONG decompLines = 0;
uint32_t __cdecl OnDecompressionSm(uint32_t a, uint32_t b) {
    const uint32_t sm = decompHook.ccall<uint32_t>(a, b);
    if (InterlockedIncrement(&decompLines) > 10) return sm;
    uint32_t frames[24]{};
    const uintptr_t sp = reinterpret_cast<uintptr_t>(&a);
    Read(static_cast<uint32_t>(sp), frames, sizeof(frames));
    char calls[400];
    size_t used = 0;
    for (uint32_t f : frames)
        if (f >= base + 0x1000 && f < base + 0x1300000 && used < sizeof(calls) - 12) used += static_cast<size_t>(std::snprintf(calls + used, sizeof(calls) - used, " %08X", f));
    calls[used] = 0;
    uint32_t words[24]{};
    if (sm) Read(sm, words, sizeof(words));
    char dump[300];
    size_t u2 = 0;
    for (uint32_t w : words) u2 += static_cast<size_t>(std::snprintf(dump + u2, sizeof(dump) - u2, " %08X", w));
    gate::Event("decompression probe: DecompressionReactSM %08X made (a %08X, b %08X); stack:%s | its words:%s", sm, a, b, calls, dump);
    return sm;
}
void Install(FILE* log, const std::string& ini) {
    if (GetPrivateProfileIntA("Debug", "DecompressionProbe", 1, ini.c_str()) != 0) {
        // sub esp,0Ch / lea eax,[esp] / push eax / push 60h
        static const unsigned char kHead[] = {0x83, 0xEC, 0x0C, 0x8D, 0x04, 0x24, 0x50, 0x6A, 0x60};
        hook_site::Install(log, "DecompressionReactSM factory (decompression probe)", base + 0x7A8920, kHead, sizeof(kHead), reinterpret_cast<void*>(OnDecompressionSm),
                           decompHook);
    }
    persistProbe = GetPrivateProfileIntA("Debug", "PersistEnemies", 0, ini.c_str()) != 0;
    if (persistProbe) std::fprintf(log, "persist probe ON ([Debug] PersistEnemies): enemies' Persistent attribute set\n");
    percent = static_cast<int>(GetPrivateProfileIntA("Debug", "EnemyAlpha", 0, ini.c_str()));
    std::fprintf(log, "translucent enemies probe: %s ([Debug] EnemyAlpha)\n", percent > 0 && percent < 100 ? "ON" : "off");
}
void WriteDiagnostics(FILE* log) {
    if (percent <= 0 || percent >= 100) return;
    static LONG last = -1;
    const LONG s = InterlockedCompareExchange(&sets, 0, 0);
    if (s == last) return;
    last = s;
    std::fprintf(log, "translucent enemies: alpha %d%%, alpha sets=%ld faults=%ld enemies_seen=%ld\n", percent, s, faults, lastSeen);
}
}  // namespace translucent
