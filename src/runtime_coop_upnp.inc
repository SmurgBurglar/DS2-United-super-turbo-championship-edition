// Dead Space 2 United by Richard Hafer.
// Router ports by UPnP ([Browser] OpenRouterPorts): while this game is published in the server
// browser, the router is asked to forward the three UDP ports a host needs to this PC: [Coop]
// Port (the game), +1000 (the data channel) and +2000 (the lobby). Taken down again when the game
// stops being published. Windows' own UPnP NAT service does the talking (coop_upnp_com.h), on a
// thread of its own: finding the router can take seconds. A router with UPnP off, or behind
// CGNAT, cannot be helped this way; the HOST tab says so.
// A game that crashes while published leaves the forward in the router until the next publish
// and stop, or the router's restart (Windows' static mappings have no lease time).
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
namespace upnp {
enum State : LONG { kOff = 0, kWorking = 1, kOpen = 2, kFailed = 3, kClosed = 4 };
bool enabled = true;
volatile LONG state = kOff, wantOpen = 0, basePort = 0, opens = 0, closes = 0, failures = 0;
char detail[160] = "";
char localIp[32] = "";
SRWLOCK detailLock = SRWLOCK_INIT;
HANDLE wake = nullptr, worker = nullptr;
constexpr unsigned kOffsets[3] = {0, 1000, 2000};
constexpr wchar_t kDescription[] = L"DS2 United host";

void SetDetail(const char* format, ...) {
    AcquireSRWLockExclusive(&detailLock);
    va_list args;
    va_start(args, format);
    std::vsnprintf(detail, sizeof(detail), format, args);
    va_end(args);
    ReleaseSRWLockExclusive(&detailLock);
}
void Detail(char* out, size_t size) {
    AcquireSRWLockShared(&detailLock);
    std::snprintf(out, size, "%s", detail);
    ReleaseSRWLockShared(&detailLock);
}
// This PC's address toward the internet: a UDP connect sends nothing, it only picks the route.
bool OutboundIp(char* out, size_t size) {
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    to.sin_addr.s_addr = htonl(0xC0000201u);   // 192.0.2.1, a documentation address: never contacted
    sockaddr_in me{};
    int len = sizeof(me);
    const bool ok = ::connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0 && ::getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0;
    ::closesocket(s);
    if (!ok || !me.sin_addr.s_addr) return false;
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&me.sin_addr.s_addr);
    std::snprintf(out, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return true;
}
// 0.1.3.263 (the user could not join the PC's game from the Steam Deck on the same router: the PC
// runs NordVPN, OutboundIp gave the VPN card's 100.96.x, no home address went to the directory and the
// Deck was sent the public address, which the router does not loop back): the address of a card that
// is up, is Ethernet or Wi-Fi, has a gateway, and holds a private IPv4 (10/8, 172.16/12, 192.168/16).
// VirtualBox's host-only and WSL's cards have no gateway and are passed over.
bool LanCardIp(char* out, size_t size) {
    ULONG bytes = 16 * 1024;
    std::vector<unsigned char> buf(bytes);
    ULONG r = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                   reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &bytes);
    if (r == ERROR_BUFFER_OVERFLOW) {
        buf.resize(bytes);
        r = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                 reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &bytes);
    }
    if (r != NO_ERROR) return false;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || (a->IfType != IF_TYPE_ETHERNET_CSMACD && a->IfType != IF_TYPE_IEEE80211) || !a->FirstGatewayAddress) continue;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            const uint8_t* b = reinterpret_cast<const uint8_t*>(&reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr);
            const bool lan = b[0] == 10 || (b[0] == 172 && (b[1] & 0xF0) == 16) || (b[0] == 192 && b[1] == 168);
            if (!lan) continue;
            std::snprintf(out, size, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
            return true;
        }
    }
    return false;
}
IStaticPortMappingCollection* Collection(IUPnPNAT** natOut) {
    IUPnPNAT* nat = nullptr;
    *natOut = nullptr;
    if (FAILED(CoCreateInstance(coop_upnp_ids::kClsidUPnPNAT, nullptr, CLSCTX_INPROC_SERVER, coop_upnp_ids::kIidIUPnPNAT, reinterpret_cast<void**>(&nat))) || !nat)
        return nullptr;
    IStaticPortMappingCollection* mappings = nullptr;
    // S_OK with no collection: Windows found no UPnP router
    if (FAILED(nat->get_StaticPortMappingCollection(&mappings)) || !mappings) {
        nat->Release();
        return nullptr;
    }
    *natOut = nat;
    return mappings;
}
void DoOpen(unsigned port) {
    InterlockedExchange(&state, kWorking);
    if (!OutboundIp(localIp, sizeof(localIp))) {
        InterlockedExchange(&state, kFailed);
        InterlockedIncrement(&failures);
        SetDetail("this PC's network address could not be read");
        return;
    }
    IUPnPNAT* nat = nullptr;
    IStaticPortMappingCollection* mappings = Collection(&nat);
    if (!mappings) {
        InterlockedExchange(&state, kFailed);
        InterlockedIncrement(&failures);
        SetDetail("the router does not answer UPnP: switch UPnP on in the router, or forward UDP %u, %u, %u to %s by hand", port, port + 1000, port + 2000, localIp);
        return;
    }
    wchar_t wideIp[32] = L"";
    MultiByteToWideChar(CP_ACP, 0, localIp, -1, wideIp, 32);
    BSTR protocol = SysAllocString(L"UDP"), client = SysAllocString(wideIp), description = SysAllocString(kDescription);
    unsigned added = 0;
    HRESULT last = S_OK;
    for (unsigned offset : kOffsets) {
        IStaticPortMapping* mapping = nullptr;
        const long p = static_cast<long>(port + offset);
        const HRESULT hr = mappings->Add(p, protocol, p, client, VARIANT_TRUE, description, &mapping);
        if (SUCCEEDED(hr) && mapping) { ++added; mapping->Release(); }
        else last = hr;
    }
    SysFreeString(protocol);
    SysFreeString(client);
    SysFreeString(description);
    mappings->Release();
    nat->Release();
    if (added == 3) {
        InterlockedExchange(&state, kOpen);
        InterlockedIncrement(&opens);
        SetDetail("the router forwards UDP %u, %u, %u to this PC (%s)", port, port + 1000, port + 2000, localIp);
    } else {
        InterlockedExchange(&state, kFailed);
        InterlockedIncrement(&failures);
        SetDetail("the router refused %u of the 3 ports (error %08lX): another PC may hold them; forward UDP %u-%u by hand", 3 - added,
                  static_cast<unsigned long>(last), port, port + 2000);
    }
}
void DoClose(unsigned port) {
    IUPnPNAT* nat = nullptr;
    IStaticPortMappingCollection* mappings = Collection(&nat);
    if (mappings) {
        BSTR protocol = SysAllocString(L"UDP");
        for (unsigned offset : kOffsets) mappings->Remove(static_cast<long>(port + offset), protocol);
        SysFreeString(protocol);
        mappings->Release();
        nat->Release();
    }
    InterlockedExchange(&state, kClosed);
    InterlockedIncrement(&closes);
    SetDetail("the router's forwards were taken down");
}
DWORD WINAPI Worker(LPVOID) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    bool opened = false;
    unsigned openedPort = 0;
    for (;;) {
        WaitForSingleObject(wake, INFINITE);
        const bool want = InterlockedCompareExchange(&wantOpen, 0, 0) != 0;
        const unsigned port = static_cast<unsigned>(InterlockedCompareExchange(&basePort, 0, 0));
        if (!com) {
            InterlockedExchange(&state, kFailed);
            SetDetail("Windows' COM could not start on the router thread");
            continue;
        }
        if (want && (!opened || openedPort != port)) {
            if (opened) DoClose(openedPort);
            DoOpen(port);
            opened = InterlockedCompareExchange(&state, 0, 0) == kOpen;
            openedPort = port;
        } else if (!want && opened) {
            DoClose(openedPort);
            opened = false;
        }
    }
}
bool Start() {
    if (worker) return true;
    wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    worker = wake ? CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr) : nullptr;
    return worker != nullptr;
}
// The server browser: published (open) or not (close). Any thread.
void Open(unsigned port) {
    if (!enabled) return;
    if (!Start()) { InterlockedExchange(&state, kFailed); SetDetail("the router thread did not start"); return; }
    InterlockedExchange(&basePort, static_cast<LONG>(port));
    InterlockedExchange(&wantOpen, 1);
    InterlockedExchange(&state, kWorking);
    SetEvent(wake);
}
void Close() {
    if (!worker) return;
    InterlockedExchange(&wantOpen, 0);
    SetEvent(wake);
}
const char* StateName(LONG s) {
    switch (s) {
    case kWorking: return "ASKING";
    case kOpen: return "OPEN";
    case kFailed: return "FAILED";
    case kClosed: return "CLOSED";
    default: return "OFF";
    }
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = state + opens * 5 + closes * 7 + failures * 11;
    if (sum == last) return;
    last = sum;
    char text[160];
    Detail(text, sizeof(text));
    std::fprintf(log, "upnp state=%s opens=%ld closes=%ld failures=%ld: %s\n", StateName(state), opens, closes, failures, text[0] ? text : "-");
}
}  // namespace upnp
