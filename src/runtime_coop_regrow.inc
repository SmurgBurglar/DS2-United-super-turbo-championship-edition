// Dead Space 2 United by Richard Hafer.
// The curse REGENERATION ([Curses] Regeneration, RegenerationPercent, RegenerationLives,
// RegenerationSeconds in DS2Survival.ini, 26.11.): a share of the wave's enemies will not stay
// down. A blow that would kill one of them leaves it 1 health instead (the hit's amount lowered
// before HealthComponent::HandleDamage 0x00F74D60 runs: the death is SetHealth(0) inside it); it
// lies or crawls on what it has left, and after RegenerationSeconds its limbs grow back the way
// the Ubermorph's do on a client (runtime_coop_regen.inc: DismemberableHealthComponent::
// SetDismemberableState(0) 0x00F64290, the ragdoll's collision back 0x00BB2610), the limb zones'
// health (component +0x1F8, ten floats) as it was when first seen, and its health back. It does
// this RegenerationLives times; the blow after that kills it. Which enemies: by GUID and the
// survival seed, as the poison picks (every machine the same); the host (or a solo game) runs it,
// since the host owns the enemies. Not the Ubermorph (its own regrowth), bosses, exploders,
// crawlers, swarms, nests or packs.
namespace regrow {
unsigned percent = 10, lives = 2, seconds = 3, healthPercent = 60;
struct Body {
    uint32_t entity = 0, vtable = 0, component = 0;
    int livesLeft = 0;
    float zones[10]{}, max = 0.0f;
    bool haveZones = false;
    DWORD regrowAt = 0;
};
constexpr unsigned kMax = 48;
Body bodies[kMax];
volatile LONG held = 0, regrown = 0, finalDeaths = 0, faults = 0, lines = 0;
bool Active() {
    return escalation::Share(survival_curses::kRegeneration) > 0 && (!network || IsHost());   // 0.191: its level's share
}
bool Eligible(coop_bot::EnemyKind k) {
    using EK = coop_bot::EnemyKind;
    return k == EK::Slasher || k == EK::Leaper || k == EK::Lurker || k == EK::Puker || k == EK::Stalker || k == EK::Infector || k == EK::Brute ||
           k == EK::DividerCore;
}
// 0.191: each enemy of the curse's level share (the GUID at +0x24 was the same for every enemy of a
// kind: the old pick took whole kinds)
bool Chosen(uint32_t entity) { return escalation::Picked(entity, survival_curses::kRegeneration); }
Body* Find(uint32_t entity, uint32_t vtable, bool make) {
    for (Body& b : bodies)
        if (b.entity == entity && b.vtable == vtable) return &b;
    if (!make) return nullptr;
    for (Body& b : bodies)
        if (!b.entity) return &b;
    return &bodies[entity % kMax];
}
// From bot::OnHealthApply, before the hit lands (game thread).
bool Clamp(uint32_t owner, uint32_t component, float before, float& amount) {
    if (!Active() || !(amount > 0.0f)) return false;
    uint32_t vtable = 0;
    if (!Read(owner, &vtable, 4) || !Eligible(bot_sense::KindOf(vtable)) || !Chosen(owner)) return false;
    Body* b = Find(owner, vtable, false);
    if (!b) {
        b = Find(owner, vtable, true);
        *b = Body{owner, vtable, component, static_cast<int>(lives), {}, 0.0f, false, 0};
        Read(component + hits::kHealthMax, &b->max, 4);
        b->haveZones = Read(component + 0x1F8, b->zones, sizeof(b->zones));   // as it came: whole
    }
    const bool lethal = before - amount < 1.0f;
    if (b->regrowAt) {   // already down and regrowing: it stays at 1 meanwhile
        if (!lethal) return false;
        amount = before > 1.0f ? before - 1.0f : 0.0f;
        return true;
    }
    if (!lethal) return false;
    if (b->livesLeft <= 0) {
        InterlockedIncrement(&finalDeaths);
        if (InterlockedIncrement(&lines) <= 60) gate::Event("regeneration: %08X (kind %d) dies for good", owner, static_cast<int>(bot_sense::KindOf(vtable)));
        return false;
    }
    --b->livesLeft;
    b->regrowAt = GetTickCount() + seconds * 1000u;
    amount = before > 1.0f ? before - 1.0f : 0.0f;
    InterlockedIncrement(&held);
    if (InterlockedIncrement(&lines) <= 60)
        gate::Event("regeneration: %08X (kind %d) would have died; it regrows in %u s (%d more time(s) after this)", owner, static_cast<int>(bot_sense::KindOf(vtable)), seconds,
                    b->livesLeft);
    return true;
}
__declspec(noinline) bool Regrow(Body& b) {
    __try {
        uint32_t before = 0;
        Read(b.component + regen::kHealthState, &before, 4);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + regen::kSetStateRva)(reinterpret_cast<void*>(b.component), 0u);
        if (const uint32_t ragdoll = regen::Component(b.entity, regen::kRagdollTypeRva))
            reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + regen::kRestoreCollisionRva)(reinterpret_cast<void*>(ragdoll), before);
        if (b.haveZones) WriteBytes(b.component + 0x1F8, b.zones, sizeof(b.zones));
        const float health = b.max > 0.0f ? b.max * static_cast<float>(healthPercent) / 100.0f : 0.0f;
        if (health >= 1.0f) WriteBytes(b.component + hits::kHealthCurrent, &health, 4);
        regen::ReportRegrowth(b.entity, before);   // a client's copy regrows too
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
void Tick(DWORD now) {
    const bool on = Active();
    for (Body& b : bodies) {
        if (!b.entity) continue;
        uint32_t vt = 0, owner = 0;
        const bool same = Read(b.entity, &vt, 4) && vt == b.vtable && Read(b.component + hits::kComponentOwner, &owner, 4) && owner == b.entity;
        if (!same || !on) {   // gone (or the curse over: the ones down regrow at once, then it is forgotten)
            if (same && b.regrowAt) Regrow(b);
            b = Body{};
            continue;
        }
        if (b.regrowAt && static_cast<LONG>(now - b.regrowAt) >= 0) {
            b.regrowAt = 0;
            if (Regrow(b)) {
                InterlockedIncrement(&regrown);
                if (InterlockedIncrement(&lines) <= 60) gate::Event("regeneration: %08X regrew its limbs (%d more time(s))", b.entity, b.livesLeft);
            }
        }
    }
}
void Install(FILE* log, const std::string& file) {
    percent = std::min(100u, static_cast<unsigned>(GetPrivateProfileIntA("Curses", "RegenerationPercent", 10, file.c_str())));
    lives = std::min(10u, static_cast<unsigned>(GetPrivateProfileIntA("Curses", "RegenerationLives", 2, file.c_str())));
    seconds = std::min(60u, static_cast<unsigned>(GetPrivateProfileIntA("Curses", "RegenerationSeconds", 3, file.c_str())));
    healthPercent = std::min(100u, std::max(10u, static_cast<unsigned>(GetPrivateProfileIntA("Curses", "RegenerationHealthPercent", 60, file.c_str()))));
    const bool hooked = bot::EnsureHealthApply(log);
    if (hooked) bot::regrowClamp = Clamp;
    std::fprintf(log, "curse REGENERATION: %u%% of the enemies come back %u time(s), regrowing after %u s with %u%% health (%s)\n", percent, lives, seconds, healthPercent,
                 hooked ? "ready" : "HOOK MISSING: off");
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = held + regrown * 3 + finalDeaths * 5 + faults * 7;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "regeneration held=%ld regrown=%ld final_deaths=%ld faults=%ld\n", held, regrown, finalDeaths, faults);
}
}  // namespace regrow
