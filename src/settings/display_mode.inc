// Dead Space 2 United by Richard Hafer.
// 0.1.3.374: the Visuals page's Resolution row is split in two. The game keeps
// one list of display modes in its video settings object (the global at
// 0x020212F0, +0x30): +0x44 the selected index, +0x74 the table (12 bytes per
// mode: width, height, refresh), +0x78 the count. Its own row steps through
// that list with "%u x %u , %uHz" (handler 0x010C7230, formatter 0x01098E20)
// and selects with the setter 0x01097380, which copies the mode into the
// pending width/height/refresh the game applies as usual. Here row 1 shows the
// resolution only and steps between sizes, and a Refresh Rate row (the first
// row United adds to Visuals) steps between the rates of the current size; both
// select through that same setter. Nothing is written unless the table checks out.
#include "../native_settings_displaymode.h"

constexpr uintptr_t kVideoSettingsGlobal = 0x1C212F0;   // 0x020212F0
constexpr uintptr_t kModeSetter = 0xC97380;              // 0x01097380, thiscall(settings, index)
constexpr uintptr_t kRowChanged = 0xC98AC0;              // 0x01098AC0, thiscall(screen, row, direction): the arrow animation
constexpr uintptr_t kResolutionLabel = 0x17795B4;        // "$UIMenu_Resolution_lc"
constexpr int kMaxModes = 256;

void* visualsScreen = nullptr;
int refreshRowIndex = -1;
char resolutionText[32]{}, refreshText[24]{};

struct ModeTable {
    uintptr_t settings = 0;
    int count = 0, index = -1;
    settings_display::Mode modes[kMaxModes];
};

bool ReadModes(ModeTable& table) {
    uintptr_t global = 0, entries = 0;
    if (!Read(base + kVideoSettingsGlobal, &global, sizeof(global)) || !global) return false;
    table.settings = global + 0x30;
    if (!Read(global + 0x74, &entries, sizeof(entries)) || !entries) return false;
    if (!Read(global + 0x78, &table.count, sizeof(table.count)) || table.count < 1 || table.count > kMaxModes) return false;
    if (!Read(global + 0x44, &table.index, sizeof(table.index)) || table.index < 0 || table.index >= table.count) return false;
    if (!Read(entries, table.modes, sizeof(table.modes[0]) * table.count)) return false;
    for (int i = 0; i < table.count; ++i)
        if (!settings_display::Plausible(table.modes[i])) return false;
    return true;
}

bool SetterLooksRight() {
    // mov eax,[ecx+0x48] / mov edx,[esp+4] / dec eax / test edx,edx
    static const unsigned char kSetter[] = {0x8B, 0x41, 0x48, 0x8B, 0x54, 0x24, 0x04, 0x48, 0x85, 0xD2};
    unsigned char now[sizeof(kSetter)]{};
    return Read(base + kModeSetter, now, sizeof(now)) && !std::memcmp(now, kSetter, sizeof(now));
}

const char* __cdecl ResolutionValue(void*, int, int) {
    static ModeTable table;
    if (!ReadModes(table)) return "-";
    const auto& m = table.modes[table.index];
    std::snprintf(resolutionText, sizeof(resolutionText), "%u x %u", m.width, m.height);
    return resolutionText;
}

const char* __cdecl RefreshValue(void*, int, int) {
    static ModeTable table;
    if (!ReadModes(table)) return "-";
    std::snprintf(refreshText, sizeof(refreshText), "%u Hz", table.modes[table.index].refresh);
    return refreshText;
}

void StepMode(void* descriptor, int direction, bool refresh) {
    static ModeTable table;
    if (!ReadModes(table) || !SetterLooksRight()) {
        static int failed = 0;
        if (failed++ < 5 && settingsLog) {
            std::fprintf(settingsLog, "native settings: %s row: the mode table or setter did not check out, nothing changed\n",
                         refresh ? "Refresh Rate" : "Resolution");
            std::fflush(settingsLog);
        }
        return;
    }
    const bool left = direction == 2;
    const int next = refresh ? settings_display::StepRefresh(table.modes, table.count, table.index, left)
                             : settings_display::StepResolution(table.modes, table.count, table.index, left);
    if (next == table.index) return;
    using Setter = void (__thiscall*)(uintptr_t, int);
    reinterpret_cast<Setter>(base + kModeSetter)(table.settings, next);
    auto* row = reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28);
    row->value = next;
    const auto& was = table.modes[table.index];
    const auto& now = table.modes[next];
    if (settingsLog) {
        std::fprintf(settingsLog, "native settings: %s: %u x %u @ %u Hz -> %u x %u @ %u Hz (mode %d of %d)\n",
                     refresh ? "Refresh Rate" : "Resolution", was.width, was.height, was.refresh,
                     now.width, now.height, now.refresh, next + 1, table.count);
        std::fflush(settingsLog);
    }
    // The other half's text changed too: give its row the new index and redraw it.
    void* const screen = visualsScreen;
    if (!screen) return;
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    if (!list.rows || refreshRowIndex < 0 || refreshRowIndex >= list.count) return;
    const int other = refresh ? 0 : refreshRowIndex;
    if (row != list.rows + (refresh ? refreshRowIndex : 0)) return;   // not this screen's row
    list.rows[other].value = next;
    UpdateRow(static_cast<uint8_t*>(screen) + kIteratorOffset, nullptr, other, 1);
    if (!refresh) {
        using Changed = void (__thiscall*)(void*, int, int);
        reinterpret_cast<Changed>(base + kRowChanged)(screen, 0, direction);
    }
}

void __cdecl ResolutionChange(void* descriptor, int, int direction) { StepMode(descriptor, direction, false); }
void __cdecl RefreshChange(void* descriptor, int, int direction) { StepMode(descriptor, direction, true); }

void SetRefreshRow(Row& row) {
    static ModeTable table;
    row.label = "Refresh Rate";
    row.value = ReadModes(table) ? table.index : 0;
    row.cycle = 1;
    row.action = RefreshChange;
    row.text = RefreshValue;
}

// Called after the game built its Visuals rows: row 1 becomes Resolution only.
bool SplitResolutionRow(void* screen, int refreshIndex) {
    visualsScreen = screen;
    refreshRowIndex = refreshIndex;
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    static ModeTable table;
    const bool tableOk = ReadModes(table);
    const bool labelOk = list.rows && list.count > 0 &&
                         reinterpret_cast<uintptr_t>(list.rows[0].label) == base + kResolutionLabel;
    static bool logged = false;
    if (!logged && settingsLog) {
        logged = true;
        std::fprintf(settingsLog, "native settings: Visuals: resolution row %s, mode table %s (%d modes, current %d: %u x %u @ %u Hz), setter %s\n",
                     labelOk ? "found" : "NOT found", tableOk ? "ok" : "NOT ok", tableOk ? table.count : 0,
                     tableOk ? table.index + 1 : 0, tableOk ? table.modes[table.index].width : 0u,
                     tableOk ? table.modes[table.index].height : 0u, tableOk ? table.modes[table.index].refresh : 0u,
                     SetterLooksRight() ? "ok" : "NOT ok");
        std::fflush(settingsLog);
    }
    if (!labelOk || !tableOk || !SetterLooksRight()) return false;
    list.rows[0].action = ResolutionChange;
    list.rows[0].text = ResolutionValue;
    return true;
}
