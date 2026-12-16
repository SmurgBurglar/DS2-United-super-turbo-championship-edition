// Dead Space 2 United by Richard Hafer.
// 0.1.3.375: an Extra entry in both Options lists (the main menu's FE04Options:
// Audio, Visuals, Controls; the pause menu's SP19Options: Audio, Visuals,
// Controls, Difficulty). The game has no fourth settings screen, so Extra opens
// the Controls screen (PC07) with only United's rows on it (Aimed Quick Turn,
// Quick Turn Button, UI Button Prompts) and its header text swapped to Extra.
//  - the live item and label counts are expanded before iterator setup;

//  - the label getters (vtable +0xB4: 0x00A357A0, 0x00A37D00, thiscall(out, a,
//    row, b) ret 0x10, out[0] = b, out[1] = text) give the new row its word;
//  - the select handlers (vtable +0x80: 0x00A88380, 0x00A4DD80, thiscall(row))
//    open Controls for it, as they do for row 2.
// The list movies get their fifth clip from tools/build_settings_menus.py,
// which writes randomizer\ds2settings2_extra.ok when it did; without that file
// (or without the expanded streams) none of this is installed.
constexpr uintptr_t kFe04Label = 0x6357A0, kSp19Label = 0x637D00;
constexpr uintptr_t kFe04Select = 0x688380, kSp19Select = 0x64DD80;
constexpr int kFe04Rows = 3, kSp19Rows = 4, kControlsEntry = 2;
constexpr uint32_t kControlsTitleHash = 0x738A4116;   // sdbm("fe_top_contr"), the Controls movie's header
const char kExtraLabel[] = "Extra";
// 0.1.3.399 (the user, 12.12.: "the name in the top left should read "///extra 1/2 or ///extra
// 2/2" not "EXTRA"", "always lowercase"): the game's own headers are "/main menu",
// "//single player", "///controls"; Extra is "///extra", its sub pages one slash more
// ("////gameplay"), with the window's number when the page is longer than one
// (extra_pages.inc, UpdateExtraTitle). The text table entry points at this buffer.
char extraTitle[48] = "///extra";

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

// 0.1.3.473 (the user, 16.12.: "pressing a to open a submenu exits to the highest setting tab"):
// the settings screens' confirm handler (A) is the screen vtable's +0x80 slot; FE04 and SP19 take
// 0x688380 / 0x64DD80 (the hooks above), and PC05, PC06 and PC07 share one at 0x00CEFD50. On the
// Extra page the rows are United's, which the game knows nothing about, so its A there leaves the
// page. The guard swallows A on the Extra page - ExtraTick's A / Enter opens the row's page - and
// passes every other screen through. The exe's .text is protected on disk, so the site is read
// from the vtable at run time and hooked with safetyhook directly (no retail byte pattern).
// 0.1.3.475 (the user, 16.12.: "pressing a back out the menu", "pressing a should bring it down one
// page and b up"): the screens' button handler (0x00A6AEF0) sends A to +0x80, guarded above, and B
// to slot +0x84 (0x010EFE60: close the screen), which nothing guarded: B on a sub page went up a
// page (ExtraTick) and closed the menu as well. The click handler (0x010989C0) has a third way out:
// the bar's Accept button ('acpt') runs slot +0xBC (0x010EFB30: apply, then close the screen).
// All three are guarded now:
//   accept (+0x80, +0xBC)  never the game's on the Extra page; it counts as A for ExtraTick
//   cancel (+0x84)         the game's on the Main page only; on a sub page it counts as B
// ExtraTick pairs these events with the keys and pad it reads itself (page_press.h), so a press
// counts once and a pad or mouse only the game sees works too.
bool ExtraScreenShown(uintptr_t screen);   // extra_pages.inc
bool ExtraOnMain();
bool ExtraJustWentUp();
safetyhook::InlineHook controlsConfirmHook, controlsAcceptHook, controlsCancelHook;
std::atomic<bool> gameAccept{false}, gameCancel{false};   // the game's A / B on the Extra page, taken by ExtraTick

bool __fastcall ExtraConfirmGuard(void* screen, void*, int row) {
    if (!ExtraScreenShown(reinterpret_cast<uintptr_t>(screen))) return controlsConfirmHook.thiscall<bool>(screen, row);
    gameAccept.store(true);
    return true;   // the Extra page's rows act on A through ExtraTick, not through the game
}
bool __fastcall ExtraAcceptGuard(void* screen, void*) {
    if (!ExtraScreenShown(reinterpret_cast<uintptr_t>(screen))) return controlsAcceptHook.thiscall<bool>(screen);
    gate::Event("native settings: Extra: the Accept button acts on the row, the menu stays open");
    gameAccept.store(true);
    return true;
}
bool __fastcall ExtraCancelGuard(void* screen, void*) {
    if (!ExtraScreenShown(reinterpret_cast<uintptr_t>(screen))) return controlsCancelHook.thiscall<bool>(screen);
    switch (settings_press::OnCancel(ExtraOnMain(), ExtraJustWentUp())) {
    case settings_press::Cancel::Up: gameCancel.store(true); return true;
    case settings_press::Cancel::Drop: return true;
    default: break;
    }
    gate::Event("native settings: Extra: B on the main page closes the menu");
    return controlsCancelHook.thiscall<bool>(screen);
}

bool InstallExtraGuard(FILE* log, const char* what, uintptr_t slot, void* guard, safetyhook::InlineHook& hook) {
    uintptr_t site = 0;
    if (!Read(base + 0x177BC58 + slot, &site, sizeof(site)) || site < base || site > base + 0x02000000) {
        std::fprintf(log, "native settings: Extra: the PC07 %s slot (%08X) is not readable; %s on the page stays the game's\n", what,
                     static_cast<unsigned>(base + 0x177BC58 + slot), what);
        return false;
    }
    auto result = safetyhook::InlineHook::create(reinterpret_cast<void*>(site), guard);
    if (!result) {
        std::fprintf(log, "native settings: Extra: the PC07 %s hook failed (%s)\n", what, hook_site::ErrorName(result.error()));
        return false;
    }
    hook = std::move(*result);
    std::fprintf(log, "native settings: Extra: the game's %s handler is guarded on the Extra page (site %08X)\n", what, static_cast<unsigned>(site));
    return true;
}
void InstallExtraConfirmGuard(FILE* log) {
    InstallExtraGuard(log, "confirm", 0x80, reinterpret_cast<void*>(ExtraConfirmGuard), controlsConfirmHook);
    InstallExtraGuard(log, "accept", 0xBC, reinterpret_cast<void*>(ExtraAcceptGuard), controlsAcceptHook);
    InstallExtraGuard(log, "cancel", 0x84, reinterpret_cast<void*>(ExtraCancelGuard), controlsCancelHook);
    std::fflush(log);
}

safetyhook::MidHook mainOpenHook, pauseOpenHook, navigationCountHook;
bool mainOptionsReady = false, pauseOptionsReady = false;

int OptionsStockRows(uintptr_t screen) {
    uint32_t vt = 0;
    if (!Read(screen, &vt, sizeof(vt))) return 0;
    return mainOptionsReady && vt == base + 0x17395E8 ? kFe04Rows :
           pauseOptionsReady && vt == base + 0x173A5A8 ? kSp19Rows : 0;
}

// Both open handlers copy +0x220 into the list setup before the first layout.
void PrepareOptionsLayout(SafetyHookContext& ctx) {
    const int stock = OptionsStockRows(ctx.esi);
    if (!stock) return;
    auto& items = *reinterpret_cast<int*>(ctx.esi + 0x1A8);
    auto& labels = *reinterpret_cast<int*>(ctx.esi + 0x220);
    if ((items != stock && items != stock + 1) || (labels != stock && labels != stock + 1)) return;
    if (items == stock + 1 && labels == stock + 1) return;
    if (settingsLog) {
        std::fprintf(settingsLog, "native settings: Extra live layout %s: items %d, labels %d -> %d\n",
                     stock == kFe04Rows ? "FE04" : "SP19", items, labels, stock + 1);
        std::fflush(settingsLog);
    }
    items = labels = stock + 1;
}
// The iterator also gets its navigation count from the movie, via the
// screen's +0x58 interface. Its count getter is used for directional wrap.
void PrepareOptionsNavigation(SafetyHookContext& ctx) {
    const int stock = OptionsStockRows(ctx.esi);
    if (!stock || ctx.eax != static_cast<uint32_t>(stock)) return;
    if (settingsLog) {
        std::fprintf(settingsLog, "native settings: Extra navigation %s: %d -> %d\n",
                     stock == kFe04Rows ? "FE04" : "SP19", stock, stock + 1);
        std::fflush(settingsLog);
    }
    ctx.eax = stock + 1;
}
std::string OkFile() {
    char exe[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string ok(exe);
    return ok.substr(0, ok.find_last_of('\\') + 1) + "randomizer\\ds2settings2_extra.ok";
}
// 0.1.3.399: the ok file holds the marker of the layout the update built: "settings-rows-v4"
// (Visuals' clips under Resolution, Controls' three rows) or "settings-rows-v3" (the clips at the
// bottom, Controls stock), which the tool falls back to when v4 cannot be built.
void ReadMovieLayout(FILE* log) {
    char text[64]{};
    if (FILE* f = std::fopen(OkFile().c_str(), "rb")) {
        std::fread(text, 1, sizeof(text) - 1, f);
        std::fclose(f);
    }
    movieV4 = std::strstr(text, "settings-rows-v5") != nullptr;   // 0.1.3.401: v4 moved Change Controls (boot crash)
    controlsRowsAdded = movieV4 && gamemode::native::SettingsArchivesReady();
    std::fprintf(log, "native settings: menu movies: layout %s%s\n", movieV4 ? "v5" : text[0] ? "v3 (or v4: treated as v3)" : "not built",
                 controlsRowsAdded ? " (Quick Turn and UI Button Prompts on Controls)" : movieV4 ? " (streams not ready: Controls stays stock)" : "");
}

void InstallExtraTab(FILE* log) {
    const std::string ok = OkFile();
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
    static const unsigned char countRead[] = {0x8B,0x86,0x20,0x02,0x00,0x00};
    static const unsigned char passNavigationCount[] = {0x8B,0x52,0x08,0x8D,0x4E,0x58};
    if (!hook_site::InstallMid(log, "native settings Options navigation", base + 0x11EAB71,
                               passNavigationCount, sizeof(passNavigationCount), PrepareOptionsNavigation, navigationCountHook)) return;
    const bool fe04 = hook_site::InstallMid(log, "native settings fe04 open count", base + 0x69AA55, countRead, sizeof(countRead), PrepareOptionsLayout, mainOpenHook) &&
                      hook_site::Install(log, "native settings Extra: main menu Options label", base + kFe04Label, kFe04LabelBytes, sizeof(kFe04LabelBytes),
                                         reinterpret_cast<void*>(ExtraLabel<kFe04Rows>), fe04LabelHook) &&
                      hook_site::Install(log, "native settings Extra: main menu Options select", base + kFe04Select, kFe04SelectBytes, sizeof(kFe04SelectBytes),
                                         reinterpret_cast<void*>(ExtraSelect<kFe04Rows>), fe04SelectHook);
    const bool sp19 = hook_site::InstallMid(log, "native settings sp19 open count", base + 0x655F85, countRead, sizeof(countRead), PrepareOptionsLayout, pauseOpenHook) &&
                      hook_site::Install(log, "native settings Extra: pause Options label", base + kSp19Label, kSp19LabelBytes, sizeof(kSp19LabelBytes),
                                         reinterpret_cast<void*>(ExtraLabel<kSp19Rows>), sp19LabelHook) &&
                      hook_site::Install(log, "native settings Extra: pause Options select", base + kSp19Select, kSp19SelectBytes, sizeof(kSp19SelectBytes),
                                         reinterpret_cast<void*>(ExtraSelect<kSp19Rows>), sp19SelectHook);
    InstallExtraConfirmGuard(log);   // 0.1.3.473: A on the Extra page must not run the game's confirm handler
    mainOptionsReady = fe04;
    pauseOptionsReady = sp19;
    extraInstalled = fe04 || sp19;
    std::fprintf(log, "native settings: Extra tab: main menu Options %s, pause Options %s\n", fe04 ? "ready" : "NOT ready", sp19 ? "ready" : "NOT ready");
}
