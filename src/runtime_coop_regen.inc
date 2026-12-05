// Dead Space 2 United by Richard Hafer.
// The Ubermorph's (Hunter's) regrown limbs reach the clients ([Coop] ShareRegeneration).
//
// A Hunter regrows what was cut off in CadaverousRegenerationSM: the regrowth
// animations (PlayLimbAnims 0x00FDA8B0), then Undismember (PC 0x00FEBC70,
// thiscall(sm), plain ret; Xbox 0x84488FC0): the NPC is sm+0x6C, its
// DismemberableHealthComponent sm+0x70 remembers the cut state at +0x240,
// SetDismemberableState(0) (0x00F64290, ret 4) puts every limb back,
// RagdollComponent::RestoreCollisionForDismemberableState(old) (0x00BB2610,
// ret 4; component type byte [0x020916DA]) gives the parts their collision
// again, and CadaverousNPC::UpdateLastDismemberState (0x00FEBC10, thiscall(npc))
// copies the state. The cuts reach a client's ghost through the damage events,
// the regrowth has no event at all: 25.09., the clients' Hunter stayed cut.
// The host (who owns the NPC) now reports each Undismember, and a client runs
// the same three steps on its ghost of that NPC.
namespace regen {
bool enabled = false, installed = false;
constexpr uint32_t kUndismemberRva = 0xBEBC70, kSetStateRva = 0xB64290, kRestoreCollisionRva = 0x7B2610, kUpdateLastRva = 0xBEBC10;
constexpr uint32_t kComponentLookupRva = 0x3CF080, kRagdollTypeRva = 0x1C916DA, kHealthTypeRva = 0x1CA4252;
constexpr uint32_t kSmNpc = 0x6C, kHealthState = 0x240;
constexpr uint32_t kMagic = 0x4E474552;   // 'REGN'
constexpr uint32_t kVersion = 1;
struct Packet { uint32_t magic, version, token, sequence, guid[4], before, reserved[10]; };
static_assert(sizeof(Packet) == 76, "Unexpected regeneration wire layout");
bool Valid(const Packet& p) { return p.magic == kMagic && p.version == kVersion && p.token; }

safetyhook::InlineHook hook;
uint32_t sequence = 0;
struct Outgoing { Packet packet; DWORD at; unsigned sends; };
Outgoing outbox[4]{};
struct Seen { uint32_t token, sequence; };
Seen seen[32]{};
unsigned seenNext = 0;
volatile LONG reported = 0, received = 0, applied = 0, notFound = 0, notGhost = 0, noComponent = 0, faults = 0, lines = 0;

uint32_t Component(uint32_t entity, uint32_t typeRva) {
    unsigned char type = 0;
    if (!entity || !Read(base + typeRva, &type, 1)) return 0;
    __try {
        return reinterpret_cast<uint32_t(__thiscall*)(void*, uint32_t)>(base + kComponentLookupRva)(reinterpret_cast<void*>(entity), type);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void __fastcall OnUndismember(void* sm, void*) {
    uint32_t npc = 0, health = 0, before = 0;
    const auto self = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sm));
    if (enabled && IsHost() && peerTable.Count() && Read(self + kSmNpc, &npc, 4) && npc) {
        health = Component(npc, kHealthTypeRva);
        if (health) Read(health + kHealthState, &before, 4);
    }
    hook.thiscall<void>(sm);
    if (!npc || guidfix::IsGhostEntity(npc)) return;
    Packet p{kMagic, kVersion, peerReadiness.token, ++sequence, {}, before, {}};
    if (!Read(npc + 0x24, p.guid, 16) || !(p.guid[0] | p.guid[1] | p.guid[2] | p.guid[3])) return;
    unsigned slot = 0;
    for (unsigned i = 1; i < std::size(outbox); ++i)
        if (outbox[i].sends >= 3 || static_cast<LONG>(outbox[i].at - outbox[slot].at) < 0) slot = i;
    outbox[slot] = Outgoing{p, GetTickCount(), 0};
    InterlockedIncrement(&reported);
    if (InterlockedIncrement(&lines) <= 40)
        gate::Event("coop_regen %08X-%08X regrew its limbs (cut state %08X): sent to the clients", p.guid[0], p.guid[1], before);
}

// The curse REGENERATION (runtime_coop_regrow.inc): an enemy regrew on the host; its copy on
// every client does the same (reserved[0] = 1).
void ReportRegrowth(uint32_t npc, uint32_t before) {
    if (!network || !IsHost() || !peerTable.Count() || !npc) return;
    Packet p{kMagic, kVersion, peerReadiness.token, ++sequence, {}, before, {}};
    p.reserved[0] = 1;
    if (!Read(npc + 0x24, p.guid, 16) || !(p.guid[0] | p.guid[1] | p.guid[2] | p.guid[3])) return;
    unsigned slot = 0;
    for (unsigned i = 1; i < std::size(outbox); ++i)
        if (outbox[i].sends >= 3 || static_cast<LONG>(outbox[i].at - outbox[slot].at) < 0) slot = i;
    outbox[slot] = Outgoing{p, GetTickCount(), 0};
    InterlockedIncrement(&reported);
}
// Sent at once and again after 100 and 400 ms; a client folds the copies.
void Tick(DWORD now) {
    if (!peerTable.Count()) return;   // (the curse REGENERATION's reports go out without the share hook too)
    static const DWORD kAfter[] = {0, 100, 400};
    for (auto& o : outbox) {
        if (!o.packet.magic || o.sends >= std::size(kAfter) || now - o.at < kAfter[o.sends]) continue;   // empty slot
        SendToPeers(&o.packet, sizeof(o.packet));
        ++o.sends;
    }
}

void Apply(uint32_t npc) {
    const uint32_t health = Component(npc, kHealthTypeRva);
    if (!health) { InterlockedIncrement(&noComponent); return; }
    uint32_t before = 0;
    Read(health + kHealthState, &before, 4);
    reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + kSetStateRva)(reinterpret_cast<void*>(health), 0u);
    if (const uint32_t ragdoll = Component(npc, kRagdollTypeRva))
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + kRestoreCollisionRva)(reinterpret_cast<void*>(ragdoll), before);
    uint32_t vt = 0;
    if (Read(npc, &vt, 4) && vt == base + 0x176EAD8)   // CadaverousNPC's own bookkeeping: the Ubermorph alone
        reinterpret_cast<void(__thiscall*)(void*)>(base + kUpdateLastRva)(reinterpret_cast<void*>(npc));
    InterlockedIncrement(&applied);
    if (InterlockedIncrement(&lines) <= 40)
        gate::Event("coop_regen the host's Hunter %08X regrew: its ghost here has every limb back (was %08X)", npc, before);
}

// Game thread, from the receive loop.
void OnPacket(const Packet& p) {
    // reserved[0] 1: the curse REGENERATION's regrowth (any enemy), taken whether or not the
    // Ubermorph's is shared ([Coop] ShareRegeneration)
    if (IsHost() || !inLevel || (p.reserved[0] != 1 && (!installed || !enabled))) return;
    for (const auto& s : seen) if (s.token == p.token && s.sequence == p.sequence) return;
    seen[seenNext] = Seen{p.token, p.sequence};
    seenNext = (seenNext + 1) % std::size(seen);
    InterlockedIncrement(&received);
    const uint32_t npc = mirror::ObjectByGuid(p.guid);
    if (!npc) { InterlockedIncrement(&notFound); return; }
    if (!guidfix::IsGhostEntity(npc)) { InterlockedIncrement(&notGhost); return; }   // a local copy regrows by its own AI
    __try {
        Apply(npc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
    }
}

// When the Ubermorph regrows (26.11., [Regen] in DS2United.ini). CadaverousNPC::ShouldRegenerate
// is its vtable slot +0x368 (0x00FE6C70, thiscall(npc), bool): parts gone are counted through
// +0x3A0 (one), +0x39C(1/0) and +0x394(1/0) (two pairs); it says yes when three or more are gone,
// when both of a pair are gone, when one is gone and more than RegenerationTimeout (attributes
// +0x1E0, 45 s) passed since the last cut (game time [0x0204D3C4] minus npc +0x920), or, unless
// +0x390 says otherwise, when its target (+0x304) is farther than RegenerationDistance
// (attributes +0x1E4, 100, compared squared: 10 m). Yes starts CadaverousRegenerationSM
// (dormant fall, regenerate: Undismember, the get-up). Mode 0 = the game's rule, 1 = never
// (limbs stay off), 2 = at once (yes whenever a part is gone); DelaySeconds: no regrowth until
// that long after the last cut, whatever the rule says. The host's (it runs the NPC).
struct Rule { int mode = 0; int delay = 0; };
std::atomic<Rule> regenRule{};
safetyhook::InlineHook shouldHook;
volatile LONG asks = 0, refusedNever = 0, refusedDelay = 0, forced = 0, allowed = 0, ruleLines = 0;
constexpr uint32_t kGameTimeRva = 0x1C4D3C4, kLastCut = 0x920;
bool __fastcall OnShouldRegenerate(void* npc, void*) {
    const bool rule = shouldHook.thiscall<bool>(npc);
    const auto settings = regenRule.load(std::memory_order_relaxed);
    if (!settings.mode && !settings.delay) return rule;
    InterlockedIncrement(&asks);
    const uint32_t self = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(npc));
    uint32_t cut = 0;
    const uint32_t health = Component(self, kHealthTypeRva);
    const bool partsGone = health && Read(health + kHealthState, &cut, 4) && cut != 0;
    float now = 0.0f, lastCut = 0.0f;
    const bool timed = Read(base + kGameTimeRva, &now, 4) && Read(self + kLastCut, &lastCut, 4) && std::isfinite(now) && std::isfinite(lastCut);
    const float since = timed ? now - lastCut : 1e9f;
    bool answer = rule;
    const char* why = nullptr;
    if (settings.mode == 1) { if (rule) { answer = false; why = "never ([Regen] Mode=1)"; InterlockedIncrement(&refusedNever); } }
    else if (settings.mode == 2 && partsGone && !rule) { answer = true; why = "at once ([Regen] Mode=2)"; InterlockedIncrement(&forced); }
    if (answer && settings.delay > 0 && since < static_cast<float>(settings.delay)) { answer = false; why = "delayed ([Regen] DelaySeconds)"; InterlockedIncrement(&refusedDelay); }
    if (answer) InterlockedIncrement(&allowed);
    if (why && InterlockedIncrement(&ruleLines) <= 40)
        gate::Event("regen: Ubermorph %08X: the game says %s, cut state %08X, %.1f s since the last cut: %s", self, rule ? "regrow" : "not yet", cut, since, why);
    return answer;
}
void ReadSettings(const std::string& ini) {
    const auto mode = static_cast<int>(GetPrivateProfileIntA("Regen", "Mode", 0, ini.c_str()));
    const auto delay = static_cast<int>(GetPrivateProfileIntA("Regen", "DelaySeconds", 0, ini.c_str()));
    const Rule next{mode >= 0 && mode <= 2 ? mode : 0, std::max(0, delay)};
    const auto previous = regenRule.exchange(next, std::memory_order_relaxed);
    if (next.mode != previous.mode || next.delay != previous.delay)
        gate::Event("regen: Ubermorph mode=%d delay=%d s hook=%d", next.mode, next.delay, shouldHook ? 1 : 0);
}
bool Install(FILE* log, const std::string& ini) {
    // push ebp / mov ebp,esp / and esp,-16 / sub esp,14h / push ebx / push esi / mov esi,ecx / mov eax,[esi+0Ch]
    static const unsigned char kShould[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x14, 0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x0C};
    hook_site::Install(log, "regen CadaverousNPC::ShouldRegenerate", base + 0xBE6C70, kShould, sizeof(kShould),
                       reinterpret_cast<void*>(OnShouldRegenerate), shouldHook);
    ReadSettings(ini);
    enabled = GetPrivateProfileIntA("Coop", "ShareRegeneration", 0, ini.c_str()) != 0;
    if (enabled) {
        // push esi / mov esi,ecx / mov ecx,[esi+6Ch] / test ecx,ecx / je / movzx
        static const unsigned char kSig[] = {0x56, 0x8B, 0xF1, 0x8B, 0x4E, 0x6C, 0x85, 0xC9, 0x74, 0x37, 0x0F, 0xB6};
        installed = hook_site::Install(log, "coop_regen CadaverousRegenerationSM::Undismember", base + kUndismemberRva, kSig, sizeof(kSig),
                                       reinterpret_cast<void*>(OnUndismember), hook);
    }
    std::fprintf(log, "coop_regen share=%d installed=%d (a Hunter's regrown limbs reach the clients' ghosts)\n", enabled ? 1 : 0, installed ? 1 : 0);
    return installed;
}

void WriteDiagnostics(FILE* log) {
    const auto settings = regenRule.load(std::memory_order_relaxed);
    if (!installed && !settings.mode && !settings.delay) return;
    static LONG last = -1;
    const LONG n = reported + received + asks / 30 + refusedNever * 3 + refusedDelay * 5 + forced * 7;
    if (n == last) return;
    last = n;
    if (settings.mode || settings.delay > 0)
        std::fprintf(log, "regen asks=%ld allowed=%ld refused_never=%ld refused_delay=%ld forced=%ld\n", asks, allowed, refusedNever, refusedDelay, forced);
    std::fprintf(log, "coop_regen reported=%ld received=%ld applied=%ld not_found=%ld not_ghost=%ld no_component=%ld faults=%ld\n", reported, received,
                 applied, notFound, notGhost, noComponent, faults);
}
}  // namespace regen
