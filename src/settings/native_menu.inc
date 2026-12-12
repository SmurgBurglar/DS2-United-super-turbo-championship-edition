// Dead Space 2 United by Richard Hafer.
#include "viewport.h"

namespace gamemode::native { bool SettingsMenuExpanded(); bool SettingsArchivesReady(); }
namespace grab_prompt { extern bool enabled; }
namespace suitstats { extern std::atomic<bool> enabled; }   // runtime_coop_suitstats.inc: [Suits] DlcLikeEngineering (the DLC page's top row)   // runtime_grab_prompt.inc: [Gameplay] GrabPrompt (the Extra page's Random QTEs)

namespace native_settings {
#include "options.inc"

constexpr int kVisualsRows = 7, kControlsRows = 8, kAudioRows = 5;
constexpr int kVisualsAdded = 2;   // Refresh Rate, Aspect Ratio (display_mode.inc), shown under Resolution
// tools/build_settings_menus.py. 0.1.3.375: the Controls movie is stock again (its
// United rows moved to the Extra page, extra_tab.inc).
constexpr int kVisualsMovieExtra = 2, kControlsMovieExtra = 0;
constexpr uintptr_t kIteratorOffset = 0x5C;
constexpr uintptr_t kScreenNameOffset = 0x1A2;
constexpr uintptr_t kRowListOffset = 0x220;
constexpr uintptr_t kLabelTextOffset = 0x210, kValueTextOffset = 0x21C;
constexpr uintptr_t kIteratorDrawSlot = 0x24, kIteratorSelection = 0x28;
constexpr uintptr_t kIteratorLastSlot = 0x40;
struct RowList {
    Row* rows;
    int count, capacity, navigationCount;
};

safetyhook::InlineHook visualsBuilder, controlsBuilder, audioBuilder;
safetyhook::MidHook visualsAllocation, controlsAllocation, audioAllocation, promptMaskHook;
safetyhook::InlineHook updateRowHook, fixedRowHook, selectRowHook, selectClipHook;
safetyhook::MidHook clipIndexHook, layoutHook;
bool viewportReady = false;

struct InlineValue {
    uintptr_t iterator;
    const char* original = nullptr;
    char text[192]{};
};
thread_local InlineValue* inlineValue = nullptr;
int VisibleSlots(uintptr_t screen) {
    uintptr_t vtable = 0;
    if (!Read(screen, &vtable, sizeof(vtable))) return 0;
    if (vtable != base + 0x177BAE8 && vtable != base + 0x177BC58 && vtable != base + 0x177B9A8) return 0;
    char id[4]{};
    if (!Read(screen + kScreenNameOffset, id, sizeof(id))) return 0;
    // 0.1.3.374: the Audio page (constructor 0x010EFF60, five rows)
    if (vtable == base + 0x177B9A8 && !std::memcmp(id, "PC05", 4)) return kAudioRows;
    if (vtable == base + 0x177BAE8 && !std::memcmp(id, "PC06", 4)) return kVisualsRows;
    if (vtable == base + 0x177BC58 && !std::memcmp(id, "PC07", 4)) return kControlsRows;
    return 0;
}

settings_viewport::Window WindowFor(uintptr_t iterator) {
    const uintptr_t screen = iterator - kIteratorOffset;
    const int stock = viewportReady ? VisibleSlots(screen) : 0;
    if (!stock) return {};
    const auto& rows = *reinterpret_cast<const RowList*>(screen + kRowListOffset);
    if (rows.count <= stock || rows.count > rows.capacity || rows.count != rows.navigationCount) return {};
    // Audio has no expanded movie: its added row scrolls into the stock slots.
    const int extra = stock == kVisualsRows ? kVisualsMovieExtra : stock == kControlsRows ? kControlsMovieExtra : 0;
    const int slots = stock + (gamemode::native::SettingsMenuExpanded() ? extra : 0);
    const int selected = *reinterpret_cast<const int*>(iterator + kIteratorSelection);
    return settings_viewport::AtSelection(rows.count, slots, selected);
}

void SetVisibleLayout(SafetyHookContext& ctx) {
    const auto window = WindowFor(ctx.edi);
    if (window.size) {
        // The native first paint walks through lastSlot inclusive.
        *reinterpret_cast<int*>(ctx.edi + kIteratorLastSlot) = window.size - 1;
    }
}

void SetClipIndex(SafetyHookContext& ctx) {
    const auto window = WindowFor(ctx.esi);
    if (!window.size) return;
    const int slot = window.Slot(static_cast<int>(ctx.edi));
    *reinterpret_cast<int*>(ctx.esi + kIteratorDrawSlot) = slot;
    if (!inlineValue || inlineValue->iterator != ctx.esi) return;
    const uintptr_t screen = ctx.esi - kIteratorOffset;
    // PC06's m4/m5 and PC07's m7 are button clips with no DisplayValue field.
    const int stock = VisibleSlots(screen);
    const bool labelOnly = stock == kVisualsRows ? (slot == 4 || slot == 5) : stock == kControlsRows && slot == 7;
    if (!labelOnly) return;
    auto& label = *reinterpret_cast<const char**>(screen + kLabelTextOffset);
    const auto value = *reinterpret_cast<const char* const*>(screen + kValueTextOffset);
    if (!label || !value || !*value) return;
    inlineValue->original = label;
    std::snprintf(inlineValue->text, sizeof(inlineValue->text), "%s  /  %s", label, value);
    label = inlineValue->text;
}

void __fastcall DrawFixedRow(void* iterator, void*, int logical) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(iterator);
    const auto window = WindowFor(address);
    if (!window.size) {
        fixedRowHook.thiscall<void>(iterator, logical);
        return;
    }
    if (window.Slot(logical) < 0) return;
    InlineValue label{address};
    InlineValue* const previous = inlineValue;
    inlineValue = &label;
    fixedRowHook.thiscall<void>(iterator, logical);
    inlineValue = previous;
    if (label.original)
        *reinterpret_cast<const char**>(address - kIteratorOffset + kLabelTextOffset) = label.original;
}

void __fastcall UpdateRow(void* iterator, void*, int logical, int force) {
    if (WindowFor(reinterpret_cast<uintptr_t>(iterator)).size)
        DrawFixedRow(iterator, nullptr, logical);
    else
        updateRowHook.thiscall<void>(iterator, logical, force);
}

#include "display_mode.inc"
#include "master_volume.inc"

int SkipLocked(uintptr_t iterator, int logical, int count);   // extra_pages.inc

int __fastcall SelectRow(void* iterator, void*, int logical) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(iterator);
    const auto before = WindowFor(address);
    if (!before.size) return selectRowHook.thiscall<int>(iterator, logical);
    const auto& rows = *reinterpret_cast<const RowList*>(address - kIteratorOffset + kRowListOffset);
    if (logical < 0 || logical >= rows.count) return 1;
    logical = SkipLocked(address, logical, rows.count);   // 0.1.3.387: the Extra page's locked row is stepped over
    // Keep the engine's selection and handlers on logical row indices. The
    // fixed renderer maps the labels and highlight to physical movie clips.
    using FixedSelect = void (__thiscall*)(void*, int);
    reinterpret_cast<FixedSelect>(base + 0x11E91B0)(iterator, logical);
    const auto after = WindowFor(address);
    if (after.first != before.first) {
        for (int slot = 0; slot < after.size; ++slot) DrawFixedRow(iterator, nullptr, after.Row(slot));
        gate::Event("native settings: showing rows %d-%d of %d", after.first + 1, after.first + after.size, rows.count);
    }
    return 0;
}

void __fastcall SelectClip(void* screen, void*, int slot) {
    const auto window = WindowFor(reinterpret_cast<uintptr_t>(screen) + kIteratorOffset);
    if (!window.size)
        selectClipHook.thiscall<void>(screen, slot);
    else if (const int logical = window.Row(slot); logical >= 0)
        selectClipHook.thiscall<void>(screen, logical);
}

bool InstallViewport(FILE* log) {
    static const unsigned char kLayout[] = {0x6A, 0x00, 0x8B, 0xCF, 0xE8, 0x7A, 0x7B, 0xB9, 0x00};
    static const unsigned char kClip[] = {0xE8, 0x48, 0x19, 0xFE, 0xFE, 0x83, 0xC4, 0x10};
    static const unsigned char kDraw[] = {0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x8B, 0xF1};
    static const unsigned char kUpdate[] = {0x51, 0x8B, 0x44, 0x24, 0x08, 0x53, 0x56, 0x8B, 0xF1};
    static const unsigned char kSelect[] = {0x51, 0x53, 0x8B, 0x5C, 0x24, 0x0C, 0x55, 0x56, 0x8B, 0xF1};
    static const unsigned char kSelectClip[] = {0x83, 0xEC, 0x0C, 0x56, 0x57, 0x8B, 0xF9, 0x8D, 0x77, 0x5C};
    return hook_site::InstallMid(log, "native settings visible layout", base + 0x650B3D,
                                 kLayout, sizeof(kLayout), SetVisibleLayout, layoutHook) &&
           hook_site::InstallMid(log, "native settings clip index", base + 0x11E8673,
                                 kClip, sizeof(kClip), SetClipIndex, clipIndexHook) &&
           hook_site::Install(log, "native settings fixed draw", base + 0x11E8630,
                              kDraw, sizeof(kDraw), reinterpret_cast<void*>(DrawFixedRow), fixedRowHook) &&
           hook_site::Install(log, "native settings row redraw", base + 0x11E9800,
                              kUpdate, sizeof(kUpdate), reinterpret_cast<void*>(UpdateRow), updateRowHook) &&
           hook_site::Install(log, "native settings row selection", base + 0x11EA320,
                              kSelect, sizeof(kSelect), reinterpret_cast<void*>(SelectRow), selectRowHook) &&
           hook_site::Install(log, "native settings clip selection", base + 0x651120,
                              kSelectClip, sizeof(kSelectClip), reinterpret_cast<void*>(SelectClip), selectClipHook);
}

template<int vanilla, int extra>
void ReserveRows(SafetyHookContext& ctx) {
    // Constructors have just pushed the requested capacity. Only increase
    // capacity here. The row count remains vanilla until the builder succeeds.
    auto* wanted = reinterpret_cast<int*>(ctx.esp);
    if (*wanted == vanilla) *wanted = vanilla + extra;
}

Row* ExtensionRows(void* screen, int vanilla, int extra) {
    if (VisibleSlots(reinterpret_cast<uintptr_t>(screen)) != vanilla) return nullptr;
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    const int expanded = vanilla + extra;
    if (!list.rows || list.capacity < expanded) {
        gate::Event("native settings: stock %d-row screen has capacity %d, needs %d", vanilla, list.capacity, expanded);
        return nullptr;
    }
    if (list.count != vanilla && list.count != expanded) return nullptr;
    list.count = expanded;
    list.navigationCount = expanded;
    return list.rows + vanilla;
}

// Rotate rows[first..last] right by k: the last k rows move to the front of the
// block, the rest move down. Whole 0x60-byte rows move, so each row keeps its
// own descriptors; the game's handlers for these rows take the row index from
// the caller (checked for each row that moves).
void RotateRows(Row* rows, int first, int last, int k) {
    const int n = last - first + 1;
    k %= n;
    if (k <= 0) return;
    alignas(Row) unsigned char held[sizeof(Row) * 32];   // 0.1.3.387: the Extra page moves 20 rows
    if (k > 32) return;
    std::memcpy(held, rows + last - k + 1, sizeof(Row) * k);
    std::memmove(rows + first + k, rows + first, sizeof(Row) * (n - k));
    std::memcpy(rows + first, held, sizeof(Row) * k);
}

RowList& ListOf(void* screen) { return *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset); }

// 0.1.3.375: Refresh Rate and Aspect Ratio sit right under Resolution. Added as
// rows 8 and 9, then moved to 2 and 3; the game's rows after Resolution move
// down two. A rebuild first puts them back where the game builds its rows.
void __fastcall BuildVisuals(void* screen, void*) {
    constexpr int expanded = kVisualsRows + kVisualsAdded;
    {
        auto& list = ListOf(screen);
        if (VisibleSlots(reinterpret_cast<uintptr_t>(screen)) == kVisualsRows && list.rows && list.count == expanded &&
            IsModeRow(list.rows[1]))
            RotateRows(list.rows, 1, expanded - 1, expanded - 1 - kVisualsAdded);   // left by two
    }
    visualsBuilder.thiscall<void>(screen);
    if (auto* rows = ExtensionRows(screen, kVisualsRows, kVisualsAdded)) {
        SetRefreshRow(rows[0]);
        SetAspectRow(rows[1]);
        const bool split = SplitResolutionRow(screen);
        Row* all = ListOf(screen).rows;
        RotateRows(all, 1, expanded - 1, kVisualsAdded);
        static bool logged = false;
        if (!logged) {
            gate::Event("native settings: Visuals rows added");
            if (settingsLog) {
                std::fprintf(settingsLog, "native settings: Visuals: Refresh Rate and Aspect Ratio rows added under Resolution, Resolution row %s\n",
                             split ? "split from them" : "left as the game's own (combined)");
                std::fflush(settingsLog);
            }
            logged = true;
        }
    }
}

#include "extra_tab.inc"
#include "extra_pages.inc"   // 0.1.3.387: the Extra page's rows, its sub pages and IsUnitedRow

// 0.1.3.375: the Controls page is the game's own 8 rows again. Opened as the
// Extra page (extra_tab.inc) it shows only United's rows: they are added after
// the game's 8, moved to the front, and the list is cut to the page's own rows.
// A rebuild first puts everything back where the game builds it.
// 0.1.3.387: always kExtraSlots rows (extra_pages.inc); the page shown fills the first ones.
// PC07 is built ahead of selection and reused. Save its stock descriptors in
// the reserved tail while Extra is active, and restore them for Controls.
void RestoreControlsRows(void* screen) {
    if (VisibleSlots(reinterpret_cast<uintptr_t>(screen)) != kControlsRows) return;
    auto& list = ListOf(screen);
    if (!list.rows || list.capacity < kControlsRows + kExtraSlots || !IsUnitedRow(list.rows[0])) return;
    std::memmove(list.rows, list.rows + kExtraSlots, kControlsRows * sizeof(Row));
    list.count = list.navigationCount = kControlsRows;
    if (extraScreen == reinterpret_cast<uintptr_t>(screen)) extraScreen = 0;
}

void ShowControlsPageRows(void* screen) {
    if (VisibleSlots(reinterpret_cast<uintptr_t>(screen)) != kControlsRows) return;
    if (!extraWanted.load()) {
        RestoreControlsRows(screen);
        return;
    }
    auto& list = ListOf(screen);
    if (!list.rows || list.capacity < kControlsRows + kExtraSlots) {
        if (settingsLog) {
            std::fprintf(settingsLog, "native settings: Extra rows unavailable (count %d, capacity %d)\n", list.count, list.capacity);
            std::fflush(settingsLog);
        }
        return;
    }
    if (!IsUnitedRow(list.rows[0])) {
        if (list.count != kControlsRows || list.navigationCount != kControlsRows) return;
        std::memmove(list.rows + kExtraSlots, list.rows, kControlsRows * sizeof(Row));
    }
    if (extraFresh.exchange(false)) extraPage = Page::Main;
    FillItems(extraPage);
    for (int i = 0; i < kExtraSlots; ++i) SetSlotRow(list.rows[i], i);
    list.count = list.navigationCount = itemCount;
    extraScreen = reinterpret_cast<uintptr_t>(screen);
    if (settingsLog) {
        std::fprintf(settingsLog, "native settings: Extra: Controls screen showing United's page %d (%d rows)\n", static_cast<int>(extraPage), itemCount);
        std::fflush(settingsLog);
    }
}

void __fastcall BuildControls(void* screen, void*) {
    RestoreControlsRows(screen);
    controlsBuilder.thiscall<void>(screen);
    ShowControlsPageRows(screen);
}

safetyhook::MidHook controlsOpenHook;
void OnControlsOpen(SafetyHookContext& ctx) {
    ShowControlsPageRows(reinterpret_cast<void*>(ctx.ecx));
}

void __fastcall BuildAudio(void* screen, void*) {
    audioBuilder.thiscall<void>(screen);
    if (auto* rows = ExtensionRows(screen, kAudioRows, std::size(kAudioOptions))) {
        for (size_t i = 0; i < std::size(kAudioOptions); ++i) kAudioOptions[i](rows[i]);
        static bool logged = false;
        if (!logged) {
            logged = true;
            ApplyMasterVolume(values[MasterVolume], "Audio page opened");
            if (settingsLog) {
                std::fprintf(settingsLog, "native settings: Audio: Master Volume row added\n");
                std::fflush(settingsLog);
            }
        }
    }
}

void SelectPromptBindings(SafetyHookContext& ctx) {
    // The native formatter is about to store its search mask in a temporary
    // visitor. Bits 1 and 2 resolve mouse and keyboard bindings. Bit 4 resolves
    // the action's authored controller label. The controller manager is read-only.
    constexpr uintptr_t keyboardMouse = 3, controller = 4;
    const int choice = promptDevice.load(std::memory_order_relaxed);
    if (choice == 1) ctx.eax = keyboardMouse;
    if (choice == 2) ctx.eax = controller;
}

// 0.1.3.374: Classic aiming is the default. The controls settings read
// Control.AimingPosition with a fallback of 1 (center), push 1 at 0x010B4EC1;
// the fallback becomes 0 (classic). A saved choice is still read as saved.
void PatchAimingDefault(FILE* log) {
    static const unsigned char kPush[] = {0x6A, 0x01, 0x68, 0x78, 0xE8, 0xB2, 0x01};   // push 1 / push "Control.AimingPosition"
    unsigned char now[sizeof(kPush)]{};
    const uintptr_t site = base + 0xCB4EC1;
    if (!Read(site, now, sizeof(now)) || std::memcmp(now, kPush, sizeof(now))) {
        std::fprintf(log, "native settings: aiming default NOT patched (bytes at 010B4EC1 differ)\n");
        return;
    }
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(site + 1), 1, PAGE_EXECUTE_READWRITE, &old)) {
        std::fprintf(log, "native settings: aiming default NOT patched (VirtualProtect error %lu)\n", GetLastError());
        return;
    }
    *reinterpret_cast<volatile unsigned char*>(site + 1) = 0x00;
    VirtualProtect(reinterpret_cast<void*>(site + 1), 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site + 1), 1);
    uintptr_t global = 0;
    int aiming = -1;
    if (Read(base + 0x1C212F0, &global, sizeof(global)) && global) Read(global + 0x88, &aiming, sizeof(aiming));
    std::fprintf(log, "native settings: aiming default is classic (Control.AimingPosition fallback 1 -> 0); current aiming %d (0 classic, 1 center, -1 not loaded yet)\n", aiming);
}

void Install(FILE* log, const std::string& ini) {
    settingsLog = log;
    LoadOptions(ini);
    InitExtraPages();   // 0.1.3.387: the files the Extra page's sub pages write, [DLC]
    PatchAimingDefault(log);
    InstallExtraTab(log);

    static const unsigned char kVisualsReserve[] = {0x51, 0xE8, 0x88, 0x82, 0xFE, 0xFF, 0x83, 0xC4, 0x14};
    static const unsigned char kControlsReserve[] = {0x51, 0xE8, 0x7B, 0x7A, 0xFE, 0xFF, 0x83, 0xC4, 0x14};
    static const unsigned char kVisualsBuild[] = {0x83, 0xEC, 0x50, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF1};
    static const unsigned char kControlsBuild[] = {0x83, 0xEC, 0x50, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9};
    static const unsigned char kPromptMask[] = {0x89, 0x44, 0x24, 0x2C, 0x8B, 0x45, 0x14, 0x89, 0x4C, 0x24, 0x30};
    promptHookReady = hook_site::InstallMid(log, "native settings prompt bindings", base + 0x37410,
                                           kPromptMask, sizeof(kPromptMask), SelectPromptBindings, promptMaskHook);
    viewportReady = InstallViewport(log);
    if (!viewportReady) return;
    if (hook_site::InstallMid(log, "native settings Visuals capacity", base + 0xCF0162,
                              kVisualsReserve, sizeof(kVisualsReserve), ReserveRows<kVisualsRows, kVisualsAdded>, visualsAllocation)) {
        hook_site::Install(log, "native settings Visuals rows", base + 0xCD5470,
                           kVisualsBuild, sizeof(kVisualsBuild), reinterpret_cast<void*>(BuildVisuals), visualsBuilder);
    }
    if (hook_site::InstallMid(log, "native settings Controls capacity", base + 0xCF096F,
                              kControlsReserve, sizeof(kControlsReserve), ReserveRows<kControlsRows, kExtraSlots>, controlsAllocation)) {
        static const unsigned char kControlsOpen[] = {0x56, 0x6A, 0x01, 0x6A, 0x00, 0x8B, 0xF1};
        if (hook_site::Install(log, "native settings Controls rows", base + 0xCD6BC0,
                               kControlsBuild, sizeof(kControlsBuild), reinterpret_cast<void*>(BuildControls), controlsBuilder))
            hook_site::InstallMid(log, "native settings Controls open", base + 0xCD7290,
                                  kControlsOpen, sizeof(kControlsOpen), OnControlsOpen, controlsOpenHook);
    }
    static const unsigned char kAudioReserve[] = {0x51, 0xE8, 0xA0, 0x83, 0xFE, 0xFF, 0x83, 0xC4, 0x14};
    static const unsigned char kAudioBuild[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x50};
    if (hook_site::InstallMid(log, "native settings Audio capacity", base + 0xCF004A,
                              kAudioReserve, sizeof(kAudioReserve), ReserveRows<kAudioRows, std::size(kAudioOptions)>, audioAllocation)) {
        hook_site::Install(log, "native settings Audio rows", base + 0xCD4E30,
                           kAudioBuild, sizeof(kAudioBuild), reinterpret_cast<void*>(BuildAudio), audioBuilder);
    }
}
}  // namespace native_settings
