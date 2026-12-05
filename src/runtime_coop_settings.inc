// Dead Space 2 United by Richard Hafer.
namespace native_settings {
enum Setting { FrameCap, IndependentRate, QuickTurn, PromptDevice, SettingCount };

constexpr int kVisualsRows = 7, kControlsRows = 8;
constexpr int kVisualsAdded = 2, kControlsAdded = 2;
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
    {"Frame Rate Cap (Restart)", "DS2Randomizer", "FpsCap", 60, 240, true},
    {"Independent FPS (Restart)", "Display", "IndependentFrameRate", 0, 1, true},
    {"Aimed Quick Turn (Restart)", "Controls", "QuickTurn", 0, 1, false},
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
struct RowList {
    Row* rows;
    int count, capacity, navigationCount;
};

safetyhook::InlineHook visualsBuilder, controlsBuilder;
safetyhook::MidHook visualsAllocation, controlsAllocation, promptMaskHook;
std::string unitedPath, randomizerPath;
int values[SettingCount]{};
std::atomic<int> promptDevice{0};
bool promptHookReady = false;
char fpsText[16]{};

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
    } else if constexpr (setting == IndependentRate || setting == QuickTurn) {
        return kOnOff[values[setting]];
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
    char value[12];
    std::snprintf(value, sizeof(value), "%d", next);
    if (!WritePrivateProfileStringA(option.section, option.key, value, Path(option))) {
        gate::Event("native settings: failed to save %s (Win32 error %lu)", option.key, GetLastError());
        return;
    }
    values[setting] = next;
    if constexpr (setting == FrameCap) FormatFrameRate();
    if constexpr (setting == PromptDevice) promptDevice.store(next, std::memory_order_relaxed);
    auto* row = reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28);
    row->value = next;
    gate::Event("native settings: %s=%d", option.key, next);
}

template<Setting setting>
void SetRow(Row& row) {
    row.label = kOptions[setting].label;
    row.value = values[setting];
    row.cycle = 1;
    row.action = ChangeValue<setting>;
    row.text = DisplayValue<setting>;
}

template<int vanilla, int extra>
void ReserveRows(SafetyHookContext& ctx) {
    // Constructors have just pushed the requested capacity. Only increase
    // capacity here. The row count remains vanilla until the builder succeeds.
    auto* wanted = reinterpret_cast<int*>(ctx.esp);
    if (*wanted == vanilla) *wanted = vanilla + extra;
}

Row* ExtensionRows(void* screen, int vanilla, int extra) {
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + 0x220);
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
    if (auto* rows = ExtensionRows(screen, kVisualsRows, kVisualsAdded)) {
        SetRow<FrameCap>(rows[0]);
        SetRow<IndependentRate>(rows[1]);
        static bool logged = false;
        if (!logged) {
            gate::Event("native settings: Visuals rows added");
            logged = true;
        }
    }
}

void __fastcall BuildControls(void* screen, void*) {
    controlsBuilder.thiscall<void>(screen);
    if (auto* rows = ExtensionRows(screen, kControlsRows, kControlsAdded)) {
        SetRow<QuickTurn>(rows[0]);
        SetRow<PromptDevice>(rows[1]);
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
    unitedPath = ini;
    randomizerPath = randomizerIni;
    for (int i = 0; i < SettingCount; ++i) {
        const auto& option = kOptions[i];
        const auto value = static_cast<int>(GetPrivateProfileIntA(option.section, option.key, option.fallback, Path(option)));
        values[i] = std::clamp(value, 0, option.maximum);
    }
    if (values[FrameCap] && values[FrameCap] < 30) values[FrameCap] = 30;
    FormatFrameRate();
    promptDevice.store(values[PromptDevice], std::memory_order_relaxed);

    char retiredValue[12];
    if (GetPrivateProfileStringA("Controls", "InputDevice", "", retiredValue, sizeof(retiredValue), unitedPath.c_str()))
        WritePrivateProfileStringA("Controls", "InputDevice", nullptr, unitedPath.c_str());

    static const unsigned char kVisualsReserve[] = {0x51, 0xE8, 0x88, 0x82, 0xFE, 0xFF, 0x83, 0xC4, 0x14};
    static const unsigned char kControlsReserve[] = {0x51, 0xE8, 0x7B, 0x7A, 0xFE, 0xFF, 0x83, 0xC4, 0x14};
    static const unsigned char kVisualsBuild[] = {0x83, 0xEC, 0x50, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF1};
    static const unsigned char kControlsBuild[] = {0x83, 0xEC, 0x50, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9};
    static const unsigned char kPromptMask[] = {0x89, 0x44, 0x24, 0x2C, 0x8B, 0x45, 0x14, 0x89, 0x4C, 0x24, 0x30};
    promptHookReady = hook_site::InstallMid(log, "native settings prompt bindings", base + 0x37410,
                                           kPromptMask, sizeof(kPromptMask), SelectPromptBindings, promptMaskHook);
    if (hook_site::InstallMid(log, "native settings Visuals capacity", base + 0xCF0162,
                              kVisualsReserve, sizeof(kVisualsReserve), ReserveRows<kVisualsRows, kVisualsAdded>, visualsAllocation)) {
        hook_site::Install(log, "native settings Visuals rows", base + 0xCD5470,
                           kVisualsBuild, sizeof(kVisualsBuild), reinterpret_cast<void*>(BuildVisuals), visualsBuilder);
    }
    if (hook_site::InstallMid(log, "native settings Controls capacity", base + 0xCF096F,
                              kControlsReserve, sizeof(kControlsReserve), ReserveRows<kControlsRows, kControlsAdded>, controlsAllocation)) {
        hook_site::Install(log, "native settings Controls rows", base + 0xCD6BC0,
                           kControlsBuild, sizeof(kControlsBuild), reinterpret_cast<void*>(BuildControls), controlsBuilder);
    }
}
}  // namespace native_settings
