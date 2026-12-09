// Dead Space 2 United by Richard Hafer.
// [Scoreboard] RigMissionPage: the RIG menu's mission (objectives) page is a scoreboard. Each
// player is a row on the left (name and kills, most kills first; up / down moves between them
// like between objectives), and the selected player's tracked stats fill the detail panel on the
// right (coop_scoreboard.h). The game's own objectives follow as the last rows.
//
// The page (ObjectivesSubscreenSM, vtable 0x01B7924C; read from the game's code 9.12.):
// - +0x50 the player, +0x70 the objective list it shows: the player's own (player +0xF78), set
//   when the page is made (0x010C0ABC). The list: +0x14 the cursor node, +0x18 the first node,
//   +0x20 non-zero when it has nodes, +0x30 how many; a node is [objective, next node].
// - +0x114 the selected row (12 rows at most: +0x74 + 12 * row the row's elements, +0x7C its text).
// - The actions (0x010CF9D0, [esp+0x10] the action at its start): 0x1B load (the cursor to the
//   first node, the row the game remembers in 0x020AAC6C), 0x19 one row laid out (0x010A48F0 its
//   frame, 0x010A4D70 its text: the objective +0x440, "%s (%d/%d)" when its data +0x4C > 1), then
//   the cursor on; 0x1A the detail panel (0x010A4A20: the objective +0x444), 0x1C / 0x1D next /
//   previous row, 0x1E / 0x1F a row highlighted / let go, 0x21 rows with +0x451 set laid out again.
// - The conditions (0x010A4530, +0x70 read by 0x0D / 0x0E: more rows to lay out?).
// - An objective: +0x0C its data (+0x00 / +0x10 the row frame's effect GUID, +0x20 the highlight's,
//   +0x30.. its text hashes, +0x4C a count, +0x50 / +0x60 / +0x70 / +0x80 a colour each, picked
//   by the objective +0x6C, read with movaps: 16-byte aligned), +0x68 a number for the count,
//   +0x440 its line, +0x444 its long text, +0x451 "changed".
// Here, at both entries, the page's list becomes a list of ours: a node per player, its object a
// copy of nothing but those fields (the row look: a real objective's data, copied, its count 0),
// then the game's own objectives (their nodes point at the real objects). Nothing in the game
// frees a list node or an objective through the page. The look is kept in DS2Profile.ini
// [MissionScoreboard] for maps with no objective to copy it from.
namespace missionboard {
bool wanted = true, hooked = false;
safetyhook::MidHook actionHook, condHook;
constexpr uint32_t kActionRva = 0xCCF9D0, kCondRva = 0xCA4530, kVtableRva = 0x177924C;
// push ebp / mov ebp,esp / and esp,-10h / sub esp,34h / push ebx / push esi / mov esi,ecx / mov ecx,[ebp+14h]
const unsigned char kActionHead[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x34, 0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x4D, 0x14};
// mov edx,[esp+0Ch] / push ebx / push esi / mov esi,ecx / lea ecx,[edx-0Bh] / xor al,al
const unsigned char kCondHead[] = {0x8B, 0x54, 0x24, 0x0C, 0x53, 0x56, 0x8B, 0xF1, 0x8D, 0x4A, 0xF5, 0x32, 0xC0};
constexpr uint32_t kSmPlayer = 0x50, kSmList = 0x70, kSmRow = 0x114, kPlayerObjectives = 0xF78;
constexpr uint32_t kListCursor = 0x14, kListFirst = 0x18, kListAny = 0x20, kListCount = 0x30;
constexpr uint32_t kObjData = 0x0C, kObjNumber = 0x68, kObjColour = 0x6C, kObjLine = 0x440, kObjLong = 0x444, kObjChanged = 0x451;
constexpr uint32_t kActionLoad = 0x1B, kActionDetail = 0x1A;
constexpr unsigned kRows = 12, kObjBytes = 0x460, kDataBytes = 0xA0, kDataCount = 0x4C, kListBytes = 0x40, kWalkMax = 64;

struct alignas(16) Obj { unsigned char b[kObjBytes]; };
struct alignas(16) Data { unsigned char b[kDataBytes]; };
struct alignas(16) List { unsigned char b[kListBytes]; };
Obj objs[kRows]{};
Data look{};
bool haveLook = false;
const char* lookFrom = "nothing";
List list{};
uint32_t nodes[kRows][2]{};
char lines[kRows][48]{}, details[kRows][420]{};
uint32_t rowToken[kRows]{};
unsigned rowCount = 0, playerRows = 0;

SRWLOCK lock = SRWLOCK_INIT;
coop_scoreboard::Board board;
uint32_t sequence = 0;
DWORD sentAt = 0;
volatile LONG swaps = 0, restores = 0, refreshes = 0, noLook = 0, sent = 0, received = 0, refused = 0, faults = 0;
bool noLookLogged = false, firstLogged = false;
DWORD lookTriedAt = 0;

int Filter(unsigned) { InterlockedIncrement(&faults); return EXCEPTION_EXECUTE_HANDLER; }
uint32_t Addr(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
template <class T> void Put(unsigned char* at, T v) { std::memcpy(at, &v, sizeof(T)); }

// This player's stats now (any thread).
coop_scoreboard::Packet Mine() {
    AcquireSRWLockShared(&buffs::killstats::lock);
    const coop_killstats::Tally run = buffs::killstats::run, wave = buffs::killstats::wave;
    const buffs::killstats::accuracy::Count acc = buffs::killstats::accuracy::run;
    const LONG w = buffs::killstats::runWave;
    ReleaseSRWLockShared(&buffs::killstats::lock);
    AcquireSRWLockShared(&buffs::wavestats::lock);
    const float lost = buffs::wavestats::runDamage;
    ReleaseSRWLockShared(&buffs::wavestats::lock);
    char name[24];
    return coop_scoreboard::Make(peerReadiness.token ? peerReadiness.token : 1u, sequence, nameplate::OwnName(name), run, w > 0 ? static_cast<unsigned>(w) : 0u,
                                 wave.total, acc.shots, acc.hits, lost);
}

// The co-op loop: this player's stats to everyone every 3 s.
void Tick(DWORD now) {
    if (!hooked || !network || now - sentAt < 3000) return;
    sentAt = now;
    ++sequence;
    const coop_scoreboard::Packet p = Mine();
    if (SendToPeers(&p, sizeof(p)) > 0) InterlockedIncrement(&sent);
}
// The receive loop (runtime_coop.inc): true when it was a scoreboard packet (then relayed there).
bool Receive(const void* data, int size) {
    if (size != static_cast<int>(sizeof(coop_scoreboard::Packet))) return false;
    coop_scoreboard::Packet p{};
    std::memcpy(&p, data, sizeof(p));
    if (p.magic != coop_scoreboard::kMagic) return false;
    if (!coop_scoreboard::Valid(p) || p.token == peerReadiness.token || !KnownPeerToken(p.token)) { InterlockedIncrement(&refused); return true; }
    AcquireSRWLockExclusive(&lock);
    board.Put(p, GetTickCount());
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&received);
    return true;
}

// The row look: a real objective's data (copied: values only, GUIDs, hashes and colours), kept
// in DS2Profile.ini for a map without objectives.
void SaveLook() {
    if (mpnative::profilePath.empty()) return;
    char hex[kDataBytes * 2 + 1];
    for (unsigned i = 0; i < kDataBytes; ++i) std::snprintf(hex + i * 2, 3, "%02X", look.b[i]);
    WritePrivateProfileStringA("MissionScoreboard", "RowLook", hex, mpnative::profilePath.c_str());
}
bool LoadLook() {
    if (mpnative::profilePath.empty()) return false;
    char hex[kDataBytes * 2 + 8] = "";
    GetPrivateProfileStringA("MissionScoreboard", "RowLook", "", hex, sizeof(hex), mpnative::profilePath.c_str());
    if (std::strlen(hex) != kDataBytes * 2) return false;
    Data d{};
    for (unsigned i = 0; i < kDataBytes; ++i) {
        const char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
        char* end = nullptr;
        const unsigned long v = std::strtoul(pair, &end, 16);
        if (end != pair + 2) return false;
        d.b[i] = static_cast<unsigned char>(v);
    }
    uint32_t g[4];
    std::memcpy(g, d.b, 16);
    if (!(g[0] | g[1] | g[2] | g[3])) return false;
    look = d;
    return true;
}
bool TakeLook(uint32_t realObj) {
    uint32_t data = 0;
    Data d{};
    if (!realObj || !Read(realObj + kObjData, &data, 4) || data < 0x10000 || !Read(data, d.b, kDataBytes)) return false;
    uint32_t g[4];
    std::memcpy(g, d.b, 16);
    if (!(g[0] | g[1] | g[2] | g[3])) return false;
    Put<uint32_t>(d.b + kDataCount, 0);   // no "(n/m)" after a name
    const bool changed = !haveLook || std::memcmp(d.b, look.b, kDataBytes) != 0;
    look = d;
    haveLook = true;
    lookFrom = "an objective of this map";
    if (changed) {
        SaveLook();
        uint32_t h[4];
        std::memcpy(h, d.b + 0x20, 16);
        gate::Event("mission scoreboard: row look taken from objective %08X (data %08X): frame %08X-%08X, highlight %08X-%08X; saved to DS2Profile.ini", realObj, data, g[0],
                    g[3], h[0], h[3]);
    }
    return true;
}

// The texts of every row (from the packets now).
void Texts(const coop_scoreboard::Packet* rows, unsigned n) {
    for (unsigned i = 0; i < n && i < kRows; ++i) {
        coop_scoreboard::Row(rows[i], lines[i], sizeof(lines[i]));
        coop_scoreboard::Detail(rows[i], details[i], sizeof(details[i]));
        rowToken[i] = rows[i].token;
    }
}
// Everyone's packets, most kills first: this player's now, the others' heard within 60 s.
unsigned Players(coop_scoreboard::Packet* out, bool* local, unsigned cap) {
    const coop_scoreboard::Packet mine = Mine();
    unsigned n = 0;
    out[n] = mine;
    local[n++] = true;
    const DWORD now = GetTickCount();
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < board.n && n < cap; ++i) {
        const auto& e = board.e[i];
        if (now - e.at > 60000 || e.p.token == mine.token || !KnownPeerToken(e.p.token)) continue;
        out[n] = e.p;
        local[n++] = false;
    }
    ReleaseSRWLockShared(&lock);
    for (unsigned i = 1; i < n; ++i)
        for (unsigned j = i; j > 0 && coop_scoreboard::Before(out[j], local[j], out[j - 1], local[j - 1]); --j) {
            std::swap(out[j], out[j - 1]);
            std::swap(local[j], local[j - 1]);
        }
    return n;
}

// The list of ours: the players, then the game's objectives (at most 12 rows together).
bool Build(uint32_t real) {
    uint32_t first = 0, count = 0, firstObj = 0, colour = 0;
    Read(real + kListFirst, &first, 4);
    Read(real + kListCount, &count, 4);
    if (first) Read(first, &firstObj, 4);
    if (firstObj && TakeLook(firstObj)) Read(firstObj + kObjColour, &colour, 4);
    if (!haveLook && LoadLook()) { haveLook = true; lookFrom = "DS2Profile.ini"; }
    if (!haveLook) {
        InterlockedIncrement(&noLook);
        if (!noLookLogged) {
            noLookLogged = true;
            gate::Event("mission scoreboard: NOT shown: this map has no objective to copy the row look from and none is saved yet (open the mission page once on a campaign map)");
        }
        return false;
    }
    if (colour > 3) colour = 0;
    coop_scoreboard::Packet rows[kRows];
    bool local[kRows];
    const unsigned players = Players(rows, local, kRows);
    Texts(rows, players);
    unsigned n = 0;
    for (; n < players; ++n) {
        unsigned char* o = objs[n].b;
        std::memset(o, 0, kObjBytes);
        Put<uint32_t>(o + kObjData, Addr(look.b));
        Put<uint32_t>(o + kObjNumber, 0);
        Put<uint32_t>(o + kObjColour, colour);
        Put<uint32_t>(o + kObjLine, Addr(lines[n]));
        Put<uint32_t>(o + kObjLong, Addr(details[n]));
        nodes[n][0] = Addr(o);
    }
    playerRows = n;
    // the game's own objectives after them, as they are
    uint32_t node = first;
    for (unsigned walked = 0; node && walked < kWalkMax && n < kRows; ++walked) {
        uint32_t obj = 0, next = 0;
        if (!Read(node, &obj, 4) || !Read(node + 4, &next, 4)) break;
        if (obj) nodes[n++][0] = obj;
        node = next;
    }
    for (unsigned i = 0; i < n; ++i) nodes[i][1] = i + 1 < n ? Addr(nodes[i + 1]) : 0;
    rowCount = n;
    std::memset(list.b, 0, kListBytes);
    Read(real, list.b, kListBytes);   // whatever else the game keeps there
    Put<uint32_t>(list.b + kListFirst, Addr(nodes[0]));
    Put<uint32_t>(list.b + kListCursor, Addr(nodes[0]));
    Put<uint32_t>(list.b + kListAny, 1);
    Put<uint32_t>(list.b + kListCount, n);
    if (!firstLogged) {
        firstLogged = true;
        gate::Event("mission scoreboard: shown: %u player row(s) + %u objective row(s), the row look from %s; first row \"%s\"", playerRows, n - playerRows, lookFrom, lines[0]);
    }
    return true;
}
// The texts again while the page is open (the rows keep their players; a detail shown next is new).
void Refresh() {
    coop_scoreboard::Packet rows[kRows];
    bool local[kRows];
    const unsigned players = Players(rows, local, kRows);
    for (unsigned r = 0; r < playerRows; ++r)
        for (unsigned i = 0; i < players; ++i)
            if (rows[i].token == rowToken[r]) {
                coop_scoreboard::Row(rows[i], lines[r], sizeof(lines[r]));
                coop_scoreboard::Detail(rows[i], details[r], sizeof(details[r]));
                break;
            }
    InterlockedIncrement(&refreshes);
}
// Where a list's cursor is (its node's place from the first, -1: none, -2: not found).
int CursorAt(uint32_t l) {
    uint32_t cursor = 0, node = 0;
    if (!Read(l + kListCursor, &cursor, 4) || !cursor) return -1;
    Read(l + kListFirst, &node, 4);
    for (int i = 0; node && i < static_cast<int>(kWalkMax); ++i) {
        if (node == cursor) return i;
        if (!Read(node + 4, &node, 4)) break;
    }
    return -2;
}
void CursorTo(uint32_t l, int at) {
    uint32_t node = 0;
    if (at >= 0) {
        Read(l + kListFirst, &node, 4);
        for (int i = 0; node && i < at; ++i)
            if (!Read(node + 4, &node, 4)) { node = 0; break; }
    }
    WriteBytes(l + kListCursor, &node, 4);
}

// Both entries: the page shows our list while the scoreboard is on, its own otherwise.
void Swap(uint32_t sm, int action) {
    uint32_t vt = 0, player = 0, shown = 0;
    if (!sm || !Read(sm, &vt, 4) || vt != base + kVtableRva || !Read(sm + kSmPlayer, &player, 4) || player < 0x10000 || !Read(sm + kSmList, &shown, 4)) return;
    const uint32_t real = player + kPlayerObjectives, ours = Addr(list.b);
    if (!wanted) {
        if (shown != ours) return;
        const int at = CursorAt(ours);
        WriteBytes(sm + kSmList, &real, 4);
        CursorTo(real, at);
        InterlockedIncrement(&restores);
        return;
    }
    if (shown == ours) {
        // a load starts the rows over: the list may change then; otherwise only the texts
        if (action == kActionLoad) {
            if (Build(real)) CursorTo(ours, 0);
        } else if (action == kActionDetail) {
            Refresh();
        }
        return;
    }
    if (shown != real) return;   // somebody else's list: left alone
    // the page was just made (it set its own list): ours, the cursor on the same row
    if (noLookLogged && !haveLook && GetTickCount() - lookTriedAt < 2000) return;   // no look: not every frame again
    lookTriedAt = GetTickCount();
    const int at = CursorAt(real);
    if (!Build(real)) return;
    CursorTo(ours, at >= 0 && at < static_cast<int>(rowCount) ? at : (at == -2 ? 0 : -1));
    WriteBytes(sm + kSmList, &ours, 4);
    InterlockedIncrement(&swaps);
}
void OnAction(safetyhook::Context& ctx) {
    __try {
        uint32_t action = 0;
        Read(static_cast<uint32_t>(ctx.esp) + 0x10, &action, 4);
        Swap(static_cast<uint32_t>(ctx.ecx), static_cast<int>(action));
    } __except (Filter(GetExceptionCode())) {
    }
}
void OnCond(safetyhook::Context& ctx) {
    __try {
        Swap(static_cast<uint32_t>(ctx.ecx), -1);
    } __except (Filter(GetExceptionCode())) {
    }
}

void Install(FILE* log, const std::string& ini) {
    wanted = GetPrivateProfileIntA("Scoreboard", "RigMissionPage", 1, ini.c_str()) != 0;
    if (!wanted) {
        std::fprintf(log, "mission scoreboard: off ([Scoreboard] RigMissionPage=0): the RIG's mission page shows the objectives\n");
        return;
    }
    hooked = hook_site::InstallMid(log, "mission page actions (the scoreboard)", base + kActionRva, kActionHead, sizeof(kActionHead), OnAction, actionHook) &&
             hook_site::InstallMid(log, "mission page conditions (the scoreboard)", base + kCondRva, kCondHead, sizeof(kCondHead), OnCond, condHook);
    if (!hooked) { actionHook = {}; condHook = {}; wanted = false; }
    std::fprintf(log, "mission scoreboard: %s ([Scoreboard] RigMissionPage)\n", hooked ? "on: the RIG's mission page lists the players and their stats" : "OFF (the page did not verify)");
}
void WriteDiagnostics(FILE* log) {
    if (!hooked) return;
    static LONG last = -1;
    const LONG sum = swaps + restores * 3 + refreshes * 7 + noLook * 11 + sent * 13 + received * 17 + refused * 19 + faults * 23;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "mission scoreboard: pages=%ld restored=%ld refreshes=%ld no_row_look=%ld rows=%u (players %u) | packets sent=%ld received=%ld refused=%ld | faults=%ld\n", swaps,
                 restores, refreshes, noLook, rowCount, playerRows, sent, received, refused, faults);
}
}  // namespace missionboard
