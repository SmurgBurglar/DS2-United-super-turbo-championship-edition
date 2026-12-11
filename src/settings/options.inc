// Dead Space 2 United by Richard Hafer.
// Included by native_menu.inc within native_settings.
// 0.1.3.374: the Frame Rate Cap and Independent FPS rows are gone (the mod no
// longer caps or re-paces frames); Visuals gets a Refresh Rate row instead
// (display_mode.inc) and Audio a Master Volume row.

enum Setting { QuickTurn, QuickTurnButton, PromptDevice, MasterVolume, SettingCount };

const char* const kDevices[] = {"Automatic", "Keyboard / Mouse", "Controller"};
constexpr int kVolumeStep = 5;

struct Option {
    const char* label;
    const char* section;
    const char* key;
    int fallback;
    int maximum;
};
constexpr Option kOptions[] = {
    {"Aimed Quick Turn", "Controls", "QuickTurn", 0, 4},
    {"Quick Turn Button", "Controls", "QuickTurnButton", 0, 3},
    {"UI Button Prompts", "Controls", "UIInputDevice", 0, 2},
    {"Master Volume", "Audio", "MasterVolume", 100, 100}
};

// The game creates and owns these rows. The native formatter reads the value
// descriptor, and the left/right handler calls the action descriptor.
using Action = void (__cdecl*)(void*, int, int);
using ValueText = const char* (__cdecl*)(void*, int, int);
struct Row {
    const char* label;
    int value;
    uint8_t cycle;
    uint8_t beforeAction[0x37];
    Action action;
    uint8_t beforeText[0x18];
    ValueText text;
};
static_assert(sizeof(Row) == 0x60 && offsetof(Row, action) == 0x40 && offsetof(Row, text) == 0x5C);
std::string unitedPath;
settings_ini::Watch unitedWatch;
int values[SettingCount]{};
std::atomic<int> promptDevice{0};
bool promptHookReady = false;
char volumeText[16]{};
FILE* settingsLog = nullptr;

void ApplyQuickTurn() {
    using namespace settings_quick_turn;
    player_controls::SetQuickTurn(static_cast<Mode>(values[QuickTurn]),
                                  static_cast<Trigger>(values[QuickTurnButton]));
}

void ApplyMasterVolume(int percent, const char* why);   // master_volume.inc

template<Setting setting>
const char* __cdecl DisplayValue(void*, int, int) {
    if constexpr (setting == QuickTurn) {
        return settings_quick_turn::kModeLabels[values[setting]];
    } else if constexpr (setting == QuickTurnButton) {
        return settings_quick_turn::kTriggerLabels[values[setting]];
    } else if constexpr (setting == MasterVolume) {
        std::snprintf(volumeText, sizeof(volumeText), "%02d", values[setting]);
        return volumeText;
    } else {
        return promptHookReady ? kDevices[values[setting]] : "Unavailable";
    }
}

template<Setting setting>
void __cdecl ChangeValue(void* descriptor, int, int direction) {
    if constexpr (setting == PromptDevice) {
        if (!promptHookReady) return;
    }
    const auto& option = kOptions[setting];
    const bool left = direction == 2;
    const int old = values[setting];
    int next;
    if constexpr (setting == MasterVolume)
        next = std::clamp(old + (left ? -kVolumeStep : kVolumeStep), 0, option.maximum);   // a slider: stops at the ends
    else
        next = (old + (left ? option.maximum : 1)) % (option.maximum + 1);
    if (next == old) return;
    const int saved = setting == QuickTurn ? settings_quick_turn::kModes[next] : next;
    char value[12];
    std::snprintf(value, sizeof(value), "%d", saved);
    if (!WritePrivateProfileStringA(option.section, option.key, value, unitedPath.c_str())) {
        gate::Event("native settings: failed to save %s (Win32 error %lu)", option.key, GetLastError());
        return;
    }
    values[setting] = next;
    if constexpr (setting == QuickTurn || setting == QuickTurnButton) ApplyQuickTurn();
    if constexpr (setting == PromptDevice) promptDevice.store(next, std::memory_order_relaxed);
    if constexpr (setting == MasterVolume) ApplyMasterVolume(next, "menu");
    auto* row = reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28);
    row->value = next;
    gate::Event("native settings: %s=%d", option.key, saved);
}

template<Setting setting>
void SetRow(Row& row) {
    row.label = kOptions[setting].label;
    row.value = values[setting];
    row.cycle = 1;
    row.action = ChangeValue<setting>;
    row.text = DisplayValue<setting>;
}

using RowSetup = void (*)(Row&);
constexpr RowSetup kControlsOptions[] = {SetRow<QuickTurn>, SetRow<QuickTurnButton>, SetRow<PromptDevice>};
constexpr RowSetup kAudioOptions[] = {SetRow<MasterVolume>};

void ReadOptions() {
    const int oldVolume = values[MasterVolume];
    for (int i = 0; i < SettingCount; ++i) {
        const auto& option = kOptions[i];
        const auto value = static_cast<int>(GetPrivateProfileIntA(option.section, option.key, option.fallback, unitedPath.c_str()));
        if (i == QuickTurn) values[i] = static_cast<int>(settings_quick_turn::ReadMode(value));
        else if (i == QuickTurnButton) values[i] = static_cast<int>(settings_quick_turn::ReadTrigger(value));
        else values[i] = std::clamp(value, 0, option.maximum);
    }
    ApplyQuickTurn();
    promptDevice.store(values[PromptDevice], std::memory_order_relaxed);
    if (values[MasterVolume] != oldVolume) ApplyMasterVolume(values[MasterVolume], "INI");
}

void LoadOptions(const std::string& ini) {
    unitedPath = ini;
    unitedWatch.Start(ini.c_str());
    values[MasterVolume] = -1;   // so the first read applies it
    ReadOptions();
    char retiredValue[12];
    if (GetPrivateProfileStringA("Controls", "InputDevice", "", retiredValue, sizeof(retiredValue), unitedPath.c_str()))
        WritePrivateProfileStringA("Controls", "InputDevice", nullptr, unitedPath.c_str());
}

// The caller also refreshes the runtime features stored in DS2United.ini.
bool ReloadOptions(DWORD now) {
    if (!unitedWatch.Changed(unitedPath.c_str(), now)) return false;
    ReadOptions();
    return true;
}
