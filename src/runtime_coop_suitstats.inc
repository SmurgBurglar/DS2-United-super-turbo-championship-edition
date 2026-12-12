// Dead Space 2 United by Richard Hafer.
// [Suits] DlcLikeEngineering (DS2United.ini): the DLC and bonus suits (coop_suit_stats.h) get the
// campaign Engineering Suit's armour and inventory size.
// Where: the suit change (0x00EB4E10) stores the new Uniform at player +0x1688 (0x00EB4F3B: mov
// [esi+1688h],edi) and only then reads the suit's inventory (+0x2F0) and armour (+0x2F4) from its
// data (Uniform +0xC). A hook on that store sees every suit put on, by anybody (Isaac, a bot, a
// partner's body), before the values are read: a DLC suit's data gets the Engineering Suit's two
// values there. Damage reads the worn suit's armour from the same data on every hit, so it follows.
// The Engineering values come from the game, never from here: from the Engineering Suit's data
// whenever it is put on or found loaded (the object registry, mirror::ObjectByGuid), kept in
// DS2Profile.ini [Suits] for the next game start. Unknown: nothing is changed, and the log says so.
// The game never lowers the inventory: a save that wore a bigger suit keeps its slots.
namespace suitstats {
std::atomic<bool> enabled{true};   // 0.1.3.387: also switched live from the Extra page's DLC list (settings/extra_pages.inc)
bool installed = false;
safetyhook::MidHook storeHook;
constexpr uint32_t kStoreRva = 0xAB4F3B, kUniformData = 0xC, kUniformGuid = 0x24, kSlots = 0x2F0, kArmour = 0x2F4;
// mov [esi+1688h],edi / mov eax,[edi+0Ch] / add eax,398h
const unsigned char kStore[] = {0x89, 0xBE, 0x88, 0x16, 0x00, 0x00, 0x8B, 0x47, 0x0C, 0x05, 0x98, 0x03, 0x00, 0x00};
coop_suit_stats::Stats engineering{};
bool known = false, profileRead = false, savedThisSession = false;
volatile LONG changes = 0, applied = 0, learned = 0, unknownSkips = 0, faults = 0;
uint32_t doneMask = 0;   // the DLC suits already reported this session

bool ReadStats(uint32_t data, coop_suit_stats::Stats& out) {
    return data && Read(data + kSlots, &out.slots, 4) && Read(data + kArmour, &out.armour, 4) && coop_suit_stats::Valid(out);
}
void Learn(const coop_suit_stats::Stats& s, const char* how) {
    if (known && coop_suit_stats::Equal(s, engineering)) return;
    engineering = s;
    known = true;
    InterlockedIncrement(&learned);
    gate::Event("suits: the Engineering Suit has %d slots and %d%% armour (factor %.3f), from %s", s.slots, coop_suit_stats::ArmourPercent(s.armour),
                static_cast<double>(s.armour), how);
    if (!mpnative::profilePath.empty()) {
        char text[32];
        std::snprintf(text, sizeof(text), "%d", s.slots);
        WritePrivateProfileStringA("Suits", "EngineeringSlots", text, mpnative::profilePath.c_str());
        std::snprintf(text, sizeof(text), "%.6f", static_cast<double>(s.armour));
        WritePrivateProfileStringA("Suits", "EngineeringArmour", text, mpnative::profilePath.c_str());
        savedThisSession = true;
    }
}
void ReadProfile() {
    if (profileRead || mpnative::profilePath.empty()) return;
    profileRead = true;
    char text[32] = "";
    coop_suit_stats::Stats s{};
    s.slots = static_cast<int32_t>(GetPrivateProfileIntA("Suits", "EngineeringSlots", 0, mpnative::profilePath.c_str()));
    GetPrivateProfileStringA("Suits", "EngineeringArmour", "", text, sizeof(text), mpnative::profilePath.c_str());
    s.armour = static_cast<float>(std::atof(text));
    if (!known && coop_suit_stats::Valid(s)) {
        engineering = s;
        known = true;
        gate::Event("suits: the Engineering Suit's %d slots and %d%% armour, kept from an earlier game (DS2Profile.ini [Suits])", s.slots,
                    coop_suit_stats::ArmourPercent(s.armour));
    }
}
// The Engineering Suit's Uniform if it is loaded now (its data then holds the values).
void LookForEngineering() {
    const uint32_t uniform = mirror::ObjectByGuid(coop_suit_stats::kEngineering.w);
    uint32_t vtable = 0, data = 0;
    coop_suit_stats::Stats s{};
    if (uniform && Read(uniform, &vtable, 4) && vtable == base + bot::kUniformVtableRva && Read(uniform + kUniformData, &data, 4) && ReadStats(data, s))
        Learn(s, "its loaded data");
}
int Filter(unsigned) { InterlockedIncrement(&faults); return EXCEPTION_EXECUTE_HANDLER; }
// Every suit's own values, once per suit kind a session (for the Player Stats tab): its slots, armour
// and the 11 weapon bonuses Gun::GetBonusDamageModifier (0x00DBA1D0) reads, +0x3E8..+0x410 by weapon
// class flag 0x200 0x100 0x800 0x1000 0x80 0x2000 0x20 0x40 0x400 0x4000 0x8000.
uint32_t reportedSuits[32][4]{};
unsigned reportedCount = 0;
void Report(const uint32_t* guid, uint32_t data) {
    for (unsigned i = 0; i < reportedCount; ++i)
        if (std::memcmp(reportedSuits[i], guid, 16) == 0) return;
    if (reportedCount < std::size(reportedSuits)) std::memcpy(reportedSuits[reportedCount++], guid, 16);
    const char* name = "?";
    for (int k = 0; k < bot::kSuitKinds; ++k)
        if (std::memcmp(bot::kSuits[k].guid, guid, 16) == 0) name = bot::kSuits[k].name;
    int32_t slots = 0;
    float armour = 0.0f, bonus[11]{};
    Read(data + kSlots, &slots, 4);
    Read(data + kArmour, &armour, 4);
    Read(data + 0x3E8, bonus, sizeof(bonus));
    gate::Event("suits: %s %08X-%08X-%08X-%08X: %d slots, armour factor %.3f, bonuses %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f", name, guid[0], guid[1],
                guid[2], guid[3], slots, static_cast<double>(armour), bonus[0], bonus[1], bonus[2], bonus[3], bonus[4], bonus[5], bonus[6], bonus[7], bonus[8],
                bonus[9], bonus[10]);
}
void OnStoreInner(uint32_t uniform) {
    InterlockedIncrement(&changes);
    uint32_t guid[4]{}, data = 0;
    if (!uniform || !Read(uniform + kUniformGuid, guid, 16) || !Read(uniform + kUniformData, &data, 4) || !data) return;
    Report(guid, data);   // before any change of ours: the suit as the game has it
    if (coop_suit_stats::IsEngineering(guid)) {
        coop_suit_stats::Stats s{};
        if (ReadStats(data, s)) Learn(s, "the suit being put on");
        return;
    }
    const int dlc = coop_suit_stats::DlcIndex(guid);
    if (dlc < 0) return;
    ReadProfile();
    if (!known) LookForEngineering();
    if (!known) {
        InterlockedIncrement(&unknownSkips);
        if (!(doneMask & (1u << dlc)))
            gate::Event("suits: %s keeps its own armour and inventory: the Engineering Suit's are not known yet (wear it once)", coop_suit_stats::kDlc[dlc].name);
        doneMask |= 1u << dlc;
        return;
    }
    coop_suit_stats::Stats before{};
    Read(data + kSlots, &before.slots, 4);
    Read(data + kArmour, &before.armour, 4);
    if (coop_suit_stats::Equal(before, engineering)) return;
    // the suit's data is heap memory (OnStore's guard catches a bad address)
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(data + kSlots)), &engineering.slots, 4);
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(data + kArmour)), &engineering.armour, 4);
    InterlockedIncrement(&applied);
    if (!(doneMask & (1u << dlc)))
        gate::Event("suits: %s set to the Engineering Suit's: %d -> %d slots, %d%% -> %d%% armour", coop_suit_stats::kDlc[dlc].name, before.slots,
                    engineering.slots, coop_suit_stats::ArmourPercent(before.armour), coop_suit_stats::ArmourPercent(engineering.armour));
    doneMask |= 1u << dlc;
}
void OnStore(safetyhook::Context& ctx) {
    if (!enabled) return;
    __try {
        OnStoreInner(static_cast<uint32_t>(ctx.edi));
    } __except (Filter(GetExceptionCode())) {
    }
}
void Install(FILE* log, const std::string& ini) {
    enabled = GetPrivateProfileIntA("Suits", "DlcLikeEngineering", 1, ini.c_str()) != 0;
    // 0.1.3.387: the hook goes in whatever the setting says, so the Extra page can switch it on and off
    // while the game runs (OnStore does nothing while it is off).
    installed = hook_site::InstallMid(log, "suits store of the worn suit", base + kStoreRva, kStore, sizeof(kStore), OnStore, storeHook);
    if (!installed) std::fprintf(log, "suits: DLC suits keep their own armour and inventory: the suit change did not verify\n");
    else if (!enabled) std::fprintf(log, "suits: DLC suits keep their own armour and inventory ([Suits] DlcLikeEngineering=0; the Extra page can switch it on)\n");
    else std::fprintf(log, "suits: DLC suits get the Engineering Suit's armour and inventory: on (%d suits)\n", coop_suit_stats::kDlcCount);
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG sum = changes + applied * 3 + learned * 7 + unknownSkips * 11 + faults * 13;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "suits changes=%ld dlc_set=%ld engineering_learned=%ld (known=%d: %d slots, %d%%) unknown_skips=%ld faults=%ld\n", changes, applied, learned,
                 known ? 1 : 0, engineering.slots, coop_suit_stats::ArmourPercent(engineering.armour), unknownSkips, faults);
}
}  // namespace suitstats
