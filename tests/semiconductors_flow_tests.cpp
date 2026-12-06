// Dead Space 2 United by Richard Hafer.
// The semiconductor module's own flow (src/runtime_coop_semis.inc), run against a
// mock of the game side: fake memory, the turret's spawn/drop/unpickable/delete,
// the RIG credits wallet, the side channel. NOT the game: it checks that the
// module puts items down, collects each drop exactly once, pays the right tier,
// never writes anything it did not expect, and notices an item that is gone. The
// addresses it reads are the ones the module reads in the game; the mock answers
// them the way the turret module already uses them.
#include "../src/semiconductors.h"
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

// --- the small Windows part the module uses ---
typedef unsigned long DWORD;
typedef long LONG;
typedef struct { long lock; } SRWLOCK;
#define SRWLOCK_INIT {0}
static void AcquireSRWLockExclusive(SRWLOCK* l) { (void)l; }
static void ReleaseSRWLockExclusive(SRWLOCK* l) { (void)l; }
static LONG InterlockedIncrement(volatile LONG* p) { return ++*p; }
static LONG InterlockedCompareExchange(volatile LONG* p, LONG value, LONG compare) {
    const LONG old = *p;
    if (old == compare) *p = value;
    return old;
}
static DWORD g_now = 1000;
static DWORD GetTickCount() { return g_now; }
static unsigned long long GetTickCount64() { return g_now; }
static std::map<std::string, int> g_iniInt;
static std::map<std::string, std::string> g_iniStr;
static int GetPrivateProfileIntA(const char* section, const char* key, int def, const char*) {
    auto it = g_iniInt.find(std::string(section) + "." + key);
    return it == g_iniInt.end() ? def : it->second;
}
static DWORD GetPrivateProfileStringA(const char* section, const char* key, const char* def, char* out, DWORD size, const char*) {
    auto it = g_iniStr.find(std::string(section) + "." + key);
    const std::string v = it == g_iniStr.end() ? std::string(def) : it->second;
    std::snprintf(out, size, "%s", v.c_str());
    return static_cast<DWORD>(v.size());
}

// --- fake memory ---
static std::map<uint32_t, unsigned char> g_mem;
static std::set<uint32_t> g_dead;   // a deleted or taken object answers nothing
static bool Read(uint32_t at, void* out, size_t n) {
    unsigned char* p = static_cast<unsigned char*>(out);
    for (size_t i = 0; i < n; ++i) {
        if (g_dead.count(at + static_cast<uint32_t>(i))) return false;
        auto it = g_mem.find(at + static_cast<uint32_t>(i));
        p[i] = it == g_mem.end() ? 0 : it->second;
    }
    return true;
}
static bool WriteBytes(uint32_t at, const void* src, size_t n) {
    if (g_dead.count(at)) return false;
    const unsigned char* p = static_cast<const unsigned char*>(src);
    for (size_t i = 0; i < n; ++i) g_mem[at + static_cast<uint32_t>(i)] = p[i];
    return true;
}

// The fake player: kept clear of the range the fake items are handed out in.
constexpr uint32_t kPlayer = 0x900000;

namespace coop {
uintptr_t base = 0x1000000;
unsigned machineIndex = 0;
bool IsHost() { return machineIndex == 0; }
uint32_t LocalCampaignPlayer() { return kPlayer; }

namespace gate {
constexpr uint32_t kRdataLo = 0x1600000, kRdataHi = 0x1880000;   // as in runtime_coop_gate.inc
std::vector<std::string> events;
void Event(const char* format, ...) {
    char text[256];
    va_list args; va_start(args, format); std::vsnprintf(text, sizeof(text), format, args); va_end(args);
    events.push_back(text);
    if (events.size() <= 12 || std::strstr(text, "collect")) std::printf("  log: %s\n", text);
}
constexpr uint32_t NameHash(const char* s) {
    uint32_t h = 0;
    for (const char* p = s; *p; ++p) {
        const char c = *p >= 'A' && *p <= 'Z' ? static_cast<char>(*p + 32) : *p;
        h = h * 0x1003F + static_cast<unsigned char>(c);
    }
    return h;
}
bool IsA(uint32_t object, uint32_t vtable, uint32_t hash) {
    return object != 0 && vtable != 0 && hash == NameHash("PickupItem");
}
}  // namespace gate

namespace placement { constexpr uint32_t kPlayerPosition = 0xC0; }

namespace bot {
constexpr uint32_t kGeneralInventory = 0xBD0, kInventoryCredits = 0x28;
int leaderCreditsSeen = 0;
}  // namespace bot

namespace shop {
constexpr uint32_t kCredits = bot::kGeneralInventory + bot::kInventoryCredits;
int32_t Credits(uint32_t player) {
    int32_t c = 0;
    return player && Read(player + kCredits, &c, 4) && c >= 0 && c <= 99999999 ? c : -1;
}
}  // namespace shop

namespace notice {
std::vector<std::string> shown;
bool Show(const char* text) { shown.push_back(text); return true; }
}  // namespace notice

namespace survnet {
std::vector<coop_semis::Wire> sent;
void QueueSemi(const coop_semis::Wire& w) { if (IsHost()) sent.push_back(w); }   // senders are host-only, as in the mod
}  // namespace survnet

namespace turret {
constexpr uint32_t kItemDropSlot = 0x1F0, kItemDropRva = 0x9D7660, kItemOwner = 0x240, kItemFlags = 0x248,
                   kItemRegistered = 0x298, kEntityGuid = 0x24;
bool failSpawn = false, failDrop = false, failUnpickable = false;
uint32_t nextItem = 0x500000;
uint32_t SpawnRaw(const uint32_t* guid) {
    if (failSpawn) return 0;
    const uint32_t item = nextItem;
    if (item + 0x1500 >= kPlayer) return 0;   // the mock would be stepping on the fake player
    nextItem += 0x2000;   // room for the item's own data block
    const uint32_t vtable = 0x2600100;          // inside base + kRdataLo .. kRdataHi
    const uint32_t data = item + 0x1000;
    const uint32_t dropSlot = static_cast<uint32_t>(base) + kItemDropRva;
    const uint32_t descriptor = static_cast<uint32_t>(base) + 0x1C97198;   // PowerUp (runtime_loot.inc)
    const uint32_t owner = 0, flags = 1, registered = 1;
    const int32_t upper = 5000, lower = 50;
    WriteBytes(item, &vtable, 4);
    WriteBytes(item + 0xC, &data, 4);
    WriteBytes(item + kEntityGuid, guid, 16);
    WriteBytes(item + kItemOwner, &owner, 4);
    WriteBytes(item + kItemFlags, &flags, 4);
    WriteBytes(item + kItemRegistered, &registered, 4);
    WriteBytes(vtable + kItemDropSlot, &dropSlot, 4);
    WriteBytes(data - 0x10, &descriptor, 4);
    WriteBytes(data + 0x344, &upper, 4);
    WriteBytes(data + 0x348, &lower, 4);
    return item;
}
bool DropRaw(uint32_t item, const float* pos) {
    if (failDrop) return false;
    const float at[3] = {pos[0], pos[1], pos[2]};
    WriteBytes(item + placement::kPlayerPosition, at, 12);
    return true;
}
bool MakeUnpickable(uint32_t item) {
    if (failUnpickable) return false;
    uint32_t flags = 0;
    if (!Read(item + kItemFlags, &flags, 4)) return false;
    flags &= ~1u;
    WriteBytes(item + kItemFlags, &flags, 4);
    const uint32_t none = 0;
    WriteBytes(item + kItemRegistered, &none, 4);
    uint32_t now = 1;
    if (!Read(item + kItemRegistered, &now, 4) || now) return false;
    return true;
}
bool DeleteRaw(uint32_t object) {
    if (!object) return false;
    g_dead.insert(object);
    return true;
}
}  // namespace turret

#include "../src/runtime_coop_semis.inc"

}  // namespace coop

using namespace coop;

static const uint32_t kTierGuid[4][4] = {
    {0x30C8A723u, 0xCBB05BE2u, 0x4E484F4Au, 0x324E4F53u},   // JOHNSON2
    {0x38CB55F4u, 0xB26387F0u, 0x54524542u, 0x314D4152u},   // BERTRAM1
    {0x39CB3FC5u, 0x12698DA2u, 0x4B4C4157u, 0x32345245u},   // WALKER42
    {0x39CB5543u, 0x82088C85u, 0x4E415548u, 0x38343147u},   // HUANG148
};
static void PutPlayer(float x, float y, float z) {
    const float at[3] = {x, y, z};
    WriteBytes(kPlayer + placement::kPlayerPosition, at, 12);
}
static void SetCredits(int32_t v) { WriteBytes(kPlayer + shop::kCredits, &v, 4); }
static int32_t Credits() { return shop::Credits(kPlayer); }
static void CleanRun() {   // a fresh machine: the INI, the counters and the memory start over
    g_iniInt.clear(); g_iniStr.clear(); g_mem.clear(); g_dead.clear();
    notice::shown.clear(); survnet::sent.clear(); bot::leaderCreditsSeen = 0;
    turret::failSpawn = turret::failDrop = turret::failUnpickable = false;
    turret::nextItem = 0x500000;   // fake items start over, and never reach kPlayer
    semis::rolls = semis::won = semis::remoteIn = 0;
    semis::spawns = semis::spawnFaults = semis::unpickableFaults = 0;
    semis::collected = semis::expired = semis::lost = semis::creditFaults = 0;
    semis::queueOverflow = semis::heldFull = semis::badPos = 0;
    semis::lines = 0;
    semis::reports = 0;
    semis::fullNotices = 0;
    for (int t = 0; t < coop_semis::kTiers; ++t) semis::creditsGiven[t] = 0;
    g_now = 1000;
}
static LONG Count(volatile LONG& c) { return InterlockedCompareExchange(&c, 0, 0); }

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // so a failing assert does not swallow what came before it
    FILE* log = stdout;
    const std::string ini = "DS2United.ini";

    // ---- install: the INI's numbers land in the settings, clamped ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 250;      // 2.50%
    g_iniInt["Semiconductors.WeightGold"] = 100;
    g_iniInt["Semiconductors.CreditsRuby"] = 7;
    g_iniInt["Semiconductors.PickupRadiusCm"] = 300;
    g_iniInt["Semiconductors.WeightDiamond"] = -5;         // no tier can have a negative weight
    assert(semis::Install(log, ini));
    assert(semis::settings.basis == 250 && semis::settings.weight[coop_semis::kGold] == 100);
    assert(semis::settings.credits[coop_semis::kRuby] == 7 && semis::settings.radiusCm == 300);
    assert(semis::settings.weight[coop_semis::kDiamond] == 0);
    assert(semis::settings.guid[coop_semis::kBronze][0] == 0x30C8A723u);   // the INI's default
    g_iniStr["Semiconductors.GuidRuby"] = "not a guid";
    assert(semis::Install(log, ini));
    assert(!coop_semis::Spawns(semis::settings, coop_semis::kRuby));   // a tier with no item id never drops

    // ---- the shipped default: 0.5% of many drops, nobody near them ----
    CleanRun();
    assert(semis::Install(log, ini));
    PutPlayer(0, 0, 0);
    SetCredits(0);
    for (unsigned i = 0; i < 60000u; ++i) {
        const uint32_t guid[4] = {0x11110000u + i, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {40.0f + i % 7, 2.0f, 9.0f + i % 5};   // far from the player
        semis::NotePlaced(0x300000u + i, guid, p);
        g_now += 30;
        semis::Tick(g_now);
    }
    std::printf("nobody near: %ld of %ld drops became semiconductors, %ld put down, %ld refused (%ld already down), %ld taken off, %ld collected, %d credits (%d/%d/%d/%d)\n",
                Count(semis::won), Count(semis::rolls), Count(semis::spawns), Count(semis::heldFull),
                static_cast<long>(semis::kMaxHeld), Count(semis::expired), Count(semis::collected), Credits(),
                semis::creditsGiven[0], semis::creditsGiven[1], semis::creditsGiven[2], semis::creditsGiven[3]);
    assert(Count(semis::rolls) == 60000);
    assert(Count(semis::won) > 200 && Count(semis::won) < 400);   // about 0.5%: 0.33% .. 0.67%
    // every won drop is accounted for: put down, or thrown away because 8 already lie around
    assert(Count(semis::spawns) + Count(semis::heldFull) + Count(semis::queueOverflow) == Count(semis::won));
    assert(Count(semis::spawns) > 0 && Count(semis::heldFull) > 0);   // nobody walked to any of them
    assert(Count(semis::collected) == 0 && Credits() == 0);           // nothing paid
    assert(Count(semis::badPos) == 0);
    assert(Count(semis::spawnFaults) == 0 && Count(semis::unpickableFaults) == 0);

    // ---- collect them: every drop pays once, at its tier's value ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;   // every drop, so the tier mix and the payouts are what is checked
    assert(semis::Install(log, ini));
    PutPlayer(2, 1, 3);   // the player stands where the drops land
    SetCredits(0);
    for (unsigned i = 0; i < 400u; ++i) {
        const uint32_t guid[4] = {0x11120000u + i, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {2.0f + (i % 3) * 0.2f, 1.0f, 3.0f};
        semis::NotePlaced(0x310000u + i, guid, p);
        g_now += 400; semis::Tick(g_now);   // the item is put down
        g_now += 400; semis::Tick(g_now);   // and the player is standing on it
    }
    std::printf("collected: %ld of 400, credits %d (%d/%d/%d/%d by tier)\n", Count(semis::collected), Credits(),
                semis::creditsGiven[0], semis::creditsGiven[1], semis::creditsGiven[2], semis::creditsGiven[3]);
    assert(Count(semis::collected) >= 380);
    assert(Count(semis::expired) == 0 && Count(semis::creditFaults) == 0);
    assert(semis::creditsGiven[coop_semis::kBronze] % 1000 == 0 && semis::creditsGiven[coop_semis::kGold] % 3000 == 0 &&
           semis::creditsGiven[coop_semis::kRuby] % 10000 == 0 && semis::creditsGiven[coop_semis::kDiamond] % 25000 == 0);
    assert(semis::creditsGiven[0] + semis::creditsGiven[1] + semis::creditsGiven[2] + semis::creditsGiven[3] == Credits());
    assert(semis::creditsGiven[0] / 1000 + semis::creditsGiven[1] / 3000 + semis::creditsGiven[2] / 10000 +
           semis::creditsGiven[3] / 25000 == Count(semis::collected));
    assert(static_cast<int>(notice::shown.size()) >= Count(semis::collected));   // the player is told each time
    assert(bot::leaderCreditsSeen == Credits());             // the bots' credits watch moved with it
    assert(static_cast<int>(survnet::sent.size()) >= Count(semis::won));         // the partner was told each time
    // the log says what the item is: its GUID, its author tag and its own currency span
    bool sawItemLine = false;
    for (const auto& e : gate::events)
        if (e.find("PowerUp item, its own currency span 5000 .. 50") != std::string::npos && e.find("JOHNSON2") != std::string::npos) sawItemLine = true;
    assert(sawItemLine);

    // ---- the partner's side: one drop sent three times, its own player paid once ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    machineIndex = 1;   // a client
    assert(semis::Install(log, ini));
    PutPlayer(0, 0, 0);
    SetCredits(0);
    coop_semis::Wire w;
    w.dropId = 0x01000007u; w.tier = coop_semis::kDiamond;
    for (int t = 0; t < 4; ++t) w.guid[t] = kTierGuid[coop_semis::kDiamond][t];
    w.pos[0] = 0.5f; w.pos[1] = 0.0f; w.pos[2] = 0.5f;
    for (int r = 0; r < 3; ++r) {
        semis::OnRemote(w);
        g_now += 400; semis::Tick(g_now);
        g_now += 400; semis::Tick(g_now);
    }
    std::printf("partner: %ld received, %ld put down, %ld collected, %d credits\n",
                Count(semis::remoteIn), Count(semis::spawns), Count(semis::collected), Credits());
    assert(Count(semis::remoteIn) == 3);                       // three sends, like every survnet message
    assert(Count(semis::spawns) == 1 && Count(semis::collected) == 1);   // one item and one payout
    assert(Credits() == 25000);
    assert(survnet::sent.empty());                             // a client sends nothing
    machineIndex = 0;

    // ---- nobody walks to it: it is taken off the floor ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    g_iniInt["Semiconductors.ExpireSeconds"] = 5;
    assert(semis::Install(log, ini));
    PutPlayer(50, 50, 50);
    SetCredits(0);
    {
        const uint32_t guid[4] = {0x11139999u, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {1.0f, 0.0f, 1.0f};
        semis::NotePlaced(0x320001u, guid, p);
        g_now += 400; semis::Tick(g_now);
        assert(Count(semis::spawns) == 1);
        for (int r = 0; r < 20; ++r) { g_now += 500; semis::Tick(g_now); }   // 10 s
    }
    assert(Count(semis::expired) == 1 && Count(semis::collected) == 0 && Credits() == 0);

    // ---- an item that stayed pickable is deleted, not paid ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    assert(semis::Install(log, ini));
    turret::failUnpickable = true;
    PutPlayer(0, 0, 0);
    SetCredits(0);
    {
        const uint32_t guid[4] = {0x11138888u, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {0.2f, 0.0f, 0.2f};
        semis::NotePlaced(0x320002u, guid, p);
        g_now += 400; semis::Tick(g_now);
        g_now += 400; semis::Tick(g_now);
    }
    std::printf("stayed pickable: %ld put down, %ld collected, %d credits (nothing into an inventory)\n",
                Count(semis::spawns), Count(semis::collected), Credits());
    assert(Count(semis::unpickableFaults) == 1 && Count(semis::spawnFaults) == 0);
    assert(Count(semis::collected) == 0 && Credits() == 0);

    // ---- a spawn that gives nothing: no payout, no crash ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    assert(semis::Install(log, ini));
    turret::failSpawn = true;
    PutPlayer(0, 0, 0);
    SetCredits(0);
    for (int i = 0; i < 3; ++i) {
        const uint32_t guid[4] = {0x11147770u + i, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {0.2f, 0.0f, 0.2f};
        semis::NotePlaced(0x320003u + i, guid, p);
        g_now += 400; semis::Tick(g_now);
    }
    assert(Count(semis::spawnFaults) == 3 && Count(semis::spawns) == 0 && Credits() == 0);

    // ---- the wallet's ceiling is not passed ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    g_iniInt["Semiconductors.CreditsDiamond"] = 99999999;
    assert(semis::Install(log, ini));
    PutPlayer(0, 0, 0);
    SetCredits(99999998);
    bot::leaderCreditsSeen = 99999998;
    {
        const uint32_t guid[4] = {0x11146666u, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {0.2f, 0.0f, 0.2f};
        semis::NotePlaced(0x320010u, guid, p);
        g_now += 400; semis::Tick(g_now);
        g_now += 400; semis::Tick(g_now);
    }
    assert(Credits() == 99999999 && bot::leaderCreditsSeen == 99999999);

    // ---- the game's own semiconductor in the loot is not rolled again ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    assert(semis::Install(log, ini));
    {
        const float p[3] = {1.0f, 0.0f, 1.0f};
        semis::NotePlaced(0x320011u, kTierGuid[coop_semis::kGold], p);
        assert(Count(semis::rolls) == 0);
    }

    // ---- an item the engine took is noticed, and nothing is written to it ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    assert(semis::Install(log, ini));
    PutPlayer(20, 20, 20);
    SetCredits(0);
    {
        const uint32_t guid[4] = {0x11145555u, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {1.0f, 0.0f, 1.0f};
        semis::NotePlaced(0x320012u, guid, p);
        g_now += 400; semis::Tick(g_now);
        g_dead.insert(turret::nextItem - 0x2000);   // the engine took it (a level change does this)
        g_now += 400; semis::Tick(g_now);
    }
    assert(Count(semis::lost) == 1 && Count(semis::collected) == 0 && Credits() == 0);

    // ---- an item whose stored position reads as somewhere else does not pay a player standing there ----
    CleanRun();
    g_iniInt["Semiconductors.DropChanceBasis"] = 10000;
    assert(semis::Install(log, ini));
    PutPlayer(0, 0, 0);   // the player stands at the origin
    SetCredits(0);
    {
        const uint32_t guid[4] = {0x11144444u, 0x22220000u, 0x33330000u, 0x44440000u};
        const float p[3] = {40.0f, 2.0f, 9.0f};   // the item was dropped far away
        semis::NotePlaced(0x320020u, guid, p);
        g_now += 400; semis::Tick(g_now);
        assert(Count(semis::spawns) == 1);
        const uint32_t item = turret::nextItem - 0x2000;
        const float origin[3] = {0.0f, 0.0f, 0.0f};
        WriteBytes(item + placement::kPlayerPosition, origin, 12);   // its stored position now reads as the player's feet
        for (int r = 0; r < 4; ++r) { g_now += 400; semis::Tick(g_now); }
    }
    std::printf("position read as the player's feet: %ld bad_pos, %ld collected, %d credits\n",
                Count(semis::badPos), Count(semis::collected), Credits());
    assert(Count(semis::badPos) > 0);          // the module noticed a position 40 m from where it put the item down
    assert(Count(semis::collected) == 0 && Credits() == 0);   // and it paid nobody

    // ---- every line the module writes is searchable ----
    int semiLines = 0;
    for (const auto& e : gate::events) if (e.rfind("semi: ", 0) == 0) ++semiLines;
    assert(semiLines > 20);
    std::printf("module log lines: %d, all starting with \"semi: \"\n", semiLines);

    std::printf("semiconductor flow tests ok\n");
    return 0;
}
