// Dead Space 2 United by Richard Hafer.
// Included by native_menu.inc within native_settings.

enum Setting { FrameCap, IndependentRate, QuickTurn, QuickTurnButton, PromptDevice, SettingCount };

constexpr int kFrameRates[] = {0, 30, 60, 90, 120, 144, 165, 180, 200, 240};
const char* const kOnOff[] = {"Off", "On"};
const char* const kDevices[] = {"Automatic", "Keyboard / Mouse", "Controller"};

struct Option {
    const char* label;
    const char* section;
    const char* key;
    int fallback;
    int maximum;
    bool displayFile;
};
constexpr Option kOptions[] = {
    {"Frame Rate Cap", "DS2Randomizer", "FpsCap", 60, 240, true},
    {"Independent FPS (Restart)", "Display", "IndependentFrameRate", 0, 1, true},
    {"Aimed Quick Turn", "Controls", "QuickTurn", 0, 4, false},
    {"Quick Turn Button", "Controls", "QuickTurnButton", 0, 2, false},
    {"UI Button Prompts", "Controls", "UIInputDevice", 0, 2, false}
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
std::string unitedPath, randomizerPath;
settings_ini::Watch unitedWatch, randomizerWatch;
int values[SettingCount]{};
std::atomic<int> promptDevice{0};
bool promptHookReady = false;
char fpsText[16]{};

void ApplyQuickTurn() {
    using namespace settings_quick_turn;
    player_controls::SetQuickTurn(static_cast<Mode>(values[QuickTurn]),
                                  static_cast<Trigger>(values[QuickTurnButton]));
}

const char* Path(const Option& option) {
    return option.displayFile ? randomizerPath.c_str() : unitedPath.c_str();
}

void FormatFrameRate() {
    if (values[FrameCap])
        std::snprintf(fpsText, sizeof(fpsText), "%d FPS", values[FrameCap]);
    else
        std::snprintf(fpsText, sizeof(fpsText), "Unlimited");
}

template<Setting setting>
const char* __cdecl DisplayValue(void*, int, int) {
    if constexpr (setting == FrameCap) {
        return fpsText;
    } else if constexpr (setting == IndependentRate) {
        return kOnOff[values[setting]];
    } else if constexpr (setting == QuickTurn) {
        return settings_quick_turn::kModeLabels[values[setting]];
    } else if constexpr (setting == QuickTurnButton) {
        return settings_quick_turn::kTriggerLabels[values[setting]];
    } else {
        return promptHookReady ? kDevices[values[setting]] : "Unavailable";
    }
}

int NextFrameRate(int current, bool left) {
    if (left) {
        for (int index = static_cast<int>(std::size(kFrameRates)) - 1; index >= 0; --index)
            if (kFrameRates[index] < current) return kFrameRates[index];
        return kFrameRates[std::size(kFrameRates) - 1];
    }
    for (const int rate : kFrameRates)
        if (rate > current) return rate;
    return kFrameRates[0];
}

template<Setting setting>
void __cdecl ChangeValue(void* descriptor, int, int direction) {
    if constexpr (setting == PromptDevice) {
        if (!promptHookReady) return;
    }
    const auto& option = kOptions[setting];
    const bool left = direction == 2;
    const int old = values[setting];
    const int next = setting == FrameCap ? NextFrameRate(old, left)
                                        : (old + (left ? option.maximum : 1)) % (option.maximum + 1);
    const int saved = setting == QuickTurn ? settings_quick_turn::kModes[next] : next;
    char value[12];
    std::snprintf(value, sizeof(value), "%d", saved);
    if (!WritePrivateProfileStringA(option.section, option.key, value, Path(option))) {
        gate::Event("native settings: failed to save %s (Win32 error %lu)", option.key, GetLastError());
        return;
    }
    values[setting] = next;
    if constexpr (setting == FrameCap) FormatFrameRate();
    if constexpr (setting == QuickTurn || setting == QuickTurnButton) ApplyQuickTurn();
    if constexpr (setting == PromptDevice) promptDevice.store(next, std::memory_order_relaxed);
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
constexpr RowSetup kVisualsOptions[] = {SetRow<FrameCap>, SetRow<IndependentRate>};
constexpr RowSetup kControlsOptions[] = {SetRow<QuickTurn>, SetRow<QuickTurnButton>, SetRow<PromptDevice>};

void ReadOptions(bool displayFile) {
    for (int i = 0; i < SettingCount; ++i) {
        const auto& option = kOptions[i];
        if (option.displayFile != displayFile) continue;
        const auto value = static_cast<int>(GetPrivateProfileIntA(option.section, option.key, option.fallback, Path(option)));
        if (i == QuickTurn) values[i] = static_cast<int>(settings_quick_turn::ReadMode(value));
        else if (i == QuickTurnButton) values[i] = static_cast<int>(settings_quick_turn::ReadTrigger(value));
        else values[i] = std::clamp(value, 0, option.maximum);
    }
    if (displayFile) {
        if (values[FrameCap] && values[FrameCap] < 30) values[FrameCap] = 30;
        FormatFrameRate();
    } else {
        ApplyQuickTurn();
        promptDevice.store(values[PromptDevice], std::memory_order_relaxed);
    }
}

void LoadOptions(const std::string& ini, const std::string& randomizerIni) {
    unitedPath = ini;
    randomizerPath = randomizerIni;
    unitedWatch.Start(ini.c_str());
    randomizerWatch.Start(randomizerIni.c_str());
    ReadOptions(true);
    ReadOptions(false);
    char retiredValue[12];
    if (GetPrivateProfileStringA("Controls", "InputDevice", "", retiredValue, sizeof(retiredValue), unitedPath.c_str()))
        WritePrivateProfileStringA("Controls", "InputDevice", nullptr, unitedPath.c_str());
}

// The caller also refreshes the runtime features stored in DS2United.ini.
bool ReloadOptions(DWORD now) {
    if (randomizerWatch.Changed(randomizerPath.c_str(), now)) ReadOptions(true);
    if (!unitedWatch.Changed(unitedPath.c_str(), now)) return false;
    ReadOptions(false);
    return true;
}
