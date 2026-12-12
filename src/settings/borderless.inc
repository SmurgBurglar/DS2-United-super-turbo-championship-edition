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
bool borderlessReady = false;    // the Fullscreen row was found and its functions hooked
// 0.1.3.402: the game's row is never written to. 0.1.3.399 put FullscreenChange/FullscreenValue
// into the row's action and text fields; those are the function fields of the game's delegates
// (row +0x28 and +0x44, 0x1C bytes each, function at +0x18), and the game crashed ~20 s after
// boot every time (exe+342A04, a delegate list walked into garbage). Bisected in game: 0.1.3.401
// with only this wrap left out ran without a crash. Now the game's own two functions are hooked;
// the text function is shared with other on/off rows, so each call checks the row's label.
safetyhook::InlineHook fullscreenActionHook, fullscreenTextHook;
uintptr_t fullscreenActionAt = 0, fullscreenTextAt = 0;
const char kBorderlessText[] = "Borderless";

// 0.1.3.402: Borderless lines go to DS2United.log (gate::Event lines did not show up there).
void BorderlessLog(const char* format, ...) {
    if (!settingsLog) return;
    va_list args;
    va_start(args, format);
    std::vfprintf(settingsLog, format, args);
    va_end(args);
    std::fputc('\n', settingsLog);
    std::fflush(settingsLog);
}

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
    BorderlessLog("native settings: Borderless: window %ldx%ld at %ld,%ld (%s)", m.right - m.left, m.bottom - m.top, m.left, m.top, why);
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
    BorderlessLog("native settings: Borderless: off, the window's frame is back");
}

bool SaveBorderless(bool on) {
    if (!WriteUnited("Visuals", "Borderless", on ? "1" : "0")) {
        BorderlessLog("native settings: Borderless: failed to save (Win32 error %lu)", GetLastError());
        return false;
    }
    borderless = on;
    return true;
}

bool IsFullscreenLabel(const Row& row);

// Is the delegate at `descriptor` (row +0x28 or +0x44) part of the Fullscreen row? Cached per
// address; the cache is cleared whenever the Visuals rows are built (rows move then).
struct DescriptorCache { uintptr_t at; bool fullscreen; };
DescriptorCache descriptorCache[32]{};
unsigned descriptorNext = 0;
void ClearFullscreenCache() { for (auto& c : descriptorCache) c = {}; }

Row* FullscreenRowOf(void* descriptor, uintptr_t offset) {
    const uintptr_t at = reinterpret_cast<uintptr_t>(descriptor);
    if (at < 0x10000 + offset) return nullptr;
    for (const auto& c : descriptorCache)
        if (c.at == at) return c.fullscreen ? reinterpret_cast<Row*>(at - offset) : nullptr;
    Row copy{};
    bool fullscreen = Read(at - offset, &copy, sizeof(copy)) && IsFullscreenLabel(copy);
    descriptorCache[descriptorNext++ % std::size(descriptorCache)] = {at, fullscreen};
    return fullscreen ? reinterpret_cast<Row*>(at - offset) : nullptr;
}

void CallGameFullscreen(void* descriptor, int a, int direction) {
    fullscreenActionHook.ccall<void>(descriptor, a, direction);
}

// The Fullscreen row's choices, right: Off -> On -> Borderless -> Off; left the other way.
// row.value is the game's own (0 windowed, 1 fullscreen).
void __cdecl FullscreenChange(void* descriptor, int a, int direction) {
    Row* row = FullscreenRowOf(descriptor, 0x28);
    if (!row) {   // another switch row (or the +0x28 guess is wrong: then Fullscreen never gets here)
        static bool logged = false;
        if (!logged) {
            logged = true;
            Row copy{};
            char label[64]{};
            if (Read(reinterpret_cast<uintptr_t>(descriptor) - 0x28, &copy, sizeof(copy)) && copy.label)
                Read(reinterpret_cast<uintptr_t>(copy.label), label, sizeof(label) - 1);
            BorderlessLog("native settings: Borderless: switch action for another row (\"%s\") passed to the game", label);
        }
        return CallGameFullscreen(descriptor, a, direction);
    }
    {
        static bool logged = false;
        if (!logged) { logged = true; BorderlessLog("native settings: Borderless: the game's Fullscreen action reached the hook"); }
    }
    const bool left = direction == 2;
    const bool gameOn = row->value != 0;
    const int now = borderless ? 2 : gameOn ? 1 : 0;
    const int next = (now + (left ? 2 : 1)) % 3;
    if (next == 2) {   // Borderless: the game windowed first
        if (gameOn) CallGameFullscreen(descriptor, a, direction);
        if (SaveBorderless(true)) ApplyBorderless("chosen in Visuals");
    } else if (now == 2) {   // from Borderless to Off or On
        if (!SaveBorderless(false)) return;
        LeaveBorderless();
        if (next == 1) CallGameFullscreen(descriptor, a, direction);
    } else {
        CallGameFullscreen(descriptor, a, direction);   // the game's Off <-> On
    }
    BorderlessLog("native settings: Borderless: Fullscreen row %d -> %d (game value %d)", now, next, row->value);
}

const char* __cdecl FullscreenValue(void* descriptor, int a, int b) {
    if (borderless && FullscreenRowOf(descriptor, 0x44)) {
        static bool logged = false;
        if (!logged) { logged = true; BorderlessLog("native settings: Borderless: the Fullscreen value text reached the hook"); }
        return kBorderlessText;
    }
    return fullscreenTextHook.ccall<const char*>(descriptor, a, b);
}

bool IsFullscreenLabel(const Row& row) {
    char text[64]{};
    if (!row.label || !Read(reinterpret_cast<uintptr_t>(row.label), text, sizeof(text) - 1)) return false;
    for (char& c : text) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return std::strstr(text, "fullscreen") || std::strstr(text, "full_screen") || std::strstr(text, "windowed");
}

// Called after the game built its Visuals rows, before ours are added: find the Fullscreen row
// and hook the game's own action and value text functions (once). The row is only read.
void WrapFullscreenRow(void* screen, int gameRows) {
    ClearFullscreenCache();
    auto& list = *reinterpret_cast<RowList*>(static_cast<uint8_t*>(screen) + kRowListOffset);
    if (!list.rows) return;
    int found = -1;
    for (int i = 0; i < gameRows && i < list.count && found < 0; ++i)
        if (IsFullscreenLabel(list.rows[i]) && list.rows[i].action) found = i;
    static bool logged = false;
    const bool first = !logged;
    if (!logged && settingsLog) {
        logged = true;
        char text[64]{};
        if (found >= 0) Read(reinterpret_cast<uintptr_t>(list.rows[found].label), text, sizeof(text) - 1);
        std::fprintf(settingsLog, "native settings: Borderless: Fullscreen row %s%s (Borderless %s in the file)\n",
                     found >= 0 ? "found: " : "NOT found, the row stays the game's two-way switch", text, borderless ? "on" : "off");
        std::fflush(settingsLog);
    }
    if (found < 0 || borderlessReady || !first) return;
    const Row& row = list.rows[found];
    const auto action = reinterpret_cast<uintptr_t>(row.action), text = reinterpret_cast<uintptr_t>(row.text);
    // The action (0x0109EC50 in the Steam exe) is the game's switch handler, shared by every
    // on/off row: FullscreenChange checks each call's row label and passes the others on.
    auto a = safetyhook::InlineHook::create(reinterpret_cast<void*>(action), reinterpret_cast<void*>(FullscreenChange));
    if (!a) {
        BorderlessLog("native settings: Borderless: hook on the Fullscreen action %08X failed: the row stays the game's two-way switch",
                    static_cast<unsigned>(action));
        return;
    }
    // 0.1.3.402: in the game's Fullscreen row the value text delegate is empty (text 0): the
    // switch clip shows the value itself. That empty field is what 0.1.3.399 filled in; a bound
    // function there made the game unlink the delegate from a list it was never in. Left alone.
    if (text) {
        auto t = safetyhook::InlineHook::create(reinterpret_cast<void*>(text), reinterpret_cast<void*>(FullscreenValue));
        if (!t) {
            BorderlessLog("native settings: Borderless: hook on the Fullscreen value text %08X failed: the row stays the game's two-way switch",
                        static_cast<unsigned>(text));
            return;   // `a` is removed here: no half-hooked row
        }
        fullscreenTextHook = std::move(*t);
    }
    fullscreenActionHook = std::move(*a);
    fullscreenActionAt = action;
    fullscreenTextAt = text;
    borderlessReady = true;
    BorderlessLog("native settings: Borderless: hooked the game's Fullscreen action %08X%s (the row itself is not changed)",
                static_cast<unsigned>(action), text ? " and its value text" : "; the row has no value text, so with Borderless on it shows the game's Off");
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
