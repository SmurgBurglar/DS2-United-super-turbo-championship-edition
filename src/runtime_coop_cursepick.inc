// Dead Space 2 United by Richard Hafer.
// 0.192: one set of cursed enemies for every machine (the user: "each machine picks its own cursed
// enemies: fix this"). A spawned enemy's GUID (+0x24) is its kind's on every machine, so nothing
// per enemy is shared but TNL's ghost index: the host's GhostConnection to each partner keeps a
// GhostInfo per object it mirrors (the array at connection +0x1F8, the objects below +0x200 in use;
// a GhostInfo: +0x00 the NetObject (the entity's proxy, [entity +0x5C] +0x0C), +0x28 the ghost
// index, +0x2C its slot in the array), and the partner's connection lists its ghosts by that index
// (connection +0x20C, 1024 proxies). So the host picks (escalation::Picked, its own enemies), and
// once a second tells each partner which of its ghost indices carry which curses (survnet kind 32,
// to that partner alone). The partner maps the indices to its own copies; its picks are those.
// Every GhostInfo is checked (the proxy's vtable, the index range, the slot) before it is used; a
// partner without a fresh list (3 s) picks for itself as before.
namespace cursepick {
constexpr uint32_t kGhostArray = 0x1F8, kGhostFreeIndex = 0x200, kLocalGhosts = 0x20C, kInfoObject = 0x00, kInfoIndex = 0x28, kInfoSlot = 0x2C;
constexpr unsigned kMaxGhosts = 1024;
constexpr uint8_t kKind = 32;
// the per-enemy curses shared (bit = curse number)
constexpr int kShared[] = {survival_curses::kFrail, survival_curses::kThickSkin, survival_curses::kStasisJam, survival_curses::kPhantom,
                           survival_curses::kMiasma, survival_curses::kRegeneration, survival_curses::kPoverty,
                           survival_curses::kTwitchy};   // 0.1.3.386: the twitchy spot shows on the same enemies everywhere
volatile LONG sentPackets = 0, entriesSent = 0, infoMismatch = 0, receivedPackets = 0, resolved = 0, unresolved = 0;
// --- host ---
struct HostPick { uint32_t proxy; uint16_t mask; };
HostPick hostPicks[256]{};
unsigned hostPickCount = 0;
DWORD sentAt = 0;
uint16_t MaskOf(uint32_t entity) {
    uint16_t m = 0;
    for (const int c : kShared) if (escalation::Picked(entity, c)) m = static_cast<uint16_t>(m | (1u << c));
    return m;
}
void BuildHostPicks() {
    hostPickCount = 0;
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096 && hostPickCount < std::size(hostPicks); ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0, proxy = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown &&
                !IsPlayerOrNecroEntity(object) && Read(object + 0x5C + 0x0C, &proxy, 4) && proxy) {
                const uint16_t m = MaskOf(object);
                if (m && hostPickCount < std::size(hostPicks)) hostPicks[hostPickCount++] = HostPick{proxy, m};
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
uint16_t HostMaskOfProxy(uint32_t proxy) {
    for (unsigned i = 0; i < hostPickCount; ++i) if (hostPicks[i].proxy == proxy) return hostPicks[i].mask;
    return 0;
}
void SendTo(unsigned slot, const survnet::Packet& p) {
    if (slot >= coop_peers::kMaxPeers) return;
    const auto& peer = peerTable.peers[slot];
    if (!peer.Addressable() || dataSock == INVALID_SOCKET) return;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = peer.ip;
    to.sin_port = peer.port;
    if (::sendto(dataSock, reinterpret_cast<const char*>(&p), sizeof(p), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == sizeof(p)) {
        traffic::Note(&p, sizeof(p), 1);
        InterlockedIncrement(&sentPackets);
    }
}
void HostTick(DWORD now) {
    if (now - sentAt < 1000) return;
    sentAt = now;
    bool any = false;
    for (const int c : kShared) any = any || escalation::Share(c) > 0;
    if (!any) return;
    BuildHostPicks();
    uint32_t iface = 0, count = 0, array = 0;
    if (!session || !Read(session + kSessionInterface, &iface, 4) || !iface || !Read(iface + kInterfaceConnectionCount, &count, 4) ||
        !Read(iface + kInterfaceConnectionArray, &array, 4))
        return;
    const uint16_t wave = static_cast<uint16_t>(InterlockedCompareExchange(&escalation::wave, 0, 0));
    for (uint32_t i = 0; i < count && i < 16; ++i) {
        uint32_t c = 0, state = 0, ghosts = 0, used = 0;
        if (!Read(array + 4 * i, &c, 4) || !c || !Read(c + kConnectionState, &state, 4) || state != 7) continue;
        if (!Read(c + kGhostArray, &ghosts, 4) || !ghosts || !Read(c + kGhostFreeIndex, &used, 4) || used > kMaxGhosts) continue;
        const unsigned slot = templates::SlotOfConnection(c);
        // entries: ghost index (u16) and mask (u16); 33 a packet after the wave and the count
        constexpr unsigned kPer = (sizeof(survnet::Packet::text) - 4) / 4;
        uint16_t entries[kPer * 2]{};
        unsigned n = 0, total = 0, part = 0;
        auto flush = [&]() {
            survnet::Packet p{survnet::kMagic, survnet::kVersion, kKind, 0, peerReadiness.token, ++survnet::seqOut, {}};
            const uint16_t head[2] = {wave, static_cast<uint16_t>(n | (part++ << 8))};   // the count, the part (0: a new list)
            std::memcpy(p.text, head, 4);
            std::memcpy(p.text + 4, entries, n * 4);
            SendTo(slot, p);
            total += n;
            n = 0;
        };
        for (uint32_t k = 0; k < used; ++k) {
            uint32_t info = 0, object = 0, index = 0, at = 0, vt = 0;
            if (!Read(ghosts + 4 * k, &info, 4) || !info) continue;
            if (!Read(info + kInfoObject, &object, 4) || !Read(info + kInfoIndex, &index, 4) || !Read(info + kInfoSlot, &at, 4)) continue;
            if (index >= kMaxGhosts || at != k || !object || !Read(object, &vt, 4) || vt != base + kNetProxyVtable) {
                if (InterlockedIncrement(&infoMismatch) <= 5)
                    gate::Event("cursepick: GhostInfo %08X (slot %u) does not read as expected (object %08X vtable %08X index %u at %u): not sent", info, k, object,
                                vt ? vt - static_cast<uint32_t>(base) : 0u, index, at);
                continue;
            }
            const uint16_t m = HostMaskOfProxy(object);
            if (!m) continue;
            entries[n * 2] = static_cast<uint16_t>(index);
            entries[n * 2 + 1] = m;
            if (++n == kPer) flush();
        }
        if (n || !total) flush();   // an empty list too: the partner knows the host decides
        InterlockedExchangeAdd(&entriesSent, static_cast<LONG>(total));
        static unsigned logged = 0;
        if (logged < 10 && total) { ++logged; gate::Event("cursepick: wave %u: %u cursed enemies told to the partner in slot %u (%u ghosts)", wave, total, slot, used); }
    }
}
// --- partner ---
struct ClientPick { uint32_t entity; uint16_t mask; };
ClientPick clientPicks[256]{};
unsigned clientPickCount = 0;
DWORD clientAt = 0;
SRWLOCK lock = SRWLOCK_INIT;
uint32_t HostConnection() {
    uint32_t iface = 0, count = 0, array = 0;
    if (!session || !Read(session + kSessionInterface, &iface, 4) || !iface || !Read(iface + kInterfaceConnectionCount, &count, 4) ||
        !Read(iface + kInterfaceConnectionArray, &array, 4))
        return 0;
    for (uint32_t i = 0; i < count && i < 16; ++i) {
        uint32_t c = 0, state = 0, locals = 0;
        if (Read(array + 4 * i, &c, 4) && c && Read(c + kConnectionState, &state, 4) && state == 7 && Read(c + kLocalGhosts, &locals, 4) && locals) return c;
    }
    return 0;
}
// From survnet::OnPacket on a partner (the receive thread): the list resolved to our own copies.
void OnPacket(const char* text, size_t size) {
    if (size < 4) return;
    uint16_t head[2]{};
    std::memcpy(head, text, 4);
    const unsigned part = head[1] >> 8;
    const unsigned n = std::min<unsigned>(head[1] & 0xFFu, static_cast<unsigned>((size - 4) / 4));
    InterlockedIncrement(&receivedPackets);
    const uint32_t c = HostConnection();
    uint32_t locals = 0;
    if (c) Read(c + kLocalGhosts, &locals, 4);
    // proxy -> entity: every enemy here by its proxy
    static uint32_t proxies[512], entities[512];
    unsigned known = 0;
    uint32_t sim = 0;
    if (Read(base + 0x1C1C0A0, &sim, 4) && sim)
        for (uint32_t b = 0; b < 4096 && known < 512; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0, vt = 0, proxy = 0;
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown &&
                    Read(object + 0x5C + 0x0C, &proxy, 4) && proxy && known < 512) { proxies[known] = proxy; entities[known++] = object; }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    ClientPick fresh[256]{};
    unsigned freshCount = 0, missing = 0;
    for (unsigned k = 0; k < n && freshCount < 256; ++k) {
        uint16_t e[2]{};
        std::memcpy(e, text + 4 + k * 4, 4);
        uint32_t proxy = 0;
        if (!locals || e[0] >= kMaxGhosts || !Read(locals + 4u * e[0], &proxy, 4) || !proxy) { ++missing; continue; }
        unsigned j = 0;
        while (j < known && proxies[j] != proxy) ++j;
        if (j == known) { ++missing; continue; }
        fresh[freshCount++] = ClientPick{entities[j], e[1]};
    }
    AcquireSRWLockExclusive(&lock);
    if (part == 0) clientPickCount = 0;   // a new list; its further parts are added
    for (unsigned k = 0; k < freshCount && clientPickCount < 256; ++k) clientPicks[clientPickCount++] = fresh[k];
    clientAt = Stamp(GetTickCount());
    ReleaseSRWLockExclusive(&lock);
    InterlockedExchangeAdd(&resolved, static_cast<LONG>(freshCount));
    InterlockedExchangeAdd(&unresolved, static_cast<LONG>(missing));
    static unsigned logged = 0;
    if (logged < 10 && (n || missing)) { ++logged; gate::Event("cursepick: the host's list for wave %u: %u cursed, %u found here, %u not (yet) here", head[0], n, freshCount, missing); }
}
// -1: no fresh list (pick here as before); else whether the host cursed this copy with `curse`.
int ClientPicked(uint32_t entity, int curse) {
    AcquireSRWLockShared(&lock);
    const bool fresh = clientAt && GetTickCount() - clientAt < 3000;
    int out = fresh ? 0 : -1;
    if (fresh)
        for (unsigned i = 0; i < clientPickCount; ++i)
            if (clientPicks[i].entity == entity) { out = (clientPicks[i].mask >> curse) & 1; break; }
    ReleaseSRWLockShared(&lock);
    return out;
}
// 0.1.3.271: the campaign curse's state to every partner, once a second (survnet kind 33)
DWORD campaignSentAt = 0;
void CampaignTick(DWORD now) {
    if (now - campaignSentAt < 1000) return;
    campaignSentAt = now;
    {   // 0.1.3.272: the GAMEPLAY tab's curse levels (survnet kind 34), always: a partner clears them when they stop
        survnet::Packet p{survnet::kMagic, survnet::kVersion, 34, 0, peerReadiness.token, ++survnet::seqOut, {}};
        escalation::curselevel::Bytes(p.text);
        for (unsigned slot = 0; slot < coop_peers::kMaxPeers; ++slot) SendTo(slot, p);
    }
    LONG s[16]{};
    if (!escalation::campaigncurse::StateToSend(s)) return;
    survnet::Packet p{survnet::kMagic, survnet::kVersion, 33, 0, peerReadiness.token, ++survnet::seqOut, {}};
    static_assert(sizeof(s) <= sizeof(p.text), "campaign curse packet");
    std::memcpy(p.text, s, sizeof(s));
    for (unsigned slot = 0; slot < coop_peers::kMaxPeers; ++slot) SendTo(slot, p);
}
void Tick(DWORD now) {
    if (!network) return;
    if (IsHost()) { HostTick(now); CampaignTick(now); }
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = sentPackets + entriesSent * 3 + infoMismatch * 7 + receivedPackets * 11 + resolved * 13 + unresolved * 17;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "cursepick host: packets=%ld entries=%ld ghostinfo_mismatch=%ld | partner: packets=%ld found=%ld not_found=%ld\n", sentPackets, entriesSent,
                 infoMismatch, receivedPackets, resolved, unresolved);
}
}  // namespace cursepick
