// Dead Space 2 United by Richard Hafer.
// 0.1.3.375: an Extra entry in both Options lists (the main menu's FE04Options:
// Audio, Visuals, Controls; the pause menu's SP19Options: Audio, Visuals,
// Controls, Difficulty). The game has no fourth settings screen, so Extra opens
// the Controls screen (PC07) with only United's rows on it (Aimed Quick Turn,
// Quick Turn Button, UI Button Prompts) and its header text swapped to Extra.
//  - the lists' row counts are constructor immediates ([screen+0x220] at
//    0x00AA9F76 FE04 = 3, 0x00AAC306 SP19 = 4), raised by one;
//  - the label getters (vtable +0xB4: 0x00A357A0, 0x00A37D00, thiscall(out, a,
//    row, b) ret 0x10, out[0] = b, out[1] = text) give the new row its word;
//  - the select handlers (vtable +0x80: 0x00A88380, 0x00A4DD80, thiscall(row))
//    open Controls for it, as they do for row 2.
// The list movies get their fifth clip from tools/build_settings_menus.py,
// which writes randomizer\ds2settings2_extra.ok when it did; without that file
// (or without the expanded streams) none of this is installed.
constexpr uintptr_t kFe04Label = 0x6357A0, kSp19Label = 0x637D00;
constexpr uintptr_t kFe04Select = 0x688380, kSp19Select = 0x64DD80;
constexpr uintptr_t kFe04Count = 0x6A9F76, kSp19Count = 0x6AC306;
// 0.1.3.379: the item count the cursor and the row clips use is the base screen's +0x1A8, the
// second argument of its constructor (0x00A397F0): push 3 at 0x00AA9F43 (FE04), push 4 at
// 0x00AAC2D3 (SP19). 0.1.3.375 raised only +0x220, so the fifth row had no label and the cursor
// wrapped past it (the user, 12.12.).
constexpr uintptr_t kFe04Items = 0x6A9F41, kSp19Items = 0x6AC2D1;
constexpr int kFe04Rows = 3, kSp19Rows = 4, kControlsEntry = 2;
constexpr uint32_t kControlsTitleHash = 0x738A4116;   // sdbm("fe_top_contr"), the Controls movie's header
const char kExtraLabel[] = "Extra";
char extraTitle[16] = "EXTRA";

safetyhook::InlineHook fe04LabelHook, sp19LabelHook, fe04SelectHook, sp19SelectHook;
std::atomic<bool> extraWanted{false};
std::atomic<bool> extraFresh{false};   // 0.1.3.387: Extra was just picked in Options: start on its main page
bool extraInstalled = false;
uint32_t controlsTitleOriginal = 0;
volatile LONG extraOpens = 0, controlsOpens = 0;

// The header's text entry: swapped to ours while Extra is open, back for Controls.
void SetExtraTitle(bool extra) {
    const uint32_t t = notice::FindTable();
    if (!t) return;
    uint32_t count = 0, hashes = 0, strings = 0;
    Read(t + 0x10, &count, 4); Read(t + 0x18, &hashes, 4); Read(t + 0x1C, &strings, 4);
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        uint32_t h = 0;
        Read(hashes + mid * 4, &h, 4);
        if (h < kControlsTitleHash) lo = mid + 1; else hi = mid;
    }
    uint32_t h = 0, current = 0;
    if (lo >= count || !Read(hashes + lo * 4, &h, 4) || h != kControlsTitleHash || !Read(strings + lo * 4, &current, 4)) {
        static bool said = false;
        if (!said && settingsLog) { said = true; std::fprintf(settingsLog, "native settings: Extra: the Controls header text (%08X) is not in the text table, the header stays\n", kControlsTitleHash); std::fflush(settingsLog); }
        return;
    }
    const uint32_t ours = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(extraTitle));
    if (extra && current != ours) {
        controlsTitleOriginal = current;
        // match the game's case: "CONTROLS" -> "EXTRA", "Controls" -> "Extra"
        char original[24]{};
        if (Read(current, original, sizeof(original) - 1) && original[0] && original[1] >= 'a' && original[1] <= 'z')
            std::snprintf(extraTitle, sizeof(extraTitle), "Extra");
        WriteBytes(strings + lo * 4, &ours, 4);
    } else if (!extra && current == ours && controlsTitleOriginal) {
        WriteBytes(strings + lo * 4, &controlsTitleOriginal, 4);
    }
}

template<int rows>
void* __fastcall ExtraLabel(void* screen, void*, uint32_t* out, int a, int row, uint32_t b) {
    auto& hook = rows == kFe04Rows ? fe04LabelHook : sp19LabelHook;
    if (row != rows || !out) return hook.thiscall<void*>(screen, out, a, row, b);
    out[0] = b;
    out[1] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(kExtraLabel));
    return out;
}

template<int rows>
bool __fastcall ExtraSelect(void* screen, void*, int row) {
    auto& hook = rows == kFe04Rows ? fe04SelectHook : sp19SelectHook;
    if (row == rows) {
        extraWanted.store(true);
        extraFresh.store(true);
        SetExtraTitle(true);
        InterlockedIncrement(&extraOpens);
        if (settingsLog) { std::fprintf(settingsLog, "native settings: Extra opened from %s\n", rows == kFe04Rows ? "the main menu" : "the pause menu"); std::fflush(settingsLog); }
        return hook.thiscall<bool>(screen, kControlsEntry);
    }
    if (row == kControlsEntry) {
        extraWanted.store(false);
        SetExtraTitle(false);
        InterlockedIncrement(&controlsOpens);
    }
    return hook.thiscall<bool>(screen, row);
}

bool PatchRowCount(FILE* log, uintptr_t rva, int stock) {
    const unsigned char expect[] = {0xC7, 0x86, 0x20, 0x02, 0x00, 0x00, static_cast<unsigned char>(stock), 0x00, 0x00, 0x00};
    unsigned char now[sizeof(expect)]{};
    const uintptr_t site = base + rva;
    if (!Read(site, now, sizeof(now)) || std::memcmp(now, expect, sizeof(now))) {
        std::fprintf(log, "native settings: Extra: row count at %08X differs, not patched\n", static_cast<unsigned>(site));
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(site + 6), 1, PAGE_EXECUTE_READWRITE, &old)) return false;
    *reinterpret_cast<volatile unsigned char*>(site + 6) = static_cast<unsigned char>(stock + 1);
    VirtualProtect(reinterpret_cast<void*>(site + 6), 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site + 6), 1);
    return true;
}

// push 0 / push <stock> / push '<id>' at the start of the list's constructor: <stock> + 1.
bool PatchItemCount(FILE* log, uintptr_t rva, int stock, const char* id) {
    unsigned char expect[] = {0x6A, 0x00, 0x6A, static_cast<unsigned char>(stock), 0x68, 0, 0, 0, 0};
    std::memcpy(expect + 5, id, 4);
    unsigned char now[sizeof(expect)]{};
    const uintptr_t site = base + rva;
    if (!Read(site, now, sizeof(now)) || std::memcmp(now, expect, sizeof(now))) {
        std::fprintf(log, "native settings: Extra: item count at %08X differs, not patched\n", static_cast<unsigned>(0x400000 + rva));
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(site + 3), 1, PAGE_EXECUTE_READWRITE, &old)) return false;
    *reinterpret_cast<volatile unsigned char*>(site + 3) = static_cast<unsigned char>(stock + 1);
    VirtualProtect(reinterpret_cast<void*>(site + 3), 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site + 3), 1);
    std::fprintf(log, "native settings: Extra: item count (+0x1A8) at %08X raised %d -> %d\n", static_cast<unsigned>(0x400000 + rva), stock, stock + 1);
    return true;
}

void InstallExtraTab(FILE* log) {
    char exe[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string ok(exe);
    ok = ok.substr(0, ok.find_last_of('\\') + 1) + "randomizer\\ds2settings2_extra.ok";
    const bool movies = GetFileAttributesA(ok.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!gamemode::native::SettingsArchivesReady() || !movies) {
        std::fprintf(log, "native settings: Extra tab off (%s)\n",
                     !movies ? "randomizer\\ds2settings2_extra.ok is missing: the Options movies were not rebuilt"
                             : "the expanded settings streams are not ready");
        return;
    }
    static const unsigned char kFe04LabelBytes[] = {0x8B, 0x44, 0x24, 0x0C, 0x8B, 0x0C, 0x85, 0x00, 0x00, 0xF6, 0x01};
    static const unsigned char kSp19LabelBytes[] = {0x8B, 0x44, 0x24, 0x0C, 0x8B, 0x0C, 0x85, 0x78, 0x01, 0xF6, 0x01};
    static const unsigned char kFe04SelectBytes[] = {0x8B, 0x4C, 0x24, 0x04, 0x56, 0x32, 0xC0, 0x83, 0xE9, 0x00, 0x57};
    static const unsigned char kSp19SelectBytes[] = {0x8B, 0x4C, 0x24, 0x04, 0x32, 0xC0, 0x83, 0xF9, 0x03, 0x0F};
    const bool fe04 = hook_site::Install(log, "native settings Extra: main menu Options label", base + kFe04Label, kFe04LabelBytes, sizeof(kFe04LabelBytes),
                                         reinterpret_cast<void*>(ExtraLabel<kFe04Rows>), fe04LabelHook) &&
                      hook_site::Install(log, "native settings Extra: main menu Options select", base + kFe04Select, kFe04SelectBytes, sizeof(kFe04SelectBytes),
                                         reinterpret_cast<void*>(ExtraSelect<kFe04Rows>), fe04SelectHook) &&
                      PatchRowCount(log, kFe04Count, kFe04Rows) && PatchItemCount(log, kFe04Items, kFe04Rows, "40EF");
    const bool sp19 = hook_site::Install(log, "native settings Extra: pause Options label", base + kSp19Label, kSp19LabelBytes, sizeof(kSp19LabelBytes),
                                         reinterpret_cast<void*>(ExtraLabel<kSp19Rows>), sp19LabelHook) &&
                      hook_site::Install(log, "native settings Extra: pause Options select", base + kSp19Select, kSp19SelectBytes, sizeof(kSp19SelectBytes),
                                         reinterpret_cast<void*>(ExtraSelect<kSp19Rows>), sp19SelectHook) &&
                      PatchRowCount(log, kSp19Count, kSp19Rows) && PatchItemCount(log, kSp19Items, kSp19Rows, "91PS");
    extraInstalled = fe04 || sp19;
    std::fprintf(log, "native settings: Extra tab: main menu Options %s, pause Options %s\n", fe04 ? "ready" : "NOT ready", sp19 ? "ready" : "NOT ready");
}
