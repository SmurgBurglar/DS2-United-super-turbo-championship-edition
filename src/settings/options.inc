// Dead Space 2 United by Richard Hafer.
// Included by native_menu.inc within native_settings.
// 0.1.3.374: the Frame Rate Cap and Independent FPS rows are gone (the mod no
// longer caps or re-paces frames); Visuals gets a Refresh Rate row instead
// (display_mode.inc) and Audio a Master Volume row.

// 0.1.3.387: the Extra page's switches: Random QTEs (the grab prompt), the Rivet Gun's shotgun
// alt fire and the Detonator's proximity-mine alt fire (extra_pages.inc).
// 0.1.3.461: QTE Buttons, how many buttons a grab asks for in a row ([Gameplay] GrabPromptButtons, 1-5).
enum Setting { QuickTurn, QuickTurnButton, PromptDevice, MasterVolume, RandomQte, RivetShotgun, DetonatorMines, QteButtons, ButtonIcons, SettingCount };

// 0.1.3.473 (the user, 16.12.: "the controller ui option shoild be moved and merged with the
// option in controls"): the Extra page's Button Icons row (PC / Xbox / PS3) is gone; the Controls
// page's UI Button Prompts row is the one row now: Automatic (UIInputDevice 0), PC (UIInputDevice
// 1), Xbox and PS3 (UIInputDevice 2 with [Menu] ButtonPrompts xbox / ps3).
const char* const kDevices[] = {"Automatic", "PC", "Xbox", "PS3"};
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
    {"UI Button Prompts", "Controls", "UIInputDevice", 0, 3},   // 0.1.3.473: merged with Button Icons (Automatic / PC / Xbox / PS3)
    {"Master Volume", "Audio", "MasterVolume", 100, 100},
    {"Random QTEs", "Gameplay", "GrabPrompt", 1, 1},
    {"Rivet Gun Shotgun", "Loadout", "RivetShotgun", 1, 1},
    {"Detonator Proximity Mines", "Loadout", "DetonatorProximityMines", 1, 1},
    {"QTE Buttons", "Gameplay", "GrabPromptButtons", grab_sequence::kDefaultButtons, grab_sequence::kMaxButtons},
    {"Button Icons", "Menu", "ButtonPrompts", 2, 2}   // 0.1.3.463: no key of its own (IconsFromFile)
};
static_assert(std::size(kOptions) == SettingCount);
const char* const kOnOff[] = {"Off", "On"};

// Read by the alt-fire modules (runtime_rivet_shotgun.inc, runtime_detonator_mines.inc), which
// coop_plugin.cpp includes after this file: off leaves that alt fire as the game has it.
std::atomic<bool> rivetShotgunOn{true}, detonatorMinesOn{true};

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

// 0.1.3.463 (the user, 15.12.: "make ui button option PC, XBOX, PLAYSTATION"): the Extra page's
// Button Icons row. PC = the keyboard and mouse prompts ([Controls] UIInputDevice=1, as the
// Controls page's UI Button Prompts row sets it); Xbox and PS3 = the controller prompts
// (UIInputDevice=2) with [Menu] ButtonPrompts=xbox or ps3. The row has no key of its own: it shows
// what those two keys hold (UIInputDevice 1 -> PC, else ButtonPrompts), so it, the Controls row
// and the file never disagree. A change counts at once: the prompt device through the prompt
// binding hook, the icon set through the live switch (overlay::buttonswap::Choose, F11's way;
// needs randomizer\ds2coop_buttons.bin, built only with the PS3 copy). The next start reads
// ButtonPrompts as before. Greppable: "native settings: Button Icons".
const char* const kIcons[] = {"PC", "Xbox", "PS3"};
int iconsApplied = -1;   // the value the live switch last got (-1: none yet; the game start picks its own set)
int IconsFromFile() {
    if (values[PromptDevice] == 1) return 0;
    char prompts[16]{};
    GetPrivateProfileStringA("Menu", "ButtonPrompts", "ps3", prompts, sizeof(prompts), unitedPath.c_str());
    return _stricmp(prompts, "ps3") ? 1 : 2;
}
void ApplyIcons() {
    const int v = values[ButtonIcons];
    if (iconsApplied < 0 || v == iconsApplied) { iconsApplied = v; return; }   // the start, or nothing new (an INI reload)
    iconsApplied = v;
    if (v == 0) return;   // PC: the keyboard prompts; the controller set stays as it is
    const int set = v == 2 ? 1 : 0;   // ds2coop_buttons.bin: 0 xbox, 1 ps3
    const char* why = overlay::buttonswap::Choose(set);
    gate::Event("native settings: Button Icons %s: %s", kIcons[v], why);
}
char volumeText[16]{}, qteButtonsText[8]{};
FILE* settingsLog = nullptr;

// 0.1.3.399 (the user, 12.12.: the Rivet Gun and Detonator switches "work but causes a moment of
// lag a second after toggling"): every write to DS2United.ini was seen a second later by the
// file watch (ReloadOptions), which reads the HUD, markers, voices, regen, bot and Line Gun
// settings again (coop::Poll). A row that applies its own change writes through this: when the
// file was as last seen before the write, the watch takes the new file as seen. A change made
// in the file by hand before it still counts.
bool WriteUnited(const char* section, const char* key, const char* value) {
    const bool asSeen = unitedWatch.Same(unitedPath.c_str());
    if (!WritePrivateProfileStringA(section, key, value, unitedPath.c_str())) return false;
    if (asSeen) unitedWatch.Start(unitedPath.c_str());
    return true;
}

void ApplyQuickTurn() {
    using namespace settings_quick_turn;
    player_controls::SetQuickTurn(static_cast<Mode>(values[QuickTurn]),
                                  static_cast<Trigger>(values[QuickTurnButton]));
}

void ApplyMasterVolume(int percent, const char* why);   // master_volume.inc

void ApplySetting(int setting) {
    if (setting == QuickTurn || setting == QuickTurnButton) ApplyQuickTurn();
    else if (setting == PromptDevice) promptDevice.store(values[setting] >= 2 ? 2 : values[setting], std::memory_order_relaxed);   // 0.1.3.473: Xbox and PS3 are both the controller device
    else if (setting == RandomQte) grab_prompt::enabled = values[setting] != 0;
    else if (setting == RivetShotgun) rivetShotgunOn.store(values[setting] != 0, std::memory_order_relaxed);
    else if (setting == DetonatorMines) detonatorMinesOn.store(values[setting] != 0, std::memory_order_relaxed);
    else if (setting == QteButtons) grab_prompt::buttons = grab_sequence::ClampButtons(values[setting]);   // the next grab
    else if (setting == ButtonIcons) ApplyIcons();
}

const char* SettingText(int setting) {
    switch (setting) {
    case QuickTurn: return settings_quick_turn::kModeLabels[values[setting]];
    case QuickTurnButton: return settings_quick_turn::kTriggerLabels[values[setting]];
    case MasterVolume:
        std::snprintf(volumeText, sizeof(volumeText), "%02d", values[setting]);
        return volumeText;
    case PromptDevice: return promptHookReady ? kDevices[values[setting]] : "Unavailable";
    case QteButtons:
        std::snprintf(qteButtonsText, sizeof(qteButtonsText), "%d", values[setting]);
        return qteButtonsText;
    case ButtonIcons: return kIcons[values[setting]];
    default: return kOnOff[values[setting] ? 1 : 0];
    }
}

// Left (direction 2) or right on a setting's row; the row's value follows.
void ChangeSetting(int setting, void* descriptor, int direction) {
    if (setting == PromptDevice && !promptHookReady) return;
    const auto& option = kOptions[setting];
    const bool left = direction == 2;
    const int old = values[setting];
    int next;
    if (setting == MasterVolume)
        next = std::clamp(old + (left ? -kVolumeStep : kVolumeStep), 0, option.maximum);   // a slider: stops at the ends
    else if (setting == QteButtons)
        next = old <= 1 && left ? option.maximum : (old >= option.maximum && !left ? 1 : old + (left ? -1 : 1));   // 1..5, round
    else
        next = (old + (left ? option.maximum : 1)) % (option.maximum + 1);
    if (next == old) return;
    if (setting == PromptDevice) {   // 0.1.3.473: the merged row writes two keys, like Button Icons did
        const char* device = next == 0 ? "0" : next == 1 ? "1" : "2";
        if (!WriteUnited("Controls", "UIInputDevice", device) || (next >= 2 && !WriteUnited("Menu", "ButtonPrompts", next == 2 ? "xbox" : "ps3"))) {
            gate::Event("native settings: failed to save UI Button Prompts (Win32 error %lu)", GetLastError());
            return;
        }
        values[setting] = next;
        values[ButtonIcons] = IconsFromFile();
        ApplySetting(setting);
        ApplyIcons();
        reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28)->value = next;
        gate::Event("native settings: UI Button Prompts=%s (UIInputDevice=%s%s%s)", kDevices[next], device, next >= 2 ? ", ButtonPrompts=" : "", next >= 2 ? (next == 2 ? "xbox" : "ps3") : "");
        return;
    }
    if (setting == ButtonIcons) {   // 0.1.3.463: two keys, no key of its own
        const char* device = next == 0 ? "1" : "2";
        if (!WriteUnited("Controls", "UIInputDevice", device) || (next > 0 && !WriteUnited("Menu", "ButtonPrompts", next == 2 ? "ps3" : "xbox"))) {
            gate::Event("native settings: failed to save Button Icons (Win32 error %lu)", GetLastError());
            return;
        }
        values[PromptDevice] = next == 0 ? 1 : 2;
        ApplySetting(PromptDevice);
        values[setting] = next;
        ApplySetting(setting);
        reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28)->value = next;
        gate::Event("native settings: Button Icons=%s (UIInputDevice=%s%s%s)", kIcons[next], device, next ? ", ButtonPrompts=" : "", next ? (next == 2 ? "ps3" : "xbox") : "");
        return;
    }
    const int saved = setting == QuickTurn ? settings_quick_turn::kModes[next] : next;
    char value[12];
    std::snprintf(value, sizeof(value), "%d", saved);
    if (!WriteUnited(option.section, option.key, value)) {
        gate::Event("native settings: failed to save %s (Win32 error %lu)", option.key, GetLastError());
        return;
    }
    values[setting] = next;
    ApplySetting(setting);
    if (setting == MasterVolume) ApplyMasterVolume(next, "menu");
    auto* row = reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28);
    row->value = next;
    gate::Event("native settings: %s=%d", option.key, saved);
}

template<Setting setting>
const char* __cdecl DisplayValue(void*, int, int) { return SettingText(setting); }

template<Setting setting>
void __cdecl ChangeValue(void* descriptor, int, int direction) { ChangeSetting(setting, descriptor, direction); }

template<Setting setting>
void SetRow(Row& row) {
    row.label = kOptions[setting].label;
    row.value = values[setting];
    row.cycle = 1;
    row.action = ChangeValue<setting>;
    row.text = DisplayValue<setting>;
}

using RowSetup = void (*)(Row&);
constexpr RowSetup kAudioOptions[] = {SetRow<MasterVolume>};

void ReadDlc();   // extra_pages.inc

void ReadOptions() {
    const int oldVolume = values[MasterVolume];
    for (int i = 0; i < SettingCount; ++i) {
        const auto& option = kOptions[i];
        const auto value = static_cast<int>(GetPrivateProfileIntA(option.section, option.key, option.fallback, unitedPath.c_str()));
        if (i == QuickTurn) values[i] = static_cast<int>(settings_quick_turn::ReadMode(value));
        else if (i == QuickTurnButton) values[i] = static_cast<int>(settings_quick_turn::ReadTrigger(value));
        else if (i == ButtonIcons) values[i] = IconsFromFile();   // 0.1.3.463: after PromptDevice
        else if (i == PromptDevice) {   // 0.1.3.473: the merged row: UIInputDevice 2 splits by [Menu] ButtonPrompts
            char prompts[16]{};
            GetPrivateProfileStringA("Menu", "ButtonPrompts", "ps3", prompts, sizeof(prompts), unitedPath.c_str());
            values[i] = value >= 2 ? (_stricmp(prompts, "xbox") ? 3 : 2) : std::clamp(value, 0, 1);
        }
        else values[i] = std::clamp(value, i == QteButtons ? 1 : 0, option.maximum);
    }
    for (int i = 0; i < SettingCount; ++i)
        if (i != MasterVolume && i != QuickTurnButton) ApplySetting(i);   // QuickTurn applies both
    ReadDlc();   // extra_pages.inc: [DLC]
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
