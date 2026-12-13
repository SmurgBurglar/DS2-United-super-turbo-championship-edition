// Dead Space 2 United by Richard Hafer.
// The in-game server browser ([Browser] in DS2United.ini): the online directory of
// tools/master_server, drawn on the overlay's panel like the debug menu. Its key
// ([Browser] Key, default the key left of 1) opens and closes it.
// - SERVERS: the directory's public list, refreshed on open, every 15 s while it is shown
//   and on R. Space or a click on a game asks the directory for its address (with the
//   password for a protected game) and says hello to it like "join co-op" does
//   (lobby::StartJoin): in the main menu only.
// - JOIN CODE: an invite code from a friend (unlisted games are only joined this way).
// - HOST: publish this game (name, password, public or unlisted), heartbeats every 25 s
//   while the game runs, the invite code to hand out (Space copies it), the directory
//   address. The game port is [Coop] Port.
// The panel never writes DS2United.ini: the joined address is used for this game start
// only, and the name, the listing choice and the directory address go to DS2Profile.ini.
// Passwords and invite codes are never stored.
// The HTTP requests run on a thread of their own (WinHTTP, redirects off, answers at
// most 1 MiB); everything that comes back goes through coop_browser.h before it is
// shown or used. Joining shows the host your IP address and connects your game to his
// PC: the hint line says so before the second press.
namespace spawnedit { void CloseForOther(const char* why); }   // 0.1.3.409: runtime_coop_spawnedit.inc
namespace browser {
bool enabled = true, installed = false;
int key = 0xC0;   // VK_OEM_3: the key left of 1 (` ~ on US keyboards)
bool padHold = true;   // [Browser] PadHold: held Start on a controller in the main menu opens it
coop_shop::Edge padEditA, padEditB;   // a text field: the pad's A takes it, B cancels
constexpr int kRowsShown = 10;
constexpr DWORD kStatusMs = 6000, kConfirmMs = 4000, kRefreshMs = 15000, kHeartbeatMs = 25000;
enum Tab { kServers = 0, kCode = 1, kHost = 2, kTabCount = 3 };
const char* const kTabNames[kTabCount] = {"SERVERS", "JOIN CODE", "HOST"};
enum HostRow { kPublish = 0, kName, kPassword, kListed, kInvite, kTickets, kRouter, kDirectory, kHostRows };

bool open = false, published = false;
coop_debug::Confirm confirm;
coop_shop::Edge toggleEdge, refreshEdge;
panelinput::Reader input;
coop_shop::View lastView{};
int tab = kServers, row[kTabCount]{}, top[kTabCount]{};
char status[96] = "";
uint8_t statusKind = coop_shop::kStatusInfo;
DWORD statusAt = 0, openedAt = 0;
bool drawCheckDone = true;
LONG framesAtOpen = 0;
volatile LONG opens = 0, refreshes = 0, joinsAsked = 0, joinsStarted = 0, joinsRefused = 0, publishes = 0, heartbeats = 0, heartbeatFailures = 0,
              faults = 0, lines = 0, requestFailures = 0;
FILE* logOut = nullptr;
std::string ini, versionLabel;
char keyLabel[16] = "";   // the open key as this keyboard layout names it
// 0.1.3.231 (a German player could not open the browser; the notice named the key "Ö"): VK_OEM_3 is
// the key left of 1 only on US-style layouts (on a German one it is Ö, and the key left of 1, ^, is
// VK_OEM_5). The physical key left of 1 (scan code 0x29) opens the browser too, on every layout.
int leftOf1 = 0;   // its virtual key on the game thread's keyboard layout (0: none, or the same as key)
void ReadLeftOf1(DWORD now) {
    static DWORD at = 0;
    static HKL seen = nullptr;
    if (at && now - at < 2000) return;
    at = now ? now : 1;
    const HKL layout = GetKeyboardLayout(0);
    if (layout == seen) return;
    seen = layout;
    const int vk = static_cast<int>(MapVirtualKeyExA(0x29, MAPVK_VSC_TO_VK, layout));
    leftOf1 = vk > 0 && vk < 256 && vk != key ? vk : 0;
    if (leftOf1) focusrate::HideKeyFromGame(leftOf1);
    gate::Event("server browser: keyboard layout %08X: the key left of 1 is VK %02X%s (the browser key %02X)", static_cast<unsigned>(reinterpret_cast<uintptr_t>(layout)), vk,
                leftOf1 ? ": it opens the browser too" : "", key);
}

void Line(const char* format, ...) {
    if (InterlockedIncrement(&lines) > 300) return;
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    gate::Event("browser %s", text);
}
void SetStatus(uint8_t kind, const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vsnprintf(status, sizeof(status), format, args);
    va_end(args);
    statusKind = kind;
    statusAt = GetTickCount();
}

// ---------------------------------------------------------------- settings
// The directory address, the game's name and the listing choice: DS2Profile.ini first
// (what the panel saved), then DS2United.ini [Browser].
// the DS2 United directory, until another one is set (run_master_server.cmd's on this PC:
// http://127.0.0.1:8787)
constexpr char kDefaultMasterUrl[] = "https://ds2-master.duckdns.org";
char masterUrl[200] = "", hostName[coop_browser::kNameChars + 1] = "";
bool listPublicly = true, settingsLoaded = false;   // 0.1.3.267: public by default (the user)
bool autoPublish = true;   // 0.1.3.267: [Browser] AutoPublish: host co-op picked -> published by itself
// [Browser] RequireTicket: a published game takes only joiners with the directory's ticket
// (coop_ticket.h, checked by the lobby). OpenRouterPorts: UPnP while published (runtime_coop_upnp.inc).
bool requireTicket = true, openRouterPorts = true;
// [Browser] CheckForUpdates: ask the directory for the newest release once per game start.
bool checkForUpdates = true;
void LoadSettings() {
    if (settingsLoaded) return;
    settingsLoaded = true;
    GetPrivateProfileStringA("Browser", "MasterUrl", kDefaultMasterUrl, masterUrl, sizeof(masterUrl), ini.c_str());
    GetPrivateProfileStringA("Browser", "HostName", "", hostName, sizeof(hostName), ini.c_str());
    listPublicly = GetPrivateProfileIntA("Browser", "ListPublicly", 1, ini.c_str()) != 0;
    autoPublish = GetPrivateProfileIntA("Browser", "AutoPublish", 1, ini.c_str()) != 0;
    requireTicket = GetPrivateProfileIntA("Browser", "RequireTicket", 1, ini.c_str()) != 0;
    openRouterPorts = GetPrivateProfileIntA("Browser", "OpenRouterPorts", 1, ini.c_str()) != 0;
    checkForUpdates = GetPrivateProfileIntA("Browser", "CheckForUpdates", 1, ini.c_str()) != 0;
    if (!mpnative::profilePath.empty()) {
        const char* p = mpnative::profilePath.c_str();
        char value[200] = "";
        if (GetPrivateProfileStringA("Browser", "MasterUrl", "", value, sizeof(value), p) && value[0]) std::snprintf(masterUrl, sizeof(masterUrl), "%s", value);
        if (GetPrivateProfileStringA("Browser", "HostName", "", value, sizeof(value), p) && value[0]) std::snprintf(hostName, sizeof(hostName), "%s", value);
        if (GetPrivateProfileStringA("Browser", "ListPublicly", "", value, sizeof(value), p) && value[0]) listPublicly = std::atoi(value) != 0;
        if (GetPrivateProfileStringA("Browser", "RequireTicket", "", value, sizeof(value), p) && value[0]) requireTicket = std::atoi(value) != 0;
        if (GetPrivateProfileStringA("Browser", "OpenRouterPorts", "", value, sizeof(value), p) && value[0]) openRouterPorts = std::atoi(value) != 0;
    }
    // 0.1.3.267 (the user: "name the server after the user"): the player's own name, as the
    // nameplate has it ([Nameplate] Name, else the Steam profile name); no longer the Windows user
    // name (the log showed "User's game", and it is private)
    if (!hostName[0]) {
        const std::string clean = coop_browser::CleanText(nameplate::ownName, 24);
        std::snprintf(hostName, sizeof(hostName), "%s's game", clean.empty() ? "Isaac" : clean.c_str());
    }
}
void SaveSetting(const char* name, const char* value) {
    if (mpnative::profilePath.empty()) return;
    WritePrivateProfileStringA("Browser", name, value, mpnative::profilePath.c_str());
}

// ---------------------------------------------------------------- the request thread

enum class Kind { List, Join, JoinCode, Register, Heartbeat, Unregister, Version };
struct Job {
    Kind kind = Kind::List;
    std::string url, method, path, body, header;
    std::string label;   // the game's name for the status line
    uint32_t serial = 0;
};
struct Result {
    Kind kind = Kind::List;
    int status = 0;   // HTTP status, 0 = no answer
    std::string body, error, label;
    uint32_t serial = 0;
};
std::mutex queueLock;
std::vector<Job> jobs;
std::vector<Result> results;
HANDLE wake = nullptr, worker = nullptr;
uint32_t serial = 0;
bool busy[8]{};   // a job of this kind is queued or running (game thread's view)

std::wstring Wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}
std::string WinError(DWORD code) {
    switch (code) {
    case ERROR_WINHTTP_TIMEOUT: return "the directory did not answer in time";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "the directory's name could not be resolved";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "could not connect to the directory";
    case ERROR_WINHTTP_CONNECTION_ERROR: return "the connection to the directory broke";
    case ERROR_WINHTTP_SECURE_FAILURE: return "the directory's HTTPS certificate was refused";
    case ERROR_WINHTTP_INVALID_URL: return "the directory address is invalid";
    default: break;
    }
    char text[64];
    std::snprintf(text, sizeof(text), "network error %lu", static_cast<unsigned long>(code));
    return text;
}
HINTERNET http = nullptr;   // the WinHTTP session, worker thread only
// One request, on the worker thread. Redirects are not followed: a directory must not
// send the game to another host or scheme.
void Perform(const Job& job, Result& r) {
    coop_browser::Url url;
    std::string why;
    if (!coop_browser::ParseMasterUrl(job.url, url, why)) { r.error = why; return; }
    if (!http) {
        const std::wstring agent = Wide("DS2United/" DS2UNITED_VERSION);
        http = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!http) { r.error = WinError(GetLastError()); return; }
        WinHttpSetTimeouts(http, 5000, 5000, 8000, 8000);
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        if (!WinHttpSetOption(http, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;   // an older Windows without TLS 1.3
            WinHttpSetOption(http, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
    }
    const HINTERNET connection = WinHttpConnect(http, Wide(url.host).c_str(), static_cast<INTERNET_PORT>(url.port), 0);
    if (!connection) { r.error = WinError(GetLastError()); return; }
    const std::wstring method = Wide(job.method), path = Wide(url.path + job.path);
    const HINTERNET request = WinHttpOpenRequest(connection, method.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 url.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        r.error = WinError(GetLastError());
        WinHttpCloseHandle(connection);
        return;
    }
    DWORD noRedirects = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &noRedirects, sizeof(noRedirects));
    const std::wstring headers = Wide("Content-Type: application/json\r\nCache-Control: no-store\r\n" + job.header);
    BOOL ok = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1L), job.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(job.body.data()),
                                 static_cast<DWORD>(job.body.size()), static_cast<DWORD>(job.body.size()), 0);
    if (ok) ok = WinHttpReceiveResponse(request, nullptr);
    if (!ok) {
        r.error = WinError(GetLastError());
    } else {
        DWORD code = 0, size = sizeof(code);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
        r.status = static_cast<int>(code);
        char buffer[8192];
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(request, buffer, sizeof(buffer), &got)) { r.error = WinError(GetLastError()); break; }
            if (!got) break;
            if (r.body.size() + got > coop_browser::kMaxResponse) { r.error = "the directory's answer is too large"; r.body.clear(); break; }
            r.body.append(buffer, got);
        }
    }
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
}
// No C++ objects here: __try may not sit in a function that unwinds them.
bool GuardedPerform(const Job& job, Result& r) {
    __try {
        Perform(job, r);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
DWORD WINAPI Worker(LPVOID) {
    for (;;) {
        WaitForSingleObject(wake, 1000);
        for (;;) {
            Job job;
            {
                std::lock_guard<std::mutex> hold(queueLock);
                if (jobs.empty()) break;
                job = jobs.front();
                jobs.erase(jobs.begin());
            }
            Result r;
            r.kind = job.kind;
            r.serial = job.serial;
            r.label = job.label;
            if (!GuardedPerform(job, r)) {
                r.status = 0;
                r.error = "the request faulted";
            }
            // the password went with the request; nothing keeps it
            SecureZeroMemory(&job.body[0], job.body.size());
            std::lock_guard<std::mutex> hold(queueLock);
            results.push_back(std::move(r));
        }
    }
}
bool Post(Kind kind, const char* method, const std::string& path, const std::string& body = std::string(), const std::string& header = std::string(),
          const std::string& label = std::string()) {
    if (!worker) {
        wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        worker = wake ? CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr) : nullptr;
        if (!worker) { SetStatus(coop_shop::kStatusBad, "Could not start the network thread"); return false; }
    }
    Job job;
    job.kind = kind;
    job.url = masterUrl;
    job.method = method;
    job.path = path;
    job.body = body;
    job.header = header;
    job.label = label;
    job.serial = ++serial;
    {
        std::lock_guard<std::mutex> hold(queueLock);
        if (jobs.size() >= 16) return false;
        jobs.push_back(std::move(job));
    }
    busy[static_cast<int>(kind)] = true;
    SetEvent(wake);
    return true;
}

// ---------------------------------------------------------------- state

std::vector<coop_browser::Server> servers;
bool listLoaded = false, listFailed = false;
volatile LONG listGeneration = 0;   // 0.1.3.407: one more per list answer (the Online Games page rebuilds on it)
DWORD listAt = 0;
char listError[96] = "";
// the join in flight, and its outcome
char joinName[coop_browser::kNameChars + 1] = "";
DWORD joinStartedAt = 0;
// publishing
struct Listing {
    bool on = false, pending = false;
    std::string id, token, invite;
    bool listed = false;
    bool publicKnown = false;      // publicIp: this host as the directory saw it (a.b.c.d)
    uint8_t publicIp[4]{};
    DWORD heartbeatAt = 0;
    unsigned failures = 0;
} listing;
// text entry
enum class Field { None, JoinPassword, Code, HostName, HostPassword, Directory };
Field editing = Field::None;
coop_browser::TextField field;
coop_browser::TextField hostPassword;   // kept only while the game runs, for re-publishing
int editServer = -1;
char editServerId[17] = "";   // 0.1.3.407: that game's id: a refresh while the password is typed may move its row
coop_shop::Edge keyEdge[256];
coop_shop::Repeat backRepeat;

bool InMainMenu() { return debugmenu::InMainMenu(); }
bool DirectoryOk(char* why = nullptr, size_t size = 0) {
    coop_browser::Url url;
    std::string reason;
    const bool ok = coop_browser::ParseMasterUrl(masterUrl, url, reason);
    if (!ok && why) std::snprintf(why, size, "%s", reason.c_str());
    return ok;
}
bool DirectoryLocal() {
    coop_browser::Url url;
    std::string reason;
    return coop_browser::ParseMasterUrl(masterUrl, url, reason) && url.local;
}
bool Hosting() { return lobby::role == lobby::Role::Host || HostSessionRunning(); }
int PlayersNow() {
    unsigned joiners = lobby::role == lobby::Role::Host ? lobby::table.Count() : 0;
    unsigned partners = 0;
    if (HostSessionRunning()) {
        const DWORD now = GetTickCount();
        for (const auto& p : peerTable.peers)
            if (p.used && now - p.lastSeen < 15000) ++partners;
    }
    const unsigned others = joiners > partners ? joiners : partners;
    return static_cast<int>(1 + (others > 7 ? 7 : others));
}
// 0.1.3.407 (the user: "can details like gametype, current players and difficulty be shown?"): what
// this host plays now and on which difficulty, sent with the registration and every heartbeat.
// The main menu (host co-op picked, nobody launched yet) is "Lobby", with no difficulty: the
// match's difficulty is picked at its launch.
std::string HostMode() {
    if (InMainMenu()) return "Lobby";
    if (play::VersusMode()) return "Versus";
    if (play::SurvivalMode()) {
        const LONG m = gamemode::enabled ? InterlockedCompareExchange(&gamemode::mode, 0, 0) : gamemode::Survival;
        std::string name = gamemode::Name(m);
        if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] = static_cast<char>(name[0] - 'a' + 'A');
        return name == "?" ? "Survival" : name;
    }
    return "Story";
}
std::string HostDifficulty() {
    if (InMainMenu()) return std::string();
    const int d = difficulty::Current();
    if (!coop_difficulty::Valid(d)) return std::string();
    char text[coop_browser::kDifficultyChars + 1];
    coop_browser_menu::Titled(coop_difficulty::Name(d), text, sizeof(text));
    return text;
}
int MaxPlayers() {
    const unsigned seats = lobby::JoinerSeats() + 1;
    return static_cast<int>(seats < 2 ? 2 : seats > 8 ? 8 : seats);
}

// ---------------------------------------------------------------- requests

// The update notice: the newest release the directory knows of, shown once the release notice is
// down (both use the same card).
struct Update {
    std::string latest, url;
    bool asked = false, pending = false, shown = false;
} update;
DWORD installedAt = 0;
void UpdateTick(DWORD now) {
    if (!update.asked && now - installedAt >= 5000) {
        update.asked = true;
        LoadSettings();
        if (checkForUpdates && DirectoryOk() && Post(Kind::Version, "GET", "/v1/version")) Line("update check: asking %s", masterUrl);
    }
    if (!update.pending || update.shown) return;
    // after the release notice's 12 s, or when none came (no main menu title in 90 s)
    const bool noticeDone = InterlockedCompareExchange(&menu::releaseNoticeShown, 0, 0) ? now - menu::releaseNoticeAt >= 12500 : now - installedAt >= 90000;
    if (!noticeDone) return;
    update.shown = true;
    char line1[200], line2[200];
    std::snprintf(line1, sizeof(line1), "You have %s. Everybody in a game needs the same version.", DS2UNITED_VERSION);
    if (!update.url.empty()) std::snprintf(line2, sizeof(line2), "Download it from %s", coop_browser::CleanText(update.url, 160).c_str());
    else std::snprintf(line2, sizeof(line2), "Get it where you downloaded this one, or ask on the Dead Space Modding Discord.");
    overlay::ShowNotice(("DEAD SPACE 2 UNITED " + update.latest + " IS OUT").c_str(), line1, line2, 15000);
}
void Refresh(const char* why) {
    char reason[120];
    if (!DirectoryOk(reason, sizeof(reason))) {
        listFailed = true;
        std::snprintf(listError, sizeof(listError), "%s", reason);
        return;
    }
    if (busy[static_cast<int>(Kind::List)]) return;
    listAt = GetTickCount();
    if (Post(Kind::List, "GET", "/v1/servers")) {
        InterlockedIncrement(&refreshes);
        if (InterlockedCompareExchange(&refreshes, 0, 0) <= 20) Line("refresh (%s)", why);
    }
}
void AskJoin(const coop_browser::Server& s, const std::string& password) {
    std::snprintf(joinName, sizeof(joinName), "%s", s.name);
    InterlockedIncrement(&joinsAsked);
    if (Post(Kind::Join, "POST", std::string("/v1/servers/") + s.id + "/join", coop_browser::JoinBody(password, versionLabel), std::string(), s.name))
        SetStatus(coop_shop::kStatusInfo, "Asking the directory for %s...", s.name);
}
void AskCode(const std::string& code) {
    std::snprintf(joinName, sizeof(joinName), "invite %s", coop_browser::FormatCode(code).c_str());
    InterlockedIncrement(&joinsAsked);
    if (Post(Kind::JoinCode, "POST", "/v1/join-code", coop_browser::CodeBody(code, versionLabel), std::string(), joinName))
        SetStatus(coop_shop::kStatusInfo, "Looking up %s...", coop_browser::FormatCode(code).c_str());
}
// This PC's home-network address for the directory: players behind the same router are sent it
// (most routers cannot loop a packet to their own public address back inside).
// 0.1.3.263: when the outbound card is no home card (a VPN's), the home card's own address
// (upnp::LanCardIp); logged once which one went.
std::string LanAddress() {
    char ip[32] = "", via[32] = "";
    uint8_t b[4];
    const bool outbound = upnp::OutboundIp(via, sizeof(via));
    std::string found;
    const char* how = "";
    if (outbound && coop_browser::ParseIpv4(via, b) && coop_browser::IsLan(b)) { found = via; how = "the outbound card"; }
    else if (upnp::LanCardIp(ip, sizeof(ip)) && coop_browser::ParseIpv4(ip, b) && coop_browser::IsLan(b)) { found = ip; how = "the home card (the outbound one is not a home address: a VPN?)"; }
    static std::string said;
    if (said != found + via) {
        said = found + via;
        Line("home address for joiners behind this router: %s (%s; outbound card %s)", found.empty() ? "none" : found.c_str(), found.empty() ? "no private address found" : how,
             outbound ? via : "?");
    }
    return found;
}
void Publish() {
    char reason[120];
    if (!DirectoryOk(reason, sizeof(reason))) { SetStatus(coop_shop::kStatusBad, "%s", reason); return; }
    if (busy[static_cast<int>(Kind::Register)]) return;
    InterlockedIncrement(&publishes);
    if (!Post(Kind::Register, "POST", "/v1/servers/register",
              coop_browser::RegisterBody(hostName, localPort, versionLabel, MaxPlayers(), hostPassword.text, listPublicly, LanAddress(), HostMode(), HostDifficulty()), std::string(), hostName)) {
        SetStatus(coop_shop::kStatusBad, "Too many requests waiting: try again in a moment");
        return;
    }
    listing.pending = true;
    SetStatus(coop_shop::kStatusInfo, "Publishing %s...", hostName);
}
void Unpublish(const char* why) {
    upnp::Close();   // the router's forwards go with the listing
    if (!listing.on) { listing.pending = false; return; }
    Post(Kind::Unregister, "DELETE", "/v1/servers/" + listing.id, std::string(), "X-Server-Token: " + listing.token + "\r\n");
    Line("unpublished %s (%s)", listing.id.c_str(), why);
    listing = Listing{};
}

// A validated address from the directory: the join item's own hello, from here.
void StartJoin(const std::string& endpoint, const std::string& ticket) {
    // the directory's ticket goes with the hellos to this very host (runtime_coop_lobby.inc)
    unsigned ticketIp = 0, ticketPort = 0;
    if (!ticket.empty() && ParsePeer(endpoint, ticketIp, ticketPort)) lobby::SetJoinTicket(ticket.c_str(), ticketIp, ticketPort);
    else lobby::SetJoinTicket(nullptr, 0, 0);
    if (!InMainMenu()) {
        InterlockedIncrement(&joinsRefused);
        SetStatus(coop_shop::kStatusBad, "Go back to the main menu to join (address %s kept for this game start)", endpoint.c_str());
        std::snprintf(joinAddress, sizeof(joinAddress), "%s", endpoint.c_str());
        return;
    }
    std::snprintf(joinAddress, sizeof(joinAddress), "%s", endpoint.c_str());
    lobby::LoadJoinRole();
    const bool joining = coop::installed && lobby::StartJoin(joinAddress);
    if (joining && lobby::JoinRoleOffered() && lobby::joinAsNecro) necro::JoinAsNecro();
    if (joining) InterlockedIncrement(&joinsStarted); else InterlockedIncrement(&joinsRefused);
    joinStartedAt = GetTickCount();
    Line("join %s at %s -> %s", joinName, endpoint.c_str(), joining ? "saying hello to the host" : "REFUSED (see the lobby line)");
    SetStatus(joining ? coop_shop::kStatusGood : coop_shop::kStatusBad, "%s %s: %s", joining ? "Joining" : "Could not join", joinName, lobby::status);
}

std::string Failure(const Result& r) {
    if (!r.error.empty()) return r.error;
    const std::string error = coop_browser::ErrorText(r.body);
    if (const char* words = coop_browser::ErrorWords(error)) return words;
    if (!error.empty()) return error;
    char text[48];
    std::snprintf(text, sizeof(text), "the directory answered HTTP %d", r.status);
    return text;
}
void OnResult(const Result& r) {
    busy[static_cast<int>(r.kind)] = false;
    const bool ok = r.error.empty() && r.status >= 200 && r.status < 300;
    if (!ok) InterlockedIncrement(&requestFailures);
    switch (r.kind) {
    case Kind::List: {
        listLoaded = true;
        InterlockedIncrement(&listGeneration);
        if (ok && coop_browser::ParseListing(r.body, servers) >= 0) {
            listFailed = false;
            listError[0] = 0;
            const int count = static_cast<int>(servers.size());
            if (row[kServers] >= count) row[kServers] = count > 0 ? count - 1 : 0;
        } else {
            listFailed = true;
            std::snprintf(listError, sizeof(listError), "%s", ok ? "The directory sent an invalid list" : Failure(r).c_str());
        }
        return;
    }
    case Kind::Join:
    case Kind::JoinCode: {
        if (!ok && r.status == 409 && coop_browser::ErrorText(r.body) == "version_mismatch") {
            InterlockedIncrement(&joinsRefused);
            const std::string theirs = coop_browser::MismatchBuild(r.body);
            SetStatus(coop_shop::kStatusBad, "Another build: the host has %s. Both need the same DS2United.asi", theirs.empty() ? "a different one" : theirs.c_str());
            Line("join %s refused: version mismatch (host %s, ours %s)", r.label.c_str(), theirs.c_str(), versionLabel.c_str());
            overlay::ShowHint("This game runs another DS2 United build", ("the host has " + theirs + ", you have " + versionLabel).c_str(),
                              "both players need the same DS2United.asi (the same download, the same build)", 12000);
            return;
        }
        if (!ok) {
            InterlockedIncrement(&joinsRefused);
            SetStatus(coop_shop::kStatusBad, "%s: %s", r.label.c_str(), Failure(r).c_str());
            Line("join %s refused by the directory: %s", r.label.c_str(), Failure(r).c_str());
            if (r.kind == Kind::Join && r.status == 404) Refresh("a game went away");
            return;
        }
        std::string endpoint, why;
        if (!coop_browser::ParseEndpoint(r.body, DirectoryLocal(), endpoint, why)) {
            InterlockedIncrement(&joinsRefused);
            SetStatus(coop_shop::kStatusBad, "%s: nothing joined", why.c_str());
            Line("join %s: answer refused: %s", r.label.c_str(), why.c_str());
            return;
        }
        if (r.kind == Kind::JoinCode) {
            coop_browser::Json root;
            if (coop_browser::ParseJsonObject(r.body, root)) {
                const std::string name = coop_browser::AsText(root.Get("name"), coop_browser::kNameChars);
                if (!name.empty()) std::snprintf(joinName, sizeof(joinName), "%s", name.c_str());
            }
        }
        const std::string ticket = coop_browser::JoinTicket(r.body);
        if (ticket.empty()) Line("join %s: the directory sent no join ticket (an older directory); a host that requires one will refuse", r.label.c_str());
        StartJoin(endpoint, ticket);
        return;
    }
    case Kind::Register: {
        const bool wanted = listing.pending;   // Stop was pressed while the request ran: take it down again
        listing.pending = false;
        coop_browser::Registration reg;
        if (ok && !wanted && coop_browser::ParseRegistration(r.body, reg)) {
            Post(Kind::Unregister, "DELETE", "/v1/servers/" + reg.id, std::string(), "X-Server-Token: " + reg.token + "\r\n");
            Line("publish answered after a stop: %s taken down again", reg.id.c_str());
            return;
        }
        if (!wanted) return;
        if (!ok || !coop_browser::ParseRegistration(r.body, reg)) {
            SetStatus(coop_shop::kStatusBad, "Not published: %s", ok ? "the directory sent an invalid answer" : Failure(r).c_str());
            Line("publish refused: %s", ok ? "invalid answer" : Failure(r).c_str());
            return;
        }
        listing.on = true;
        listing.id = reg.id;
        listing.token = reg.token;
        listing.invite = reg.invite;
        listing.listed = reg.listed;
        listing.publicKnown = coop_browser::ParseIpv4(reg.address, listing.publicIp);
        listing.heartbeatAt = GetTickCount();
        listing.failures = 0;
        SetStatus(coop_shop::kStatusGood, "Published%s. Invite code %s", reg.listed ? "" : " unlisted", reg.invite.c_str());
        if (openRouterPorts) upnp::Open(localPort);   // the router forwards the three ports while published
        Line("published %s as %s (%s, address %s, port %u)", hostName, reg.id.c_str(), reg.listed ? "listed" : "unlisted", reg.address.c_str(), localPort);
        if (tab == kServers) Refresh("published");
        return;
    }
    case Kind::Heartbeat:
        if (!listing.on || r.label != listing.id) return;
        if (ok) { listing.failures = 0; return; }
        InterlockedIncrement(&heartbeatFailures);
        if (r.status == 403 || r.status == 404) {
            // the directory forgot us (it restarted, or the listing timed out): publish again
            Line("heartbeat refused (HTTP %d): publishing again", r.status);
            listing = Listing{};
            Publish();
            return;
        }
        if (++listing.failures == 3) SetStatus(coop_shop::kStatusBad, "The directory does not answer: %s", Failure(r).c_str());
        return;
    case Kind::Unregister:
        return;
    case Kind::Version: {
        coop_browser::VersionInfo info;
        if (!ok || !coop_browser::ParseVersionInfo(r.body, info)) {
            Line("update check: %s", ok ? "the directory names no release" : Failure(r).c_str());
            return;
        }
        const int cmp = coop_browser::CompareVersions(info.latest, DS2UNITED_VERSION);
        Line("update check: newest release %s, this is %s%s", info.latest.c_str(), DS2UNITED_VERSION, cmp > 0 ? ": an update is available" : "");
        if (cmp <= 0) return;
        update.latest = info.latest;
        update.url = info.url;
        update.pending = true;
        return;
    }
    }
}
void DrainResults() {
    std::vector<Result> done;
    {
        std::lock_guard<std::mutex> hold(queueLock);
        done.swap(results);
    }
    for (const Result& r : done) OnResult(r);
}
void HeartbeatTick(DWORD now) {
    if (!listing.on || now - listing.heartbeatAt < kHeartbeatMs || busy[static_cast<int>(Kind::Heartbeat)]) return;
    listing.heartbeatAt = now;
    InterlockedIncrement(&heartbeats);
    // the label carries the listing's id: an answer for a listing since stopped is ignored
    Post(Kind::Heartbeat, "POST", "/v1/servers/" + listing.id + "/heartbeat", coop_browser::HeartbeatBody(listing.token, PlayersNow(), HostMode(), HostDifficulty()), std::string(), listing.id);
}

// ---------------------------------------------------------------- join tickets (the lobby asks)
// A published game with RequireTicket takes only joiners whose directory ticket checks out.
bool TicketsRequired() { return installed && requireTicket && listing.on && !listing.token.empty(); }
// 0 when the ticket is good for this listing from this address; why says what is wrong.
int CheckTicket(const char* ticket, const uint8_t ip[4], const char** why) {
    if (why) *why = "this game is not published";
    if (!listing.on || listing.token.empty()) return -1;
    const coop_ticket::Verdict v = coop_ticket::Check(ticket ? ticket : "", listing.id, listing.token, ip, static_cast<int64_t>(std::time(nullptr)),
                                                      listing.publicKnown ? listing.publicIp : nullptr);
    if (why) *why = coop_ticket::VerdictName(v);
    return v == coop_ticket::Verdict::Ok ? 0 : static_cast<int>(v);
}

// ---------------------------------------------------------------- text entry

void BeginEdit(Field f, const std::string& text, size_t limit, bool masked) {
    editing = f;
    field.text = text;
    field.limit = limit;
    field.masked = masked;
    // keys already down (the Space that opened the field) type nothing until let go
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
    backRepeat = coop_shop::Repeat{};
    const WORD pad = focusrate::padhold::Pad();
    padEditA.was = (pad & focusrate::padhold::kA) != 0;
    padEditB.was = (pad & focusrate::padhold::kB) != 0;
}
void EndEdit() {
    editing = Field::None;
    if (!field.text.empty()) SecureZeroMemory(&field.text[0], field.text.size());
    field.Clear();
    editServer = -1;
    for (int vk = 1; vk < 256; ++vk) keyEdge[vk].was = (GetAsyncKeyState(vk) & 0x8000) != 0;
}
// The character a key types on this keyboard layout, with Shift, Caps Lock and AltGr.
char Typed(int vk, HKL layout) {
    BYTE state[256]{};
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) state[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 0x01;
    if (GetAsyncKeyState(VK_RMENU) & 0x8000) state[VK_CONTROL] = state[VK_MENU] = 0x80;   // AltGr
    else if (GetAsyncKeyState(VK_CONTROL) & 0x8000) return 0;                             // Ctrl+key types nothing
    wchar_t out[4]{};
    const UINT scan = MapVirtualKeyExA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC, layout);
    // 4: leave the keyboard state (dead keys) alone, Windows 10 1607 and later
    const int n = ToUnicodeEx(static_cast<UINT>(vk), scan, state, out, 4, 4, layout);
    if (n != 1 || out[0] < 0x20 || out[0] > 0x7E) return 0;
    return static_cast<char>(out[0]);
}
void Commit();
void EditTick(DWORD now, bool focused) {
    auto down = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    const WORD pad = focused ? focusrate::padhold::Pad() : 0;
    const bool padOk = padEditA.Pressed((pad & focusrate::padhold::kA) != 0), padCancel = padEditB.Pressed((pad & focusrate::padhold::kB) != 0);
    if (keyEdge[VK_RETURN].Pressed(down(VK_RETURN)) || padOk) { Commit(); return; }
    if (keyEdge[VK_ESCAPE].Pressed(down(VK_ESCAPE)) || keyEdge[key & 0xFF].Pressed(down(key)) || (leftOf1 && keyEdge[leftOf1 & 0xFF].Pressed(down(leftOf1))) || padCancel) {
        SetStatus(coop_shop::kStatusInfo, "Cancelled");
        EndEdit();
        return;
    }
    if (backRepeat.Step(down(VK_BACK), now)) field.Back();
    if (!focused) return;
    DWORD thread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const HKL layout = GetKeyboardLayout(thread);
    for (int vk = 0x20; vk < 0xFF; ++vk) {
        // navigation, Windows, F keys, locks, modifiers, browser and media keys, the panel's own key
        if ((vk >= 0x21 && vk <= 0x2F) || (vk >= 0x5B && vk <= 0x5F) || (vk >= 0x70 && vk <= 0x87) || (vk >= 0x90 && vk <= 0xB9) || vk == key || vk == leftOf1) continue;
        if (!keyEdge[vk].Pressed(down(vk))) continue;
        const char c = Typed(vk, layout);
        if (c) field.Type(c);
    }
}
void Commit() {
    const Field f = editing;
    const std::string text = field.text;
    const int server = editServer;
    EndEdit();
    switch (f) {
    case Field::JoinPassword: {
        // 0.1.3.407: by the game's id when it is known (the list may have come again meanwhile)
        int at = server;
        if (editServerId[0]) {
            at = -1;
            for (size_t i = 0; i < servers.size(); ++i)
                if (!std::strcmp(servers[i].id, editServerId)) { at = static_cast<int>(i); break; }
            editServerId[0] = 0;
            if (at < 0) { SetStatus(coop_shop::kStatusBad, "That game is no longer listed"); break; }
        }
        if (at >= 0 && at < static_cast<int>(servers.size())) AskJoin(servers[static_cast<size_t>(at)], text);
        break;
    }
    case Field::Code: {
        const std::string code = coop_browser::NormalizeCode(text);
        if (code.empty()) SetStatus(coop_shop::kStatusBad, "An invite code is 8 letters and digits, like K7QM-4TXD");
        else AskCode(code);
        break;
    }
    case Field::HostName: {
        const std::string name = coop_browser::CleanText(text, coop_browser::kNameChars);
        if (name.empty()) { SetStatus(coop_shop::kStatusBad, "The name cannot be empty"); break; }
        std::snprintf(hostName, sizeof(hostName), "%s", name.c_str());
        SaveSetting("HostName", hostName);
        SetStatus(coop_shop::kStatusGood, listing.on ? "Name saved: stop and publish again to show it" : "Name saved");
        break;
    }
    case Field::HostPassword:
        hostPassword.text = text;
        SetStatus(coop_shop::kStatusGood, text.empty() ? "No password: anyone who sees the game can join" : "Password set (not saved: for this game start only)");
        if (listing.on) SetStatus(coop_shop::kStatusInfo, "Stop and publish again to use the new password");
        break;
    case Field::Directory: {
        coop_browser::Url url;
        std::string why;
        if (!text.empty() && !coop_browser::ParseMasterUrl(text, url, why)) { SetStatus(coop_shop::kStatusBad, "%s", why.c_str()); break; }
        if (listing.on) Unpublish("the directory changed");
        std::snprintf(masterUrl, sizeof(masterUrl), "%s", text.c_str());
        SaveSetting("MasterUrl", masterUrl);
        servers.clear();
        listLoaded = false;
        SetStatus(coop_shop::kStatusGood, "Directory saved");
        Refresh("new directory");
        break;
    }
    case Field::None:
        break;
    }
}

// ---------------------------------------------------------------- the panel

int RowCount(int t) {
    if (t == kServers) return servers.empty() ? 1 : static_cast<int>(servers.size());
    if (t == kCode) return 1;
    return kHostRows;
}
void Fit(int t) {
    const int count = RowCount(t);
    if (row[t] >= count) row[t] = count - 1;
    if (row[t] < 0) row[t] = 0;
    if (row[t] < top[t]) top[t] = row[t];
    if (row[t] >= top[t] + kRowsShown) top[t] = row[t] - kRowsShown + 1;
    if (top[t] < 0) top[t] = 0;
}
void Step(int d) {
    const int count = RowCount(tab);
    row[tab] = ((row[tab] + d) % count + count) % count;
}
const char* PortsLine() {
    static char text[96];
    std::snprintf(text, sizeof(text), "Players must reach UDP %u, %u and %u on this PC (or use a VPN)", localPort, localPort + 1000, localPort + 2000);
    return text;
}
void RowText(int t, int i, DWORD now, coop_shop::Row& r, char* detail, size_t detailSize) {
    r.style = coop_shop::kRowNormal;
    detail[0] = 0;
    const bool editHere = editing != Field::None;
    if (t == kServers) {
        if (servers.empty()) {
            const char* text = !DirectoryOk() ? "No directory set" : busy[static_cast<int>(Kind::List)] && !listLoaded ? "Loading..." :
                               listFailed ? "The list could not be loaded" : "No public games right now";
            std::snprintf(r.label, sizeof(r.label), "%s", text);
            r.style = coop_shop::kRowUnavailable;
            char why[120] = "";
            if (!DirectoryOk(why, sizeof(why))) std::snprintf(detail, detailSize, "%s", why);
            else if (listFailed) std::snprintf(detail, detailSize, "%s", listError);
            else std::snprintf(detail, detailSize, "Unlisted games are joined on the JOIN CODE tab. R refreshes.");
            return;
        }
        const coop_browser::Server& s = servers[static_cast<size_t>(i)];
        if (editHere && editing == Field::JoinPassword && editServer == i) {
            std::snprintf(r.label, sizeof(r.label), "Password: %s", field.Shown(36, true).c_str());
            std::snprintf(r.right, sizeof(r.right), "ENTER");
            std::snprintf(detail, detailSize, "%s needs a password. Enter joins, Esc cancels.", s.name);
            return;
        }
        std::snprintf(r.label, sizeof(r.label), "%s", s.name[0] ? s.name : "(no name)");
        coop_browser::FormatPlayers(s, r.right, sizeof(r.right));
        const bool other = !coop_browser::SameBuild(s.build, versionLabel.c_str());
        if (s.players >= s.maxPlayers) r.style = coop_shop::kRowTooPoor;
        if (other) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s%s%s", s.build[0] ? s.build : "unknown build", other ? "  (ANOTHER BUILD: cannot join)" : "",
                      s.players >= s.maxPlayers ? "  FULL" : s.isProtected ? "  password" : "  (the host sees your IP address)");
        return;
    }
    if (t == kCode) {
        if (editing == Field::Code) {
            std::snprintf(r.label, sizeof(r.label), "Invite code: %s", field.Shown(30, true).c_str());
            std::snprintf(r.right, sizeof(r.right), "ENTER");
            std::snprintf(detail, detailSize, "Type the code your friend sent (like K7QM-4TXD). Enter joins, Esc cancels.");
        } else {
            std::snprintf(r.label, sizeof(r.label), "Enter an invite code");
            std::snprintf(r.right, sizeof(r.right), "TYPE");
            std::snprintf(detail, detailSize, "Joins listed and unlisted games. The host sees your IP address.");
        }
        if (!DirectoryOk()) r.style = coop_shop::kRowUnavailable;
        return;
    }
    switch (i) {
    case kPublish:
        std::snprintf(r.label, sizeof(r.label), "%s", listing.on ? "Stop publishing" : "Publish this game");
        std::snprintf(r.right, sizeof(r.right), "%s", listing.pending ? "..." : listing.on ? (listing.listed ? "LISTED" : "UNLISTED") : "OFF");
        if (!DirectoryOk()) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", !Hosting() ? (InMainMenu() ? "To host: start a game of \"Story\" or \"Host Co-op\" (Host Co-op is published by itself)"
                                                                          : "Not hosting yet: pick host co-op or start a story game, then publish")
                                                : listing.on ? "Heartbeats every 25 s while the game runs; quitting drops it within 90 s"
                                                : PortsLine());
        if (!Hosting() && !listing.on) r.style = coop_shop::kRowTooPoor;
        return;
    case kName:
        if (editing == Field::HostName) std::snprintf(r.label, sizeof(r.label), "Name: %s", field.Shown(40, true).c_str());
        else std::snprintf(r.label, sizeof(r.label), "Name: %s", hostName);
        std::snprintf(r.right, sizeof(r.right), "%s", editing == Field::HostName ? "ENTER" : "EDIT");
        std::snprintf(detail, detailSize, "Shown in the list. Saved in DS2Profile.ini.");
        return;
    case kPassword:
        if (editing == Field::HostPassword) std::snprintf(r.label, sizeof(r.label), "Password: %s", field.Shown(36, true).c_str());
        else std::snprintf(r.label, sizeof(r.label), "Password: %s", hostPassword.text.empty() ? "none" : "set");
        std::snprintf(r.right, sizeof(r.right), "%s", editing == Field::HostPassword ? "ENTER" : "EDIT");
        std::snprintf(detail, detailSize, "Checked by the directory only. Empty = none. Never saved.");
        return;
    case kListed:
        std::snprintf(r.label, sizeof(r.label), "Show in the public list");
        std::snprintf(r.right, sizeof(r.right), "%s", listPublicly ? "YES" : "NO (CODE ONLY)");
        std::snprintf(detail, detailSize, "Unlisted games can only be joined with the invite code: best for friends");
        return;
    case kInvite:
        std::snprintf(r.label, sizeof(r.label), "Invite code: %s", listing.on && !listing.invite.empty() ? listing.invite.c_str() : "-");
        std::snprintf(r.right, sizeof(r.right), "%s", listing.on ? "COPY" : "");
        if (!listing.on) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Send it to friends: it admits without the password. Space copies it.");
        return;
    case kTickets:
        std::snprintf(r.label, sizeof(r.label), "Only players from this browser");
        std::snprintf(r.right, sizeof(r.right), "%s", requireTicket ? "YES" : "NO");
        std::snprintf(detail, detailSize, "%s", requireTicket ? "The password and invite code are checked by the game too: nobody joins by address"
                                                              : "Anyone who knows your address can join, password or not");
        return;
    case kRouter: {
        const LONG st = InterlockedCompareExchange(&upnp::state, 0, 0);
        std::snprintf(r.label, sizeof(r.label), "Open router ports (UPnP)");
        std::snprintf(r.right, sizeof(r.right), "%s", !openRouterPorts ? "OFF" : upnp::StateName(st));
        char text[160] = "";
        upnp::Detail(text, sizeof(text));
        if (!openRouterPorts) std::snprintf(detail, detailSize, "Off: forward UDP %u, %u, %u to this PC by hand, or use a VPN", localPort, localPort + 1000, localPort + 2000);
        else if (text[0]) std::snprintf(detail, detailSize, "%.95s", text);
        else std::snprintf(detail, detailSize, "Asks your router to forward UDP %u-%u while published", localPort, localPort + 2000);
        if (st == upnp::kFailed) r.style = coop_shop::kRowTooPoor;
        return;
    }
    case kDirectory: {
        if (editing == Field::Directory) std::snprintf(r.label, sizeof(r.label), "%s", field.Shown(46, true).c_str());
        else std::snprintf(r.label, sizeof(r.label), "%s", masterUrl[0] ? masterUrl : "Directory: not set");
        std::snprintf(r.right, sizeof(r.right), "%s", editing == Field::Directory ? "ENTER" : "EDIT");
        char why[120] = "";
        if (!DirectoryOk(why, sizeof(why)) && masterUrl[0]) std::snprintf(detail, detailSize, "%s", why);
        else std::snprintf(detail, detailSize, "The directory's address: https:// (http:// only on localhost or LAN/VPN)");
        return;
    }
    default:
        return;
    }
}
void PublishView(DWORD now) {
    coop_shop::View v;
    std::memset(&v, 0, sizeof(v));
    std::snprintf(v.title, sizeof(v.title), "SERVER BROWSER");
    if (tab == kServers) std::snprintf(v.credits, sizeof(v.credits), "%d GAME%s", static_cast<int>(servers.size()), servers.size() == 1 ? "" : "S");
    else if (listing.on) std::snprintf(v.credits, sizeof(v.credits), "PUBLISHED");
    // the line under the title: a join in progress, else the directory
    if (joinStartedAt && (lobby::role == lobby::Role::Join || now - joinStartedAt < 15000))
        std::snprintf(v.wave, sizeof(v.wave), "%s: %s", joinName, lobby::status);
    else {
        coop_browser::Url url;
        std::string why;
        if (coop_browser::ParseMasterUrl(masterUrl, url, why)) std::snprintf(v.wave, sizeof(v.wave), "%s%s", url.host.c_str(), url.secure ? "" : "  (HTTP, local)");
        else std::snprintf(v.wave, sizeof(v.wave), "NO DIRECTORY SET");
    }
    v.tabCount = kTabCount;
    for (int t = 0; t < kTabCount; ++t) std::snprintf(v.tabNames[t], sizeof(v.tabNames[t]), "%s", kTabNames[t]);
    v.tab = tab;
    Fit(tab);
    const int count = RowCount(tab);
    v.rowCapacity = kRowsShown;
    for (int i = top[tab]; i < count && v.rowCount < kRowsShown; ++i) {
        coop_shop::Row& r = v.rows[v.rowCount++];
        char detail[96];
        RowText(tab, i, now, r, detail, sizeof(detail));
        if (i == row[tab]) { r.style |= coop_shop::kRowSelected; std::snprintf(v.detail, sizeof(v.detail), "%s", detail); }
    }
    v.above = top[tab] > 0;
    v.below = top[tab] + v.rowCount < count;
    if (status[0] && now - statusAt < kStatusMs) { std::snprintf(v.status, sizeof(v.status), "%s", status); v.statusKind = statusKind; }
    if (editing != Field::None) std::snprintf(v.hint, sizeof(v.hint), "TYPE  ENTER OK  BACKSPACE DELETE  ESC CANCEL");
    else if (input.padLast) std::snprintf(v.hint, sizeof(v.hint), "LB/RB TAB  D-PAD ROW  A USE  X REFRESH  B CLOSE");
    else std::snprintf(v.hint, sizeof(v.hint), "A/D TAB  W/S ROW  SPACE OR CLICK USE  R REFRESH  %s CLOSE", keyLabel);
    if (editing != Field::None && input.padLast) std::snprintf(v.hint, sizeof(v.hint), "TYPE ON THE KEYBOARD  A OK  B CANCEL");
    if (published && std::memcmp(&v, &lastView, sizeof(v)) == 0) return;
    lastView = v;
    published = true;
    overlay::Publish(v);
}
bool CopyToClipboard(const std::string& text) {
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1)) {
        if (void* p = GlobalLock(memory)) {
            std::memcpy(p, text.c_str(), text.size() + 1);
            GlobalUnlock(memory);
            ok = SetClipboardData(CF_TEXT, memory) != nullptr;
        }
        if (!ok) GlobalFree(memory);
    }
    CloseClipboard();
    return ok;
}
void Use(DWORD now) {
    const int r = row[tab];
    if (tab == kServers) {
        if (servers.empty() || r < 0 || r >= static_cast<int>(servers.size())) { Refresh("used the empty list"); return; }
        const coop_browser::Server& s = servers[static_cast<size_t>(r)];
        if (!InMainMenu()) { SetStatus(coop_shop::kStatusBad, "Go back to the main menu to join a game"); return; }
        if (!coop_browser::SameBuild(s.build, versionLabel.c_str())) {
            SetStatus(coop_shop::kStatusBad, "%s runs another build (%s): both need the same DS2United.asi", s.name, s.build);
            return;
        }
        if (s.players >= s.maxPlayers) { SetStatus(coop_shop::kStatusBad, "%s is full", s.name); return; }
        (void)now;   // 0.1.3.267 (the user): one press joins
        if (s.isProtected) {
            editServer = r;
            std::snprintf(editServerId, sizeof(editServerId), "%s", s.id);
            BeginEdit(Field::JoinPassword, std::string(), coop_browser::kMaxPassword, true);
            return;
        }
        AskJoin(s, std::string());
        return;
    }
    if (tab == kCode) {
        char why[120];
        if (!DirectoryOk(why, sizeof(why))) { SetStatus(coop_shop::kStatusBad, "%s", why); return; }
        if (!InMainMenu()) { SetStatus(coop_shop::kStatusBad, "Go back to the main menu to join a game"); return; }
        BeginEdit(Field::Code, std::string(), 12, false);
        return;
    }
    switch (r) {
    case kPublish:
        if (listing.on) {
            Unpublish("stopped on the panel");
            SetStatus(coop_shop::kStatusInfo, "No longer published");
        } else if (listing.pending) {
            listing.pending = false;   // the answer is taken down again when it comes
            SetStatus(coop_shop::kStatusInfo, "Publishing cancelled");
        } else {
            if (!Hosting()) {   // 0.1.3.267: no publish-anyway second press
                SetStatus(coop_shop::kStatusInfo, "%s", InMainMenu() ? "Start a game of \"Story\" or \"Host Co-op\" first (Host Co-op is published by itself)"
                                                                     : "Not hosting yet: pick host co-op or start a story game first");
                return;
            }
            Publish();
        }
        return;
    case kName: BeginEdit(Field::HostName, hostName, coop_browser::kNameChars, false); return;
    case kPassword: BeginEdit(Field::HostPassword, std::string(), coop_browser::kMaxPassword, true); return;
    case kListed:
        listPublicly = !listPublicly;
        SaveSetting("ListPublicly", listPublicly ? "1" : "0");
        if (listing.on) SetStatus(coop_shop::kStatusInfo, "Stop and publish again to apply");
        return;
    case kInvite:
        if (!listing.on) return;
        if (CopyToClipboard(listing.invite)) SetStatus(coop_shop::kStatusGood, "Invite code %s copied", listing.invite.c_str());
        else SetStatus(coop_shop::kStatusBad, "Could not copy %s", listing.invite.c_str());
        return;
    case kTickets:
        requireTicket = !requireTicket;
        SaveSetting("RequireTicket", requireTicket ? "1" : "0");
        SetStatus(requireTicket ? coop_shop::kStatusGood : coop_shop::kStatusInfo, "%s",
                  requireTicket ? "Only players who join from the server browser get in" : "Anyone who knows your address can join now");
        return;
    case kRouter:
        openRouterPorts = !openRouterPorts;
        SaveSetting("OpenRouterPorts", openRouterPorts ? "1" : "0");
        if (!openRouterPorts) upnp::Close();
        else if (listing.on) upnp::Open(localPort);
        return;
    case kDirectory: BeginEdit(Field::Directory, masterUrl, sizeof(masterUrl) - 1, false); return;
    default: return;
    }
}

void Close(const char* why) {
    if (!open) return;
    if (editing != Field::None) EndEdit();
    open = false;
    published = false;
    overlay::Hide();
    overlay::SetPointer(false, 0, 0);
    InterlockedExchange(&shop::foreignPanel, 0);
    focusrate::PanelHolds(4, false);
    focusrate::padhold::SwallowHeld();   // the button that closed it never reaches the game's menu
    Line("closed (%s) after %lu s", why, static_cast<unsigned long>((GetTickCount() - openedAt) / 1000));
}
// Another panel takes the overlay (runtime_coop_debugmenu.inc).
void CloseForOther(const char* why) { Close(why); }
// [Browser] Native (27.11., first version): in the menus the browser opens on the game's own lobby
// screen (runtime_coop_nativelobby.inc browse): the games as its rows, select joins, quit goes back.
bool nativeWanted = false;
DWORD nativeRefreshAt = 0;
void NativeRows(DWORD now) {
    if (!nativelobby::Browsing()) return;
    if (now - nativeRefreshAt >= kRefreshMs) { nativeRefreshAt = now; Refresh("native browser"); }
    coop_lobby::Row rows[coop_lobby::kRows]{};
    unsigned n = 0;
    for (size_t i = 0; i < servers.size() && n < coop_lobby::kRows; ++i, ++n) {
        const coop_browser::Server& sv = servers[i];
        coop_lobby::Row& r = rows[n];
        r.flags = coop_lobby::kRowUsed | coop_lobby::kRowHost;
        r.machine = static_cast<uint8_t>(n + 1);
        r.xp = static_cast<uint32_t>(sv.players);   // the level column: the players in it
        std::snprintf(r.name, sizeof(r.name), "%s%.15s %d/%d", sv.isProtected ? "* " : "", sv.name, sv.players, sv.maxPlayers);
    }
    if (!n) { std::snprintf(rows[0].name, sizeof(rows[0].name), "%s", "NO GAMES LISTED"); rows[0].flags = coop_lobby::kRowUsed; n = 1; }
    nativelobby::SetBrowseRows(rows, n, now);
}
void Open(DWORD now);
// A row picked on the native screen: as Use on the SERVERS tab, without the second press (the
// screen asked once already); a protected game goes to the overlay browser for its password.
void NativeJoin(int index) {
    if (index < 0 || index >= static_cast<int>(servers.size())) { Refresh("native: an empty row"); return; }
    const coop_browser::Server& s = servers[static_cast<size_t>(index)];
    if (!coop_browser::SameBuild(s.build, versionLabel.c_str())) { notice::Show("THAT GAME RUNS ANOTHER BUILD"); return; }
    if (s.players >= s.maxPlayers) { notice::Show("THAT GAME IS FULL"); return; }
    nativelobby::CloseBrowse();
    if (s.isProtected) {
        tab = kServers;
        row[kServers] = index;
        nativeWanted = false;   // this once: the overlay browser, for the password
        Open(GetTickCount());
        nativeWanted = true;
        editServer = index;
        std::snprintf(editServerId, sizeof(editServerId), "%s", s.id);
        BeginEdit(Field::JoinPassword, std::string(), coop_browser::kMaxPassword, true);
        return;
    }
    AskJoin(s, std::string());
}
// ---------------------------------------------------------------- the Online Games page
// 0.1.3.407 (the user: "i want an in game server browser", "could the keyboard binding menu be
// used?"): the list on Options > Extra > Online Games (settings/extra_pages.inc), the game's own
// settings list. The key binding screen was never mapped by this mod and its rows rebind keys, so
// the page is the Controls list the Extra pages already fill. These are its way in; game thread.
// A game with a password, and an invite code, still go to the overlay panel for the typing: there
// the game's menu gets no keys, so a letter cannot move its cursor.
bool MenuAvailable() { return installed; }
LONG MenuGeneration() { return InterlockedCompareExchange(&listGeneration, 0, 0); }
int MenuCount() { return static_cast<int>(servers.size()); }
const coop_browser::Server* MenuServer(int i) { return i >= 0 && i < MenuCount() ? &servers[static_cast<size_t>(i)] : nullptr; }
const char* MenuBuild() { return versionLabel.c_str(); }
void MenuRefresh(const char* why) {
    if (!installed) return;
    LoadSettings();
    Refresh(why);
}
void MenuState(coop_browser_menu::ListState& st, DWORD now) {
    st.available = installed;
    st.loaded = listLoaded;
    st.failed = listFailed;
    st.error = listError;
    st.busy = busy[static_cast<int>(Kind::List)];
    st.count = MenuCount();
    st.listAge = listAt ? now - listAt : 0;
    st.status = status;
    st.statusAge = statusAt ? now - statusAt : 0xFFFFFFFFu;
    st.statusMs = kStatusMs;
}
void MenuStatus(uint8_t kind, const char* text) {
    SetStatus(kind, "%s", text);
    Line("online games page: %s", text);
}
// 0.1.3.408: the overlay panel, a field being typed in, or the lobby-screen browser has the keys,
// so the Extra page leaves them alone (Enter there submits a password or an invite code).
bool MenuBusy() { return open || editing != Field::None || nativelobby::Browsing(); }
// 0.1.3.411: Enter / A came as a new list took the game under the cursor away: nothing is joined
// (the cursor now sits on another game), and the top row says why.
void MenuLost() { MenuStatus(coop_shop::kStatusBad, "That game just left the list: pick again"); }
void MenuJoin(int index) {
    const coop_browser::Server* s = MenuServer(index);
    if (!installed) return;
    if (!s) { MenuRefresh("online games page: an empty row"); return; }
    if (!InMainMenu()) { MenuStatus(coop_shop::kStatusBad, "Go back to the main menu to join a game"); return; }
    if (const char* why = coop_browser_menu::Refusal(*s, versionLabel.c_str())) {
        char text[96];
        std::snprintf(text, sizeof(text), "%s: %s", s->name, !std::strcmp(why, "Full") ? "full" : "another DS2 United version");
        MenuStatus(coop_shop::kStatusBad, text);
        return;
    }
    if (s->isProtected) {
        tab = kServers;
        row[kServers] = index;
        const bool wanted = nativeWanted;
        nativeWanted = false;   // the overlay panel, for the password
        Open(GetTickCount());
        nativeWanted = wanted;
        editServer = index;
        std::snprintf(editServerId, sizeof(editServerId), "%s", s->id);
        BeginEdit(Field::JoinPassword, std::string(), coop_browser::kMaxPassword, true);
        Line("online games page: %s asks for a password: the overlay panel takes it", s->name);
        return;
    }
    Line("online games page: join %s", s->name);
    AskJoin(*s, std::string());
}
void MenuJoinCode() {
    if (!installed) return;
    char why[120];
    if (!DirectoryOk(why, sizeof(why))) { MenuStatus(coop_shop::kStatusBad, why); return; }
    if (!InMainMenu()) { MenuStatus(coop_shop::kStatusBad, "Go back to the main menu to join a game"); return; }
    tab = kCode;
    const bool wanted = nativeWanted;
    nativeWanted = false;
    Open(GetTickCount());
    nativeWanted = wanted;
    BeginEdit(Field::Code, std::string(), 12, false);
}
void MenuOpenPanel() {   // the rest of a list longer than the page
    if (!installed) return;
    tab = kServers;
    const bool wanted = nativeWanted;
    nativeWanted = false;
    Open(GetTickCount());
    nativeWanted = wanted;
}

void Open(DWORD now) {
    if (nativelobby::Browsing()) { nativelobby::CloseBrowse(); return; }   // its key again: closed
    if (nativeWanted && nativelobby::installed && InMainMenu() && !nativelobby::Browsing()) {
        if (shop::open) shop::Close("the server browser opened", coop_shop::GateOut::Open, false);
        if (debugmenu::open) debugmenu::Close("the server browser opened");
        LoadSettings();
        if (nativelobby::OpenBrowse(now)) {
            nativeRefreshAt = now;
            Refresh("native browser opened");
            InterlockedIncrement(&opens);
            return;
        }
    }
    if (shop::open) shop::Close("the server browser opened", coop_shop::GateOut::Open, false);
    if (debugmenu::open) debugmenu::Close("the server browser opened");
    spawnedit::CloseForOther("the server browser opened");   // 0.1.3.409
    LoadSettings();
    open = true;
    openedAt = now;
    published = false;
    if (!update.latest.empty())
        SetStatus(coop_shop::kStatusInfo, "Version %s is out (you have %s)%s%s", update.latest.c_str(), DS2UNITED_VERSION, update.url.empty() ? "" : ": ",
                  update.url.empty() ? "" : coop_browser::CleanText(update.url, 80).c_str());
    input.Reset();
    InterlockedExchange(&shop::foreignPanel, 1);
    focusrate::PanelHolds(4, true);
    InterlockedIncrement(&opens);
    drawCheckDone = false;
    framesAtOpen = InterlockedCompareExchange(&overlay::panelFrames, 0, 0);
    Line("opened (%s, overlay %s)", InMainMenu() ? "main menu" : "in a level", overlay::ready ? "ready" : "NOT READY");
    if (tab == kServers) Refresh("opened");
}

// 0.1.3.267 (the user: "if they have chosen to host-co-op to publish the game automatically"): the
// lobby turning host (the main menu's host co-op) publishes the game once ([Browser] AutoPublish=1)
void AutoPublishTick() {
    static bool wasHost = false;
    const bool host = lobby::role == lobby::Role::Host;
    if (host && !wasHost) {
        LoadSettings();
        char why[120] = "";
        if (autoPublish && !listing.on && !listing.pending && DirectoryOk(why, sizeof(why))) {
            Line("host co-op picked: publishing %s by itself (%s)", hostName, listPublicly ? "listed" : "unlisted");
            Publish();
        } else if (autoPublish && !listing.on && !listing.pending) {
            Line("host co-op picked: not published (%s)", why);
        }
    }
    wasHost = host;
}
void TickInner() {
    const DWORD now = GetTickCount();
    DrainResults();
    AutoPublishTick();
    NativeRows(now);
    UpdateTick(now);
    HeartbeatTick(now);
    const bool focused = necro::GameWindowFocused();
    auto down = [&](int vk) { return focused && vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    static bool menuNow = false;
    static DWORD menuReadAt = 0;
    if (now - menuReadAt >= 250) { menuReadAt = now; menuNow = InMainMenu(); }
    // held X on a controller ([Browser] PadHold), when the panels may open (debugmenu::PadAllowed)
    static focusrate::padhold::Hold padXHold;
    if (!debugmenu::installed) debugmenu::padAllowed = debugmenu::PadAllowed(now, menuNow, mpmap::LmState(nullptr) == coop_mpmap::kRunning);
    const bool padOk = debugmenu::padAllowed || open;
    focusrate::padhold::Want(focusrate::padhold::kBrowserButton, padHold && padOk && editing == Field::None);
    const bool padToggle = padHold && padXHold.Fired(focusrate::padhold::kBrowserButton, padOk) && focused;
    ReadLeftOf1(now);
    const bool keyDown = down(key) || (leftOf1 && down(leftOf1));   // 0.1.3.231: the key left of 1 on any layout
    if (editing == Field::None) {
        if (toggleEdge.Pressed(keyDown) || padToggle) {
            if (padToggle) input.padLast = true;
            if (open) Close(padToggle ? "held X" : "its key");
            else Open(now);
        }
    } else {
        toggleEdge.was = keyDown;
    }
    if (!open) {
        if (InterlockedCompareExchange(&focusrate::panelHolds, 0, 0) & 4) focusrate::PanelHolds(4, false);
        return;
    }
    // An open panel mutes the game's input: one that is not drawn must not freeze the menu
    // (the debug menu's lesson of 17.10.).
    if (!drawCheckDone && now - openedAt >= 1000) {
        drawCheckDone = true;
        if (InterlockedCompareExchange(&overlay::panelFrames, 0, 0) == framesAtOpen) { Close("nothing drawn: the input goes back to the game"); return; }
    }
    // the debug menu or the shop took the overlay over
    if (debugmenu::open || shop::open) { Close("another panel opened"); return; }
    if (editing != Field::None) {
        EditTick(now, focused);
        PublishView(now);
        return;
    }
    const panelinput::Frame f = input.Read(now, focused);
    if (f.back) { Close("the pad's B"); return; }
    if (f.tab >= 0 && f.tab < kTabCount && f.tab != tab) { tab = f.tab; if (tab == kServers) Refresh("tab"); }
    if (f.left) { tab = (tab + kTabCount - 1) % kTabCount; if (tab == kServers) Refresh("tab"); }
    if (f.right) { tab = (tab + 1) % kTabCount; if (tab == kServers) Refresh("tab"); }
    const int count = RowCount(tab);
    if (f.up) Step(-1);
    if (f.down) Step(1);
    if (f.scroll) Step(f.scroll);
    if (f.pageUp || f.pageDown) {
        row[tab] += f.pageDown ? kRowsShown : -kRowsShown;
        if (row[tab] < 0) row[tab] = 0;
        if (row[tab] >= count) row[tab] = count - 1;
    }
    if (f.hoverRow >= 0 && top[tab] + f.hoverRow < count) row[tab] = top[tab] + f.hoverRow;
    bool use = f.use;
    if (f.clickRow >= 0 && top[tab] + f.clickRow < count) {
        const int r = top[tab] + f.clickRow;
        if (r == row[tab]) use = true;
        else row[tab] = r;
    }
    if (refreshEdge.Pressed(down('R')) || f.refresh) { Refresh("R"); SetStatus(coop_shop::kStatusInfo, "Refreshing..."); }
    if (tab == kServers && now - listAt >= kRefreshMs) Refresh("every 15 s");
    if (use) Use(now);
    PublishView(now);
}
int TickFilter(unsigned code) {
    InterlockedIncrement(&faults);
    gate::Event("browser FAULT tick code %08X", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
// Game thread, from coop::Poll.
void Tick() {
    if (!installed) return;
    __try {
        TickInner();
    } __except (TickFilter(GetExceptionCode())) {
        if (InterlockedCompareExchange(&faults, 0, 0) >= 5) {
            installed = false;
            open = false;
            overlay::Hide();
            overlay::SetPointer(false, 0, 0);
            InterlockedExchange(&shop::foreignPanel, 0);
            focusrate::PanelHolds(4, false);
            gate::Event("browser: five faulted ticks, switched off for the session");
        }
    }
}

void Install(FILE* log, const std::string& iniPath) {
    ini = iniPath;
    logOut = log;
    enabled = GetPrivateProfileIntA("Browser", "Enabled", 1, ini.c_str()) != 0;
    if (!enabled) { std::fprintf(log, "server browser off ([Browser] Enabled=0)\n"); return; }
    key = GetPrivateProfileIntA("Browser", "Key", 0xC0, ini.c_str());
    padHold = GetPrivateProfileIntA("Browser", "PadHold", 1, ini.c_str()) != 0;
    nativeWanted = GetPrivateProfileIntA("Browser", "Native", 0, ini.c_str()) != 0;
    nativelobby::browseJoin = NativeJoin;
    std::fprintf(log, "server browser: %s\n", nativeWanted ? "on the game's own lobby screen in the menus ([Browser] Native=1, first version; the overlay panel when its hooks are missing)"
                                                         : "the overlay panel ([Browser] Native=0)");
    if (key <= 0 || key > 255) { std::fprintf(log, "server browser off ([Browser] Key=0)\n"); return; }
    // the exact build (the two link stamps the lobby compares): another build is never joined
    versionLabel = coop_browser::BuildLabel(DS2UNITED_VERSION, lobby::BuildId(), lobby::RandomizerId());
    char name[32] = "";
    // 0.1.3.231: the default key is named by its place (the key left of 1, scan code 0x29), not by
    // what VK_OEM_3 is on this layout (Ö on a German one)
    const UINT scan = key == 0xC0 ? 0x29u : MapVirtualKeyA(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
    if (!scan || !GetKeyNameTextA(static_cast<LONG>(scan << 16), name, sizeof(name))) std::snprintf(name, sizeof(name), "KEY %d", key);
    std::snprintf(keyLabel, sizeof(keyLabel), "%s", coop_browser::CleanText(name, 12).c_str());
    for (char* c = keyLabel; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
    if (!overlay::ready) overlay::Install(log, ini);
    installed = overlay::ready;
    installedAt = GetTickCount();
    if (installed) focusrate::HideKeyFromGame(key);
    std::fprintf(log, "server browser %s: key %d, build label '%s'\n", installed ? "on" : "OFF (the overlay did not install)", key, versionLabel.c_str());
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    const LONG values[] = {open ? 1 : 0, opens, refreshes, joinsAsked, joinsStarted, joinsRefused, publishes, heartbeats, heartbeatFailures, requestFailures,
                           faults, listing.on ? 1 : 0};
    static LONG last[sizeof(values) / sizeof(values[0])] = {-1};
    if (std::memcmp(last, values, sizeof(values)) == 0) return;
    std::memcpy(last, values, sizeof(values));
    std::fprintf(log, "server browser open=%ld opens=%ld refreshes=%ld joins asked=%ld started=%ld refused=%ld publishes=%ld heartbeats=%ld "
                      "heartbeat_failures=%ld request_failures=%ld faults=%ld published=%ld\n",
                 values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8], values[9], values[10], values[11]);
}
}  // namespace browser
