// Dead Space 2 United by Richard Hafer.
// Included by native_menu.inc within native_settings, after display_mode.inc.
//
// 0.1.3.399 (the user, 12.12.: Fullscreen "can a borderless option be added?", then "Add
// borderless"): the Visuals page's Fullscreen row gets a third choice, Off / On / Borderless.
// Off and On are the game's own (its row action is called as before). Borderless sets the game to
// windowed (its own Off), then takes the game window's caption and frame away and stretches it
// over its monitor. The picture is the chosen Resolution scaled to the window, so it looks best at
// the desktop's own size. [Visuals] Borderless=1 in DS2United.ini keeps it from start to start.
// The game can put its frame back (a resolution change, a device reset): BorderlessTick looks
// once a second and takes it away again. Leaving Borderless puts the window's own style back.
// The game's row is found by its label key (it holds "fullscreen" or "windowed"), else it stays
// the game's own two-way switch. Greppable: "native settings: Borderless".

constexpr uintptr_t kGameWindowRva = 0x1C21F64;   // the game's HWND (runtime_coop_focus.inc, kWindowRva)
bool borderless = false;
LONG windowStyle = 0;            // the window's style before Borderless took the frame away
bool borderlessReady = false;    // the Fullscreen row was found and wrapped
Action fullscreenAction = nullptr;
ValueText fullscreenText = nullptr;
const char kBorderlessText[] = "Borderless";

HWND GameWindow() {
    uintptr_t window = 0;
    if (!Read(base + kGameWindowRva, &window, sizeof(window)) || !window) return nullptr;
    HWND hwnd = reinterpret_cast<HWND>(window);
    return IsWindow(hwnd) ? hwnd : nullptr;
}

constexpr LONG kFrame = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;

// Borderless on the window as it is now. True when something had to change.
bool ApplyBorderless(const char* why) {
    HWND hwnd = GameWindow();
    if (!hwnd) return false;
    // 0.1.3.400: a minimized game, or one in the background, is left alone: the once-a-second
    // keep would otherwise bring a minimized window back up and on top every second.
    if (IsIconic(hwnd) || (std::strcmp(why, "kept") == 0 && GetForegroundWindow() != hwnd)) return false;
    const LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    const RECT& m = monitor.rcMonitor;
    RECT now{};
    GetWindowRect(hwnd, &now);
    const bool framed = (style & kFrame) != 0;
    if (!framed && EqualRect(&now, &m)) return false;
    if (framed) {
        windowStyle = style;
        SetWindowLongA(hwnd, GWL_STYLE, (style & ~kFrame) | WS_POPUP);
    }
    SetWindowPos(hwnd, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    gate::Event("native settings: Borderless: window %ldx%ld at %ld,%ld (%s)", m.right - m.left, m.bottom - m.top, m.left, m.top, why);
    return true;
}

// Back to the windowed frame the game gave the window.
void LeaveBorderless() {
    HWND hwnd = GameWindow();
    if (!hwnd || !windowStyle) return;
    const LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    if (style & kFrame) return;
    SetWindowLongA(hwnd, GWL_STYLE, windowStyle);
    RECT r{};
    GetWindowRect(hwnd, &r);
    const int w = (r.right - r.left) * 3 / 4, h = (r.bottom - r.top) * 3 / 4;
    SetWindowPos(hwnd, nullptr, r.left + w / 8, r.top + h / 8, w, h, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    gate::Event("native settings: Borderless: off, the window's frame is back");
}

bool SaveBorderless(bool on) {
    if (!WriteUnited("Visuals", "Borderless", on ? "1" : "0")) {
        gate::Event("native settings: Borderless: failed to save (Win32 error %lu)", GetLastError());
        return false;
    }
    borderless = on;
    return true;
}

// The Fullscreen row's choices, right: Off -> On -> Borderless -> Off; left the other way.
// row.value is the game's own (0 windowed, 1 fullscreen).
void __cdecl FullscreenChange(void* descriptor, int a, int direction) {
    if (!fullscreenAction) return;
    auto* row = reinterpret_cast<Row*>(static_cast<uint8_t*>(descriptor) - 0x28);
    const bool left = direction == 2;
    const bool gameOn = row->value != 0;
    const int now = borderless ? 2 : gameOn ? 1 : 0;
    const int next = (now + (left ? 2 : 1)) % 3;
    if (next == 2) {   // Borderless: the game windowed first
        if (gameOn) fullscreenAction(descriptor, a, direction);
        if (SaveBorderless(true)) ApplyBorderless("chosen in Visuals");
    } else if (now == 2) {   // from Borderless to Off or On
        if (!SaveBorderless(false)) return;
        LeaveBorderless();
        if (next == 1) fullscreenAction(descriptor, a, direction);
    } else {
        fullscreenAction(descriptor, a, direction);   // the game's Off <-> On
    }
    gate::Event("native settings: Borderless: Fullscreen row %d -> %d (game value %d)", now, next, row->value);
}

const char* __cdecl FullscreenValue(void* descriptor, int a, int b) {
    if (borderless) return kBorderlessText;
    return fullscreenText ? fullscreenText(descriptor, a, b) : "";
}

bool IsFullscreenLabel(const Row& row) {
    char text[64]{};
    if (!row.label || !Read(reinterpret_cast<uintptr_t>(row.label), text, sizeof(text) - 1)) return false;
    for (char& c : text) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return std::strstr(text, "fullscreen") || std::strstr(text, "full_screen") || std::strstr(text, "windowed");
}

// Called after the game built its Visuals rows, before ours are added: wrap the Fullscreen row.
void WrapFullscreenRow(void* screen, int gameRows) {
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    if (!list.rows) return;
    int found = -1;
    for (int i = 0; i < gameRows && i < list.count && found < 0; ++i)
        if (IsFullscreenLabel(list.rows[i]) && list.rows[i].action) found = i;
    static bool logged = false;
    if (!logged && settingsLog) {
        logged = true;
        char text[64]{};
        if (found >= 0) Read(reinterpret_cast<uintptr_t>(list.rows[found].label), text, sizeof(text) - 1);
        std::fprintf(settingsLog, "native settings: Borderless: Fullscreen row %s%s (Borderless %s in the file)\n",
                     found >= 0 ? "found: " : "NOT found, the row stays the game's two-way switch", text, borderless ? "on" : "off");
        std::fflush(settingsLog);
    }
    if (found < 0) return;
    Row& row = list.rows[found];
    if (row.action != FullscreenChange) {
        fullscreenAction = row.action;
        fullscreenText = row.text;
    }
    row.action = FullscreenChange;
    row.text = FullscreenValue;
    borderlessReady = true;
}

void ReadBorderless() {
    borderless = GetPrivateProfileIntA("Visuals", "Borderless", 0, unitedPath.c_str()) != 0;
}

// coop::Poll, once a second: keep the window borderless while Borderless is chosen.
void BorderlessTick(DWORD now) {
    static DWORD lastCheck = 0;
    if (!borderless || now - lastCheck < 1000) return;
    lastCheck = now;
    ApplyBorderless("kept");
}
