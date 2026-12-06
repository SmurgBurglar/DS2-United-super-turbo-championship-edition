// Dead Space 2 United by Richard Hafer.
// Semiconductors (src/semiconductors.h): 0.5% of the loot an enemy drops comes
// out as a semiconductor that pays credits to whoever collects it, instead of
// going into anybody's inventory: Bronze 1,000, Gold 3,000, Ruby 10,000, Diamond
// 25,000.
//
// How a drop becomes one (nothing here is a new hook address; every game call is
// the one runtime_coop_turret.inc already uses for its turret ammo box):
//   1. runtime_coop_drops.inc's hook at the moment a drop's pickup is placed
//      hands the item's GUID and position to NotePlaced.
//   2. NotePlaced rolls it (basis points, so 0.5% needs no float in the INI) and
//      picks a tier from the disclosed weights 60/27/10/3, and queues the drop.
//      The host also sends it over survnet kind 18, because a drop only exists on
//      the machine that killed the enemy (COOP_WORLD_GAPS: co-op gap 3): every
//      machine puts its own copy on its own floor, the same tier in the same
//      place, so both players can collect their own credits.
//   3. Tick spawns the item with GetGlobalPickupItem, drops it with Item::Drop
//      and makes it unpickable (PickupItem flag bit 0 cleared plus
//      UpdatePickupRegistrationState, and it checks that the item really left the
//      pickup registration). If it is still pickable the item is deleted instead:
//      a semiconductor nobody paid for is better than a free pickup that goes
//      into an inventory.
//   4. Collecting is the mod's own: the local human player standing within
//      PickupRadiusCm of it pays the tier's credits to his own RIG credits and
//      deletes the item. Bots never collect, and the payout happens once per drop
//      id on each machine (survnet sends every packet three times).
//
// UNVERIFIED, on purpose: which of the game's semiconductor templates is Bronze
// and which is Diamond is not known offline (no such table in this repository and
// no game files here). The four tier GUIDs default to the semiconductor templates
// recorded in src/generated_arenas.h and can be set in [Semiconductors], and every
// spawn logs the GUID, its author tag, the item's descriptor and its own currency
// span, so the first DS2United.log that shows a semiconductor settles it.
namespace semis {

using coop_semis::Settings;
using coop_semis::Wire;
using coop_semis::Paid;

bool enabled = false, installed = false;
Settings settings;
Paid paid;             // drop ids this machine has already paid for
Paid spawned;          // drop ids this machine has already put an item down for

Wire queue[16]{};      // drops waiting for an item: the hook only queues
volatile LONG queueHead = 0, queueTail = 0;
SRWLOCK queueLock = SRWLOCK_INIT;
uint32_t dropSeq = 0;
uint64_t rng = 0;

// A semiconductor on this machine's floor, waiting to be collected or taken off.
struct Held {
    uint32_t item = 0, itemVtable = 0;
    uint32_t guid[4]{};
    uint32_t id = 0;
    int tier = -1;
    float at[3]{};
    DWORD placedAt = 0, checkAt = 0;
};
constexpr unsigned kMaxHeld = 8;
constexpr float kPositionTrustMetres = 30.0f;   // an item nobody moved stays where it was dropped
Held held[kMaxHeld]{};

volatile LONG rolls = 0, won = 0, remoteIn = 0, spawns = 0, spawnFaults = 0, unpickableFaults = 0,
             collected = 0, expired = 0, lost = 0, creditFaults = 0, queueOverflow = 0, heldFull = 0, badPos = 0;
int creditsGiven[coop_semis::kTiers]{};
unsigned lines = 0, reports = 0, fullNotices = 0;
constexpr unsigned kMaxReportLines = 40, kMaxFullNotices = 10;   // the item dump and the "already down" line are for the first few, not for every drop

void Line(const char* format, ...) {
    if (++lines > 500) return;
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    gate::Event("semi: %s", text);
}

bool PushQueue(const Wire& w) {
    AcquireSRWLockExclusive(&queueLock);
    bool ok = false;
    if (queueHead - queueTail < 16) {
        queue[queueHead % 16] = w;
        InterlockedIncrement(&queueHead);
        ok = true;
    }
    ReleaseSRWLockExclusive(&queueLock);
    if (!ok) InterlockedIncrement(&queueOverflow);
    return ok;
}

// --- 1 and 2: the drop the game just placed, from runtime_coop_drops.inc ---
// Called inside the game's drop path: nothing here touches the game, it only
// decides and queues.
void NotePlaced(uint32_t entity, const uint32_t* guid, const float* pos) {
    if (!enabled || !installed || !entity || !guid || !pos) return;
    // The game's own semiconductor in the loot: no second one on top of it, and
    // its GUID is what this module's tiers point at, so it would be counted twice.
    for (int t = 0; t < coop_semis::kTiers; ++t)
        if (settings.guid[t][0] && std::memcmp(settings.guid[t], guid, 16) == 0) return;
    if (pos[0] != pos[0] || pos[1] != pos[1] || pos[2] != pos[2]) return;   // no position read: nowhere to put it
    if (pos[0] > 1e7f || pos[0] < -1e7f || pos[1] > 1e7f || pos[1] < -1e7f || pos[2] > 1e7f || pos[2] < -1e7f) return;
    const int tier = coop_semis::Roll(static_cast<uint32_t>(coop_semis::NextRandom(rng)),
                                      static_cast<uint32_t>(coop_semis::NextRandom(rng)), settings);
    InterlockedIncrement(&rolls);
    if (tier < 0) return;
    InterlockedIncrement(&won);
    Wire w;
    // The id is tagged with this machine, so a partner's drop id never looks like
    // one of ours in somebody else's payout memory.
    w.dropId = ((static_cast<uint32_t>(machineIndex) & 0xFFu) << 24) | (++dropSeq & 0x00FFFFFFu);
    if (!w.dropId) w.dropId = 1;
    w.tier = tier;
    std::memcpy(w.guid, settings.guid[tier], 16);
    w.pos[0] = pos[0]; w.pos[1] = pos[1]; w.pos[2] = pos[2];
    if (!PushQueue(w)) return;
    survnet::QueueSemi(w);   // partners: the same semiconductor at the same place
    char g[64], tag[16], money[24];
    coop_semis::FormatGuid(w.guid, g, sizeof(g));
    coop_semis::GuidTag(w.guid, tag, sizeof(tag));
    coop_semis::FormatCredits(settings.credits[tier], money, sizeof(money));
    Line("drop %u from entity %08X guid %08X-%08X-%08X-%08X: %s (%s at %.1f %.1f %.1f, %s credits)",
         w.dropId, entity, guid[0], guid[1], guid[2], guid[3], coop_semis::TierName(tier), g,
         pos[0], pos[1], pos[2], money);
}

// The host said it: queue our own copy.
void OnRemote(const Wire& w) {
    if (!enabled || !installed) return;
    InterlockedIncrement(&remoteIn);
    PushQueue(w);
}

// The item's own numbers, logged once per spawn: this is what settles which
// template is which tier (see runtime_loot.inc for the same fields on real loot).
constexpr uint32_t kDescriptorPowerUpRva = 0x1C97198, kCurrencyUpper = 0x344, kCurrencyLower = 0x348;
void ReportItem(uint32_t item, int tier, const uint32_t* guid) {
    if (++reports > kMaxReportLines) return;   // it would otherwise crowd out the collect and fault lines
    char g[64], tag[16];
    coop_semis::FormatGuid(guid, g, sizeof(g));
    coop_semis::GuidTag(guid, tag, sizeof(tag));
    uint32_t data = 0, descriptor = 0;
    if (!Read(item + 0xC, &data, 4) || data <= 0x10 || !Read(data - 0x10, &descriptor, 4)) {
        Line("item %08X tier %s guid %s tag %s: its data block %08X could not be read", item,
             coop_semis::TierName(tier), g, tag, data);
        return;
    }
    if (descriptor == base + kDescriptorPowerUpRva) {
        int upper = 0, lower = 0;
        Read(data + kCurrencyUpper, &upper, 4);
        Read(data + kCurrencyLower, &lower, 4);
        Line("item %08X tier %s guid %s tag %s: PowerUp item, its own currency span %d .. %d (data %08X descriptor %08X)",
             item, coop_semis::TierName(tier), g, tag, upper, lower, data, descriptor - static_cast<uint32_t>(base));
        return;
    }
    int words[7]{};
    Read(data + 0x330, words, sizeof(words));
    Line("item %08X tier %s guid %s tag %s: descriptor %08X (not PowerUp), numbers %d %d %d %d %d %d %d",
         item, coop_semis::TierName(tier), g, tag, descriptor - static_cast<uint32_t>(base),
         words[0], words[1], words[2], words[3], words[4], words[5], words[6]);
}

// --- 3: put it on this machine's floor ---
bool Spawn(const Wire& w) {
    if (paid.Seen(w.dropId)) return false;   // already paid here: nothing to put down
    const uint32_t item = turret::SpawnRaw(w.guid);
    if (!item) {
        InterlockedIncrement(&spawnFaults);
        char g[64];
        coop_semis::FormatGuid(w.guid, g, sizeof(g));
        Line("spawn: GetGlobalPickupItem gave nothing for %s (tier %s): nothing put down", g, coop_semis::TierName(w.tier));
        return false;
    }
    static const uint32_t kPickupHash = gate::NameHash("PickupItem");
    uint32_t vtable = 0, slot = 0, owner = 1;
    if (!Read(item, &vtable, 4) || vtable < base + gate::kRdataLo || vtable >= base + gate::kRdataHi ||
        !gate::IsA(item, vtable, kPickupHash) || !Read(vtable + turret::kItemDropSlot, &slot, 4) ||
        slot != base + turret::kItemDropRva || !Read(item + turret::kItemOwner, &owner, 4) || owner) {
        InterlockedIncrement(&spawnFaults);
        Line("spawn: %08X (vtable RVA %08X, drop slot %08X, owner %08X) is no droppable pickup; deleted",
             item, vtable - static_cast<uint32_t>(base), slot - static_cast<uint32_t>(base), owner);
        turret::DeleteRaw(item);
        return false;
    }
    alignas(16) float at[4] = {w.pos[0], w.pos[1] + 0.15f, w.pos[2], 1.0f};
    if (!turret::DropRaw(item, at)) {
        InterlockedIncrement(&spawnFaults);
        Line("spawn: Item::Drop failed on %08X (tier %s); deleted", item, coop_semis::TierName(w.tier));
        turret::DeleteRaw(item);
        return false;
    }
    if (!turret::MakeUnpickable(item)) {
        InterlockedIncrement(&unpickableFaults);
        turret::DeleteRaw(item);
        Line("spawn: %08X (tier %s) stayed pickable, deleted (no semiconductor into an inventory for nothing)",
             item, coop_semis::TierName(w.tier));
        return false;
    }
    Held* free = nullptr;
    for (auto& h : held) if (!h.item) { free = &h; break; }
    if (!free) {
        InterlockedIncrement(&heldFull);
        turret::DeleteRaw(item);
        if (++fullNotices <= kMaxFullNotices) Line("spawn: %u semiconductors already down; %08X deleted", kMaxHeld, item);
        return false;
    }
    free->item = item; free->itemVtable = vtable; free->id = w.dropId; free->tier = w.tier;
    std::memcpy(free->guid, w.guid, 16);
    free->at[0] = w.pos[0]; free->at[1] = w.pos[1]; free->at[2] = w.pos[2];
    free->placedAt = GetTickCount();
    free->checkAt = free->placedAt + 150;
    InterlockedIncrement(&spawns);
    ReportItem(item, w.tier, w.guid);
    return true;
}

// Is it still the item we put down (the engine may have taken it, a level change
// certainly does)?
bool StillOurs(const Held& h) {
    uint32_t vtable = 0, guid[4]{};
    return h.item && Read(h.item, &vtable, 4) && vtable == h.itemVtable &&
           Read(h.item + turret::kEntityGuid, guid, 16) && std::memcmp(guid, h.guid, 16) == 0;
}

// Pay the local player, once per drop id.
void Pay(Held& h, uint32_t player) {
    const int credits = settings.credits[h.tier];
    const int32_t before = shop::Credits(player);
    if (before < 0) {
        InterlockedIncrement(&creditFaults);
        Line("collect %u: the player %08X has no readable credits, nothing written (want %d)",
             h.id, player, credits);
        return;
    }
    const int32_t after = coop_semis::CreditsAfter(before, credits);
    if (!WriteBytes(player + shop::kCredits, &after, 4)) {
        InterlockedIncrement(&creditFaults);
        Line("collect %u: the write to %08X failed (credits %d -> %d)", h.id, player + shop::kCredits, before, after);
        return;
    }
    if (bot::leaderCreditsSeen >= 0) bot::leaderCreditsSeen += after - before;   // the bots' credits watch moves with it, as in shop::Refund
    InterlockedIncrement(&collected);
    creditsGiven[h.tier] += after - before;
    char money[24];
    coop_semis::FormatCredits(credits, money, sizeof(money));
    char text[128];
    std::snprintf(text, sizeof(text), "SEMICONDUCTOR: %s COLLECTED  +%s CREDITS", coop_semis::TierName(h.tier), money);
    notice::Show(text);
    Line("collect %u %s at (%.1f %.1f %.1f): credits %d -> %d, item %08X deleted",
         h.id, coop_semis::TierName(h.tier), h.at[0], h.at[1], h.at[2], before, after, h.item);
}

// --- 4: the local human player walks up to it ---
void CheckHeld(DWORD now) {
    const uint32_t player = LocalCampaignPlayer();
    float here[3]{};
    bool playerHere = player && Read(player + placement::kPlayerPosition, here, 12) && coop_semis::FinitePos(here);
    const float radius = static_cast<float>(settings.radiusCm) * 0.01f;
    const float radius2 = radius * radius;
    for (auto& h : held) {
        if (!h.item) continue;
        if (!StillOurs(h)) {
            InterlockedIncrement(&lost);
            Line("%u %s: the item %08X is gone (taken by the engine)", h.id, coop_semis::TierName(h.tier), h.item);
            h = Held{};
            continue;
        }
        if (now < h.checkAt) continue;
        h.checkAt = now + 150;
        float at[3]{};
        // Trust the item's own position only if it is readable, not a wild number and
        // still near the place we put it down; otherwise use the place we put it down.
        // Never (0, 0, 0), which would pay a player standing at the origin.
        const bool readable = Read(h.item + placement::kPlayerPosition, at, 12);
        if (readable && coop_semis::FinitePos(at) && coop_semis::NearPoint(at, h.at, kPositionTrustMetres)) {
            h.at[0] = at[0]; h.at[1] = at[1]; h.at[2] = at[2];
        } else {
            if (readable) InterlockedIncrement(&badPos);   // it read, but not as a place an item could be
            at[0] = h.at[0]; at[1] = h.at[1]; at[2] = h.at[2];
        }
        at[1] += 0.15f;   // it was dropped a little above the floor it was dropped at
        if (playerHere) {
            const float dx = here[0] - at[0], dy = here[1] - at[1], dz = here[2] - at[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 <= radius2 && paid.Claim(h.id)) {
                Pay(h, player);
                if (!turret::DeleteRaw(h.item)) Line("collect %u: the item %08X could not be deleted", h.id, h.item);
                h = Held{};
                continue;
            }
        }
        if (now - h.placedAt >= static_cast<DWORD>(settings.expireSeconds) * 1000u) {
            InterlockedIncrement(&expired);
            if (turret::DeleteRaw(h.item)) Line("%u %s: nobody collected it in %d s, taken off the floor (item %08X)",
                                                h.id, coop_semis::TierName(h.tier), settings.expireSeconds, h.item);
            else Line("%u %s: expired and the item %08X could not be deleted", h.id, coop_semis::TierName(h.tier), h.item);
            h = Held{};
        }
    }
}

void Tick(DWORD now) {
    if (!installed) return;
    Wire next{};
    bool have = false;
    AcquireSRWLockExclusive(&queueLock);
    if (queueTail < queueHead) { next = queue[queueTail % 16]; InterlockedIncrement(&queueTail); have = true; }
    ReleaseSRWLockExclusive(&queueLock);
    // One item per tick: the spawn path is the game's own and is not made for a burst.
    if (have && spawned.Claim(next.dropId) && coop_semis::ValidWire(next)) Spawn(next);
    CheckHeld(now);
}

// --- settings ---
const char* GuidKey(int tier) {
    static const char* const keys[coop_semis::kTiers] = {"GuidBronze", "GuidGold", "GuidRuby", "GuidDiamond"};
    return keys[tier];
}
const char* GuidDefault(int tier) {
    // The semiconductor templates recorded in src/generated_arenas.h (the game's
    // own valuable pickups, named by their author in the last GUID word). Which
    // one is which tier is UNVERIFIED; [Semiconductors] GuidBronze..GuidDiamond
    // sets them, and every spawn logs the item's own numbers to settle it.
    static const char* const guids[coop_semis::kTiers] = {
        "30C8A723-CBB05BE2-4E484F4A-324E4F53",   // JOHNSON2
        "38CB55F4-B26387F0-54524542-314D4152",   // BERTRAM1
        "39CB3FC5-12698DA2-4B4C4157-32345245",   // WALKER42
        "39CB5543-82088C85-4E415548-38343147",   // HUANG148
    };
    return guids[tier];
}

bool Install(FILE* log, const std::string& ini) {
    enabled = GetPrivateProfileIntA("Semiconductors", "Enabled", 1, ini.c_str()) != 0;
    settings.basis = GetPrivateProfileIntA("Semiconductors", "DropChanceBasis", coop_semis::kDefaultBasis, ini.c_str());
    settings.weight[coop_semis::kBronze] = GetPrivateProfileIntA("Semiconductors", "WeightBronze", coop_semis::kDefaultWeights[0], ini.c_str());
    settings.weight[coop_semis::kGold] = GetPrivateProfileIntA("Semiconductors", "WeightGold", coop_semis::kDefaultWeights[1], ini.c_str());
    settings.weight[coop_semis::kRuby] = GetPrivateProfileIntA("Semiconductors", "WeightRuby", coop_semis::kDefaultWeights[2], ini.c_str());
    settings.weight[coop_semis::kDiamond] = GetPrivateProfileIntA("Semiconductors", "WeightDiamond", coop_semis::kDefaultWeights[3], ini.c_str());
    settings.credits[coop_semis::kBronze] = GetPrivateProfileIntA("Semiconductors", "CreditsBronze", coop_semis::kDefaultCredits[0], ini.c_str());
    settings.credits[coop_semis::kGold] = GetPrivateProfileIntA("Semiconductors", "CreditsGold", coop_semis::kDefaultCredits[1], ini.c_str());
    settings.credits[coop_semis::kRuby] = GetPrivateProfileIntA("Semiconductors", "CreditsRuby", coop_semis::kDefaultCredits[2], ini.c_str());
    settings.credits[coop_semis::kDiamond] = GetPrivateProfileIntA("Semiconductors", "CreditsDiamond", coop_semis::kDefaultCredits[3], ini.c_str());
    settings.radiusCm = GetPrivateProfileIntA("Semiconductors", "PickupRadiusCm", coop_semis::kDefaultRadiusCm, ini.c_str());
    settings.expireSeconds = GetPrivateProfileIntA("Semiconductors", "ExpireSeconds", coop_semis::kDefaultExpireSeconds, ini.c_str());
    for (int t = 0; t < coop_semis::kTiers; ++t) {
        char text[96]{};
        GetPrivateProfileStringA("Semiconductors", GuidKey(t), GuidDefault(t), text, sizeof(text), ini.c_str());
        if (!coop_semis::ParseGuid(text, settings.guid[t])) {
            settings.guid[t][0] = 0;
            std::fprintf(log, "semi guid_rejected key=%s value=%s: %s semiconductors will not drop\n",
                         GuidKey(t), text, coop_semis::TierName(t));
        }
    }
    coop_semis::ClampSettings(settings);
    rng = static_cast<uint64_t>(GetTickCount64()) ^ (0x9E3779B97F4A7C15ull * (machineIndex + 1));
    paid.Reset(); spawned.Reset();
    for (auto& h : held) h = Held{};
    queueHead = queueTail = 0;
    installed = true;
    std::fprintf(log, "semi installed drop_chance=%d of %d (%.2f%%) weights %d/%d/%d/%d (Bronze/Gold/Ruby/Diamond, disclosed) credits %d/%d/%d/%d radius=%d cm expire=%d s\n",
                 settings.basis, coop_semis::kBasisFull, settings.basis / 100.0,
                 settings.weight[0], settings.weight[1], settings.weight[2], settings.weight[3],
                 settings.credits[0], settings.credits[1], settings.credits[2], settings.credits[3],
                 settings.radiusCm, settings.expireSeconds);
    char g[coop_semis::kTiers][64];
    for (int t = 0; t < coop_semis::kTiers; ++t) coop_semis::FormatGuid(settings.guid[t], g[t], sizeof(g[t]));
    std::fprintf(log, "semi item ids bronze=%s gold=%s ruby=%s diamond=%s (UNVERIFIED which template is which tier: the log of the first drop says)\n",
                 g[0], g[1], g[2], g[3]);
    std::fprintf(log, "semi collect=mod proximity (no pickup hook): the item is made unpickable, the local player's credits are written by the mod\n");
    if (!enabled) std::fprintf(log, "semi off\n");
    return enabled;
}

void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG activity = rolls + spawns + collected + expired + lost + spawnFaults + unpickableFaults + remoteIn + heldFull + badPos;
    if (activity == last) return;
    last = activity;
    std::fprintf(log, "semi rolls=%ld won=%ld remote=%ld spawned=%ld spawn_faults=%ld unpickable_faults=%ld held_full=%ld bad_pos=%ld collected=%ld expired=%ld lost=%ld credit_faults=%ld queue_overflow=%ld credits %d/%d/%d/%d\n",
                 InterlockedCompareExchange(&rolls, 0, 0), InterlockedCompareExchange(&won, 0, 0),
                 InterlockedCompareExchange(&remoteIn, 0, 0), InterlockedCompareExchange(&spawns, 0, 0),
                 InterlockedCompareExchange(&spawnFaults, 0, 0), InterlockedCompareExchange(&unpickableFaults, 0, 0),
                 InterlockedCompareExchange(&heldFull, 0, 0), InterlockedCompareExchange(&badPos, 0, 0),
                 InterlockedCompareExchange(&collected, 0, 0), InterlockedCompareExchange(&expired, 0, 0),
                 InterlockedCompareExchange(&lost, 0, 0), InterlockedCompareExchange(&creditFaults, 0, 0),
                 InterlockedCompareExchange(&queueOverflow, 0, 0),
                 creditsGiven[0], creditsGiven[1], creditsGiven[2], creditsGiven[3]);
}

}  // namespace semis
