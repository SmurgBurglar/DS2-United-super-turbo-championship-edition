// Dead Space 2 United by Richard Hafer.
// Player Stats in co-op: the host decides (coop_stats_sync.h).
// - The host reads its own [PlayerStats] from the randomizer half (DS2Stats_Settings) and sends
//   them to the partners (survnet kind 17) every 2 s, three times at once when a partner joins.
//   With stats in use it says so when someone joins.
// - A partner hands the host's copy to its randomizer half (DS2Stats_UseHost), which uses it in
//   place of the partner's own while it is fresh, and shows what is in use when it first arrives
//   or changes: the host's stats, or that its own are off here.
namespace statsync {
using SettingsFn = int(__cdecl*)(void*, int);
using UseHostFn = void(__cdecl*)(const void*, int);
SettingsFn settingsFn = nullptr;
UseHostFn useHostFn = nullptr;
bool looked = false;
DWORD sentAt = 0, sessionSeenAt = 0;
unsigned partnersSeen = 0;
bool haveShown = false, noneWarned = false;
::ds2::StatSettings shown;   // the host's settings the partner was last told about
volatile LONG sent = 0, received = 0, refused = 0, joinNotices = 0;

void Look() {
    if (looked) return;
    looked = true;
    if (const HMODULE module = ds2coop::PartnerModule("DS2RandomizerObserver.asi")) {
        settingsFn = reinterpret_cast<SettingsFn>(GetProcAddress(module, "DS2Stats_Settings"));
        useHostFn = reinterpret_cast<UseHostFn>(GetProcAddress(module, "DS2Stats_UseHost"));
    }
    gate::Event("statsync: the randomizer's Player Stats exports %s", settingsFn && useHostFn ? "found" : "MISSING (the host's stats cannot be shared)");
}
bool Own(::ds2::StatSettings& out) {
    Look();
    coop_stats_sync::Wire w;
    if (!settingsFn || settingsFn(&w, static_cast<int>(sizeof(w))) != static_cast<int>(sizeof(w))) return false;
    return coop_stats_sync::Unpack(w, out);
}
unsigned Partners(DWORD now) {
    if (!HostSessionRunning()) return 0;
    unsigned n = 0;
    for (const auto& p : peerTable.peers)
        if (p.used && now - p.lastSeen < 15000) ++n;
    return n;
}

// A partner: the host's copy arrived (survnet kind 17).
void OnHost(const void* data, size_t size) {
    if (!data || size < sizeof(coop_stats_sync::Wire)) return;
    coop_stats_sync::Wire w;
    std::memcpy(&w, data, sizeof(w));
    ::ds2::StatSettings host;
    if (!coop_stats_sync::Unpack(w, host)) { InterlockedIncrement(&refused); return; }
    InterlockedIncrement(&received);
    Look();
    if (useHostFn) useHostFn(&w, static_cast<int>(sizeof(w)));
    if (haveShown && coop_stats_sync::Same(host, shown)) return;
    const bool first = !haveShown;
    haveShown = true;
    shown = host;
    ::ds2::StatSettings own;
    const bool ownKnown = Own(own);
    const std::string hostLine = coop_stats_sync::Summary(host);
    const std::string ownLine = ownKnown ? coop_stats_sync::Summary(own) : std::string();
    if (!hostLine.empty()) {
        overlay::ShowInfo(first ? "THE HOST'S PLAYER STATS APPLY" : "THE HOST CHANGED PLAYER STATS", hostLine.c_str(),
                          ownLine.empty() ? "Everyone plays with these while you are in this game" : "Your own [PlayerStats] are off while you play here", 12000);
        char text[120];
        std::snprintf(text, sizeof(text), "PLAYER STATS FROM THE HOST: %s", hostLine.c_str());
        for (char* c = text; *c; ++c) *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
        notice::Enqueue(text);
    } else if (!ownLine.empty()) {
        overlay::ShowInfo("YOUR PLAYER STATS ARE OFF HERE", "The host plays without Player Stats", ("Yours (" + ownLine + ") come back when you leave").c_str(), 12000);
        notice::Enqueue("PLAYER STATS OFF: THE HOST PLAYS WITHOUT THEM");
    } else if (!first) {
        notice::Enqueue("THE HOST TURNED PLAYER STATS OFF");
    }
    gate::Event("statsync: the host's Player Stats %s: %s (ours: %s)", first ? "arrived" : "changed", hostLine.empty() ? "none" : hostLine.c_str(),
                ownLine.empty() ? "none" : ownLine.c_str());
}

// Game thread, from coop::Poll.
void Tick(DWORD now) {
    if (!network) { partnersSeen = 0; sessionSeenAt = 0; haveShown = false; noneWarned = false; return; }
    if (IsHost()) {
        const unsigned partners = Partners(now);
        const bool joined = partners > partnersSeen;
        partnersSeen = partners;
        if (!partners) return;
        if (!joined && now - sentAt < 2000) return;
        sentAt = now;
        ::ds2::StatSettings own;
        if (!Own(own)) return;
        survnet::QueueStats(coop_stats_sync::Pack(own), joined ? 3 : 1);
        InterlockedIncrement(&sent);
        if (joined) {
            const std::string line = coop_stats_sync::Summary(own);
            if (!line.empty()) {
                InterlockedIncrement(&joinNotices);
                overlay::ShowInfo("A PLAYER JOINED: YOUR PLAYER STATS APPLY TO EVERYONE", line.c_str(), "Partners use the host's [PlayerStats] in place of their own", 10000);
                notice::Enqueue("PLAYER STATS ON FOR EVERYONE");
            }
            gate::Event("statsync: a partner joined (%u now): sent our Player Stats (%s)", partners, line.empty() ? "none" : line.c_str());
        }
        return;
    }
    // a partner whose host never sends any (an older build): its own stay off, once said
    if (!session) return;
    if (!sessionSeenAt) sessionSeenAt = now ? now : 1;
    if (haveShown || noneWarned || now - sessionSeenAt < 15000) return;
    noneWarned = true;
    ::ds2::StatSettings own;
    if (Own(own) && !coop_stats_sync::Summary(own).empty()) {
        notice::Enqueue("PLAYER STATS OFF: THE HOST SENT NONE");
        gate::Event("statsync: no Player Stats from the host after 15 s: ours stay off while connected");
    }
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = sent + received * 3 + refused * 7 + joinNotices * 11;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "statsync sent=%ld received=%ld refused=%ld join_notices=%ld\n", sent, received, refused, joinNotices);
}
}  // namespace statsync
