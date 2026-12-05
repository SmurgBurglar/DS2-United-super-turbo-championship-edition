// Dead Space 2 United by Richard Hafer.
#include "viewport.h"

namespace gamemode::native { bool SettingsMenuExpanded(); }

namespace native_settings {
#include "options.inc"

constexpr int kVisualsRows = 7, kControlsRows = 8;
constexpr int kVisualsMovieExtra = 2, kControlsMovieExtra = 3;   // tools/build_settings_menus.py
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
#include "display_mode_probe.inc"

safetyhook::InlineHook visualsBuilder, controlsBuilder;
safetyhook::MidHook visualsAllocation, controlsAllocation, promptMaskHook;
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
    if (vtable != base + 0x177BAE8 && vtable != base + 0x177BC58) return 0;
    char id[4]{};
    if (!Read(screen + kScreenNameOffset, id, sizeof(id))) return 0;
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
    const int extra = stock == kVisualsRows ? kVisualsMovieExtra : kControlsMovieExtra;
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
    const bool labelOnly = VisibleSlots(screen) == kVisualsRows ? (slot == 4 || slot == 5) : slot == 7;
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

int __fastcall SelectRow(void* iterator, void*, int logical) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(iterator);
    const auto before = WindowFor(address);
    if (!before.size) return selectRowHook.thiscall<int>(iterator, logical);
    const auto& rows = *reinterpret_cast<const RowList*>(address - kIteratorOffset + kRowListOffset);
    if (logical < 0 || logical >= rows.count) return 1;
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

void __fastcall BuildVisuals(void* screen, void*) {
    visualsBuilder.thiscall<void>(screen);
    ProbeVisualRows(screen);
    if (auto* rows = ExtensionRows(screen, kVisualsRows, std::size(kVisualsOptions))) {
        for (size_t i = 0; i < std::size(kVisualsOptions); ++i) kVisualsOptions[i](rows[i]);
        static bool logged = false;
        if (!logged) {
            gate::Event("native settings: Visuals rows added");
            logged = true;
        }
    }
}

void __fastcall BuildControls(void* screen, void*) {
    controlsBuilder.thiscall<void>(screen);
    if (auto* rows = ExtensionRows(screen, kControlsRows, std::size(kControlsOptions))) {
        for (size_t i = 0; i < std::size(kControlsOptions); ++i) kControlsOptions[i](rows[i]);
        static bool logged = false;
        if (!logged) {
            gate::Event("native settings: Controls rows added");
            logged = true;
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

void Install(FILE* log, const std::string& ini, const std::string& randomizerIni) {
    LoadOptions(ini, randomizerIni);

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
                              kVisualsReserve, sizeof(kVisualsReserve), ReserveRows<kVisualsRows, std::size(kVisualsOptions)>, visualsAllocation)) {
        hook_site::Install(log, "native settings Visuals rows", base + 0xCD5470,
                           kVisualsBuild, sizeof(kVisualsBuild), reinterpret_cast<void*>(BuildVisuals), visualsBuilder);
    }
    if (hook_site::InstallMid(log, "native settings Controls capacity", base + 0xCF096F,
                              kControlsReserve, sizeof(kControlsReserve), ReserveRows<kControlsRows, std::size(kControlsOptions)>, controlsAllocation)) {
        hook_site::Install(log, "native settings Controls rows", base + 0xCD6BC0,
                           kControlsBuild, sizeof(kControlsBuild), reinterpret_cast<void*>(BuildControls), controlsBuilder);
    }
}
}  // namespace native_settings
