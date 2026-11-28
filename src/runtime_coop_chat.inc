// Dead Space 2 United by Richard Hafer.
// Text chat between the players ([Chat] in DS2United.ini; the packet, the line rules, the duplicate
// filter and the history: coop_chat.h). [Chat] Key (Y) opens the line: typing goes to it, not to
// the game (the input gate's panel hold, bit 8, as the store and the debug menu hold it); Enter
// sends, Esc cancels, Backspace deletes. A line goes to every peer this machine knows
// (SendToPeers), twice for a lost datagram; the host passes a partner's line on to the others
// (the receive loop, runtime_coop.inc). The overlay shows the last lines at the lower left for
// [Chat] ShowSeconds, every line while typing (overlay::DrawChat). Solo the line is only shown here.
namespace chat {
bool enabled = true;
int key = 'Y';
DWORD showMs = 10000;
SRWLOCK lock = SRWLOCK_INIT;
coop_chat::History history;
coop_chat::Seen seen;
uint32_t seqOut = 0;
bool typing = false;
char input[coop_chat::kTextBytes] = "";
size_t inputLen = 0;
coop_shop::Edge keyEdge[256];
coop_shop::Repeat backRepeat;
coop_chat::Packet resend{};
DWORD resendAt = 0;
volatile LONG sentLines = 0, receivedLines = 0, duplicates = 0, opened = 0;

void Add(const char* name, const char* text) {
    AcquireSRWLockExclusive(&lock);
    history.Add(name, text, coop_chat::NameColor(name), GetTickCount());
    ReleaseSRWLockExclusive(&lock);
    gate::Event("chat: %s: %s", name, text);
}
// A line from a peer (the receive loop; any thread).
void OnPacket(const coop_chat::Packet& p) {
    if (!enabled || !coop_chat::Valid(p)) return;
    AcquireSRWLockExclusive(&lock);
    const bool fresh = seen.Check(p.token, p.seq);
    ReleaseSRWLockExclusive(&lock);
    if (!fresh) { InterlockedIncrement(&duplicates); return; }
    InterlockedIncrement(&receivedLines);
    Add(p.name, p.text);
}
void Send(const char* text) {
    char name[24];
    const uint32_t token = peerReadiness.token ? peerReadiness.token : 1u;
    const coop_chat::Packet p = coop_chat::Make(token, ++seqOut, nameplate::OwnName(name), text);
    if (!coop_chat::Valid(p)) return;   // nothing to say
    AcquireSRWLockExclusive(&lock);
    seen.Check(p.token, p.seq);   // our own, when the host passes it back
    ReleaseSRWLockExclusive(&lock);
    Add(p.name, p.text);
    if (network) {
        SendToPeers(&p, sizeof(p));
        resend = p;
        resendAt = GetTickCount() + 250;
    }
    InterlockedIncrement(&sentLines);
}
void Begin() {
    typing = true;
    input[0] = 0;
    inputLen = 0;
    // keys already down (the chat key itself) type nothing until let go
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
    backRepeat = coop_shop::Repeat{};
    focusrate::PanelHolds(8, true);
    InterlockedIncrement(&opened);
}
void End() {
    typing = false;
    input[0] = 0;
    inputLen = 0;
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
    focusrate::PanelHolds(8, false);
}
// The name prompt (EA App copies without [Nameplate] Name, nameplate::needsName): once per launch,
// in the main menu after the release notice, a card asks for a name and the chat line takes it.
// Enter writes it to DS2United.ini ([Nameplate] Name) and uses it at once; Esc leaves PLAYER n.
bool naming = false, nameAsked = false;
DWORD menuSince = 0;
void NameDone(bool save) {
    char clean[24] = "";
    if (save) nameplate::Clean(input, clean, "");
    End();
    naming = false;
    if (clean[0]) {
        std::snprintf(nameplate::ownName, sizeof(nameplate::ownName), "%s", clean);
        nameplate::needsName = false;
        const bool written = !nameplate::iniFile.empty() && WritePrivateProfileStringA("Nameplate", "Name", clean, nameplate::iniFile.c_str());
        char title[64];
        std::snprintf(title, sizeof(title), "YOUR NAME: %s", clean);
        overlay::ShowInfo(title, written ? "Saved: the other players see this name." : "Used for now; it could not be saved.",
                          "Change it any time in DS2United.ini: [Nameplate] Name (or the configurator's Your name).", 10000);
        gate::Event("name prompt: '%s' %s", clean, written ? "saved to [Nameplate] Name" : "NOT saved");
    } else {
        overlay::ShowInfo("NO NAME FOR NOW", "You show as PLAYER 1, PLAYER 2 ... by your seat.",
                          "Set a name any time in DS2United.ini: [Nameplate] Name (or the configurator's Your name).", 10000);
        gate::Event("name prompt: skipped");
    }
}
// Game thread, each tick (before the chat itself; also with [Chat] Enabled=0). True while it types.
bool NameTick(DWORD now, bool focused) {
    auto down = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    if (!naming) {
        if (nameAsked || !nameplate::needsName) return false;
        static DWORD menuReadAt = 0;
        static bool menuNow = false;
        if (now - menuReadAt >= 500) { menuReadAt = now; menuNow = debugmenu::InMainMenu(); }
        if (!menuNow || InterlockedCompareExchange(&focusrate::panelHolds, 0, 0) || typing) { menuSince = 0; return false; }
        if (!menuSince) menuSince = now;
        // after the release notice (12 s) has had its turn
        if (now - menuSince < 3000 || !menu::releaseNoticeShown || now - menu::releaseNoticeAt < 13000) return false;
        nameAsked = true;
        naming = true;
        Begin();
        overlay::ShowInfo("ENTER YOUR PLAYER NAME", "Type the name the other players see (at most 8 characters), then press Enter. Esc (or B): not now.",
                          "You can change it later in DS2United.ini: [Nameplate] Name (or the configurator's Your name).", 120000);
        gate::Event("name prompt: asked (EA App copy, no [Nameplate] Name)");
        return true;
    }
    if (keyEdge[VK_RETURN].Pressed(down(VK_RETURN))) { NameDone(true); return false; }
    static coop_shop::Edge padSkip;   // a controller's B skips too (the name needs the keyboard)
    const bool padB = focused && (focusrate::padhold::Pad() & focusrate::padhold::kB) != 0;
    if (keyEdge[VK_ESCAPE].Pressed(down(VK_ESCAPE)) || padSkip.Pressed(padB)) { NameDone(false); return false; }
    if (backRepeat.Step(down(VK_BACK), now) && inputLen) input[--inputLen] = 0;
    if (focused) {
        const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
        for (int vk = 0x20; vk < 0xFF; ++vk) {
            if ((vk >= 0x21 && vk <= 0x2F) || (vk >= 0x5B && vk <= 0x5F) || (vk >= 0x70 && vk <= 0x87) || (vk >= 0x90 && vk <= 0xB9)) continue;
            if (!keyEdge[vk].Pressed(down(vk))) continue;
            const char c = browser::Typed(vk, layout);
            if (c && inputLen < nameplate::kNameChars) { input[inputLen++] = c; input[inputLen] = 0; }
        }
    }
    return true;
}
void Publish() {
    overlay::ChatView v{};
    AcquireSRWLockShared(&lock);
    v.count = static_cast<int>(history.count);
    for (unsigned i = 0; i < history.count && i < 8; ++i) {
        std::snprintf(v.lines[i], sizeof(v.lines[i]), "%s", history.line[i]);
        v.colors[i] = history.color[i];
        v.at[i] = history.at[i];
    }
    ReleaseSRWLockShared(&lock);
    v.typing = typing;
    std::snprintf(v.input, sizeof(v.input), "%s", input);
    v.showMs = showMs;
    if (naming) std::snprintf(v.prompt, sizeof(v.prompt), "%s", "NAME:");
    overlay::SetChat(v);
}
// Game thread, each tick.
void Tick(DWORD now) {
    if (NameTick(now, focusrate::InputFocused())) { Publish(); return; }
    if (!enabled) { if (nameAsked) Publish(); return; }
    if (resendAt && static_cast<LONG>(now - resendAt) >= 0) {
        resendAt = 0;
        if (network) SendToPeers(&resend, sizeof(resend));
    }
    const bool focused = focusrate::InputFocused();
    auto down = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    if (!typing) {
        // the chat key opens the line, unless another panel holds the keys (the store, the debug
        // menu, the server browser)
        const bool other = InterlockedCompareExchange(&focusrate::panelHolds, 0, 0) != 0;
        if (keyEdge[key & 0xFF].Pressed(down(key)) && !other && LocalCampaignPlayer()) Begin();
    } else {
        if (keyEdge[VK_RETURN].Pressed(down(VK_RETURN))) {
            const std::string text = input;
            End();
            if (!text.empty()) Send(text.c_str());
        } else if (keyEdge[VK_ESCAPE].Pressed(down(VK_ESCAPE)) || !LocalCampaignPlayer()) {
            End();
        } else {
            if (backRepeat.Step(down(VK_BACK), now) && inputLen) input[--inputLen] = 0;
            if (focused) {
                const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
                for (int vk = 0x20; vk < 0xFF; ++vk) {
                    // navigation, Windows, F keys, locks, modifiers, browser and media keys
                    if ((vk >= 0x21 && vk <= 0x2F) || (vk >= 0x5B && vk <= 0x5F) || (vk >= 0x70 && vk <= 0x87) || (vk >= 0x90 && vk <= 0xB9)) continue;
                    if (!keyEdge[vk].Pressed(down(vk))) continue;
                    const char c = browser::Typed(vk, layout);
                    if (c && inputLen + 1 < sizeof(input)) { input[inputLen++] = c; input[inputLen] = 0; }
                }
            }
        }
    }
    Publish();
}
void Install(FILE* log, const std::string& ini) {
    enabled = GetPrivateProfileIntA("Chat", "Enabled", 1, ini.c_str()) != 0;
    key = static_cast<int>(GetPrivateProfileIntA("Chat", "Key", 'Y', ini.c_str()));
    if (key <= 0 || key > 254) key = 'Y';
    const int seconds = static_cast<int>(GetPrivateProfileIntA("Chat", "ShowSeconds", 10, ini.c_str()));
    showMs = static_cast<DWORD>(seconds < 2 ? 2 : seconds > 120 ? 120 : seconds) * 1000u;
    std::fprintf(log, "chat %s: key %d, lines shown %lu s ([Chat])\n", enabled ? "on" : "off", key, static_cast<unsigned long>(showMs / 1000));
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = sentLines * 3 + receivedLines * 7 + duplicates * 11 + opened;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "chat opened=%ld sent=%ld received=%ld duplicates=%ld\n", opened, sentLines, receivedLines, duplicates);
}
}  // namespace chat
