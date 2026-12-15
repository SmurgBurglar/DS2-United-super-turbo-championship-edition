// Dead Space 2 United by Richard Hafer.
// Retail UpgradeTree: append before the engine builds directional navigation.
// The engine owns the allocation, fill state, node cost, reset and serialization.
// Three trees carry an appended "Special" cell in single-player story: the RIG
// (permanent Super Kinesis once filled), the RivetGun (full-auto, [Loadout]
// RivetFullAuto; the hit stasis was removed in 0.1.3.332) and the LineGun (laser links between its placed mines,
// runtime_coop_linegun.inc). Every bail-out path logs, so a slot missing in game
// is traceable in DS2United.log.
namespace rigSpecial {
constexpr uint32_t damage = 0x6577d6ef, hp = 0x00681a08, special = 0xe72d58f9;
// RG12: authored in the RivetGun tree only, and its start point.
constexpr uint32_t rivetStart = 0xEAF23E36u;
// Width: authored in the LineGun tree only (generated_bench_catalog.h). The LineGun
// tree has no catalog start point, so the cell's own start flag roots the search.
constexpr uint32_t lineWidth = 0xD9DDF326u;
constexpr uint32_t lineDuration = 0x7A15CB34u;   // the LineGun tree's one Duration node, far right (8,2)
struct Cell {
    uint32_t key, x, y, links[4], navigation[4], fill;
    float amount;
    uint32_t start, owner, name;
};
static_assert(sizeof(Cell) == 64);
safetyhook::InlineHook navigation;
volatile LONG rigKey = 0, rivetKey = 0, lineKey = 0, owned = 0, rivetOwned = 0, lineOwned = 0;

// Log each tree's cells once, so the log shows the real bench topology.
int dumped[16];
bool DumpOnce(uint32_t key) {
    for (int i = 0; i < 16; ++i) if (dumped[i] == int(key)) return false;
    for (int i = 0; i < 16; ++i) if (!dumped[i]) { dumped[i] = int(key); break; }
    return true;
}
void LogTree(uint32_t key, uint32_t count, const Cell* c) {
    gate::Event("bench special: tree %08X dump (%u cells):", key, count);
    for (uint32_t i = 0; i < count; ++i)
        gate::Event("  [%02u] %08X at %d,%d fill=%u amt=%.2f links %08X %08X %08X %08X",
                    i, c[i].key, int(c[i].x), int(c[i].y), c[i].fill, c[i].amount,
                    c[i].links[0], c[i].links[1], c[i].links[2], c[i].links[3]);
}

// Append "Special" beside the anchor cell. Stay inside the authored rectangle
// so the new cell cannot extend past the bench panel. backKey links the new
// cell to its anchor (the final Damage for the RIG, the final rivet upgrade).
bool Link(uint32_t tree, const uint32_t* ptr, Cell* c, int count,
          int anchorIdx, uint32_t backKey, const char* what, bool above = false) {   // above: only the cell over the anchor (y goes up)
    const Cell& p = c[anchorIdx];
    int xmin = 99, xmax = 0, ymin = 99, ymax = 0;
    for (int i = 0; i < count; ++i) {
        xmin = (std::min)(xmin, int(c[i].x)); xmax = (std::max)(xmax, int(c[i].x));
        ymin = (std::min)(ymin, int(c[i].y)); ymax = (std::max)(ymax, int(c[i].y));
    }
    for (int ai = 0; ai < count; ++ai) for (int bi = 0; bi < count; ++bi) {
        if (ai == bi) continue;
        int dx = int(c[bi].x) - int(c[ai].x), dy = int(c[bi].y) - int(c[ai].y);
        if (abs(dx) + abs(dy) != 1) continue;
        if (above && (dx != 0 || dy != 1)) continue;
        int x = int(p.x) + dx, y = int(p.y) + dy;
        if (x < xmin || x > xmax || y < ymin || y > ymax) continue;
        bool empty = true;
        for (int k = 0; k < count; ++k) if (int(c[k].x) == x && int(c[k].y) == y) empty = false;
        if (!empty) continue;
        // Learn both edge slots from actual reciprocal links.
        int out = -1, back = -1;
        for (int j = 0; j < 4; ++j) {
            if (c[ai].links[j] == c[bi].key && !p.links[j]) out = j;
            if (c[bi].links[j] == c[ai].key) back = j;
        }
        if (out < 0 || back < 0) continue;
        using Add = Cell*(__thiscall*)(uint32_t, const char*, uint32_t);
        auto node = reinterpret_cast<Add>(base + 0x776ed0)(tree, "Special", p.owner);
        if (!node) { gate::Event("bench special: %s: Add returned null", what); return false; }
        if (node->key != special || node->x != 0xbad || node->y != 0xbad) {
            gate::Event("bench special: %s: Add gave key %08X at %d,%d, expected Special at -1,-1",
                        what, node->key, int(node->x), int(node->y));
            return false;
        }
        node->x = x; node->y = y;
        node->amount = 1.0f;
        node->links[back] = backKey;
        reinterpret_cast<Cell*>(ptr[anchorIdx])->links[out] = special;
        gate::Event("bench special: %s: linked to %08X at %d,%d", what, backKey, x, y);
        return true;
    }
    gate::Event("bench special: %s: no free adjacent cell at %08X (%u,%u)", what, backKey, p.x, p.y);
    return false;
}

int buildLogs = 0;
template <typename... A>
void Note(const char* fmt, A... a) { if (buildLogs++ < 60) gate::Event(fmt, a...); }

void Extend(uint32_t tree) {
    uint32_t count = 0, key = 0, ptr[32];
    if (!Read(tree + 0x170, &count, 4)) { Note("bench special: build: count unreadable at %08X", tree); return; }
    if (!Read(tree, &key, 4) || !key) { Note("bench special: build: tree id unreadable at %08X", tree); return; }
    if (count < 2 || count > 32) { Note("bench special: tree %08X has %u cells (expected 2..32), skipped", key, count); return; }
    if (!Read(tree + 4, ptr, count * 4)) { Note("bench special: tree %08X: cell pointers unreadable", key); return; }
    Cell c[32];
    for (uint32_t i = 0; i < count; ++i)
        if (!Read(ptr[i], &c[i], sizeof(Cell))) { Note("bench special: tree %08X: cell %u unreadable", key, i); return; }
    for (uint32_t i = 0; i < count; ++i)
        if (c[i].x > 30 || c[i].y > 30) { Note("bench special: tree %08X: cell %u at %u,%u out of range, skipped", key, i, c[i].x, c[i].y); return; }
    bool hasSpecial = false, hasHp = false, hasRivet = false, hasWidth = false;
    int damageIdx = -1;
    for (uint32_t i = 0; i < count; ++i) {
        if (c[i].key == special) hasSpecial = true;
        if (c[i].key == hp && key == coop_shop::kRigTree) hasHp = true;   // not MP_Human
        if (c[i].key == damage) damageIdx = int(i);
        if (c[i].key == rivetStart) hasRivet = true;
        if (c[i].key == lineWidth) hasWidth = true;
    }
    if (hasSpecial) { Note("bench special: tree %08X already extended", key); return; }
    if (!hasHp && !hasRivet && !hasWidth) {
        if (DumpOnce(key)) Note("bench special: tree %08X (%u cells) is neither RIG, RivetGun nor LineGun, skipped", key, count);
        return;
    }
    if (DumpOnce(key)) LogTree(key, count, c);
    if (NetRole() != 0 || play::VersusMode() || play::SurvivalMode()) {
        Note("bench special: tree %08X skipped (role %d, versus %d, survival %d)",
             key, NetRole(), play::VersusMode(), play::SurvivalMode());
        return;
    }
    if (hasHp) {
        if (damageIdx < 0) { gate::Event("bench special: RIG tree %08X has no Damage cell", key); return; }
        if (Link(tree, ptr, c, int(count), damageIdx, damage, "RIG special"))
            InterlockedExchange(&rigKey, LONG(key));
        return;
    }
    // RivetGun: the final upgrade is the deepest cell from RG12 (its start).
    // 0.1.3.331: only for the RivetGun tree; a LineGun tree used to fall in here
    // with start = -1 and write dist[-1].
    if (hasRivet) {
    int dist[32] = {};
    for (int i = 0; i < 32; ++i) dist[i] = -1;
    int start = -1;
    for (int i = 0; i < int(count); ++i) if (c[i].key == rivetStart) start = i;
    dist[start] = 0;
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < int(count); ++i) {
            if (dist[i] < 0) continue;
            for (int k = 0; k < int(count); ++k) {
                if (dist[k] >= 0) continue;
                int dx = int(c[k].x) - int(c[i].x), dy = int(c[k].y) - int(c[i].y);
                if (abs(dx) + abs(dy) != 1) continue;
                dist[k] = dist[i] + 1; more = true;
            }
        }
    }
    int anchor = start;
    for (int i = 0; i < int(count); ++i) {
        if (dist[i] < 0 || dist[i] < dist[anchor]) continue;
        if (dist[i] > dist[anchor] || c[i].amount > c[anchor].amount ||
            (c[i].amount == c[anchor].amount && c[i].key > c[anchor].key)) anchor = i;
    }
    gate::Event("bench special: RivetGun tree %08X: deepest cell %08X at %u,%u (dist %d, amt %.2f)",
                key, c[anchor].key, c[anchor].x, c[anchor].y, dist[anchor], c[anchor].amount);
    if (Link(tree, ptr, c, int(count), anchor, c[anchor].key, "rivet special"))
        InterlockedExchange(&rivetKey, LONG(key));
    return;
    }

    // 0.1.3.468 (the user: "the line gun special should be above the far right duration upgrade"):
    // there first; the search below (which put it beside AltDamage, 4,1) only if that fails.
    for (int i = 0; i < int(count); ++i) {
        if (c[i].key != lineDuration) continue;
        if (Link(tree, ptr, c, int(count), i, lineDuration, "line gun special above Duration", true)) {
            InterlockedExchange(&lineKey, LONG(key));
            return;
        }
    }
    // LineGun: root the search at the tree's own start cell (the Cell.start flag);
    // if none carries it, fall back to Width. The final upgrade is a deepest cell,
    // but which one has room for a new neighbour varies, so try the deepest few.
    int root = -1;
    for (int i = 0; i < int(count); ++i) { if (c[i].start) root = i; }
    if (root < 0) for (int i = 0; i < int(count); ++i) { if (c[i].key == lineWidth) root = i; }
    if (root < 0) { gate::Event("bench special: LineGun tree %08X has no start cell and no Width", key); return; }
    int ldist[32] = {};
    for (int i = 0; i < 32; ++i) ldist[i] = -1;
    ldist[root] = 0;
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < int(count); ++i) {
            if (ldist[i] < 0) continue;
            for (int k = 0; k < int(count); ++k) {
                if (ldist[k] >= 0) continue;
                int dx = int(c[k].x) - int(c[i].x), dy = int(c[k].y) - int(c[i].y);
                if (abs(dx) + abs(dy) != 1) continue;
                ldist[k] = ldist[i] + 1; more = true;
            }
        }
    }
    gate::Event("bench special: LineGun tree %08X: rooted at %08X (%u,%u)", key, c[root].key, c[root].x, c[root].y);
    bool linked = false;
    for (int tries = 0; tries < 5 && !linked; ++tries) {
        int pick = -1;
        for (int i = 0; i < int(count); ++i) {
            if (ldist[i] <= 0) continue;   // the root, unreachable cells and tried ones (-2) are out
            const int rank = ldist[i] * 1000 + int(c[i].amount * 100.0f);
            if (pick < 0) { pick = i; continue; }
            const int prank = ldist[pick] * 1000 + int(c[pick].amount * 100.0f);   // pick passed the filter above
            if (rank > prank || (rank == prank && c[i].key > c[pick].key)) pick = i;
        }
        if (pick < 0) break;
        const int d = ldist[pick];
        ldist[pick] = -2;   // tried: not eligible again
        Note("bench special: LineGun tree %08X: trying anchor %08X at %u,%u (dist %d)", key, c[pick].key, c[pick].x, c[pick].y, d);
        if (Link(tree, ptr, c, int(count), pick, c[pick].key, "line gun special")) {
            InterlockedExchange(&lineKey, LONG(key));
            linked = true;
        }
    }
    if (!linked) gate::Event("bench special: LineGun tree %08X: no deepest cell had a free neighbour for the Special", key);
}

void __fastcall Build(uint32_t tree, void*) {
    Extend(tree);
    navigation.thiscall<void>(tree);
}
// 0.1.3.331: retail builds every tree from player_upgrades.lua at start-up, before
// this plugin's hooks go in, and nothing in the running game calls the navigation
// builder above, Add or the tree constructor (read from memory: no call and no
// reference to any of them; 0.1.3.324-330 logged not one `bench special` line in
// four story sessions). So the live trees are extended from the game thread
// (buffs::Tick runs from Poll, menu included, so before a save's fills land): each
// RIG/RivetGun/LineGun tree without a Special gets one, then the engine's own
// navigation builder runs on it. A New Game+ rebuild gives new trees; they are seen
// the same way. Each tree pointer is tried once.
uint32_t tried[64];
bool Tried(uint32_t tree) {
    for (uint32_t t : tried) if (t == tree) return true;
    for (uint32_t& t : tried) if (!t) { t = tree; return false; }
    tried[0] = tree;   // full: reuse a slot (trees are rebuilt rarely)
    return false;
}
bool ExtendGuarded(uint32_t tree) {
    __try {
        Extend(tree);
        if (navigation) navigation.thiscall<void>(tree);
        else reinterpret_cast<void(__thiscall*)(uint32_t)>(base + 0x777210)(tree);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void ExtendLive(DWORD now) {
    static DWORD at = 0;
    static bool reported = false;
    if (now - at < 1000) return;
    at = now;
    if (NetRole() != 0 || play::VersusMode() || play::SurvivalMode()) return;   // retried when back
    uint32_t manager = 0, count = 0;
    if (!Read(base + 0x1C21438, &manager, 4) || !manager || !Read(manager + 0x18 + 0xC8, &count, 4) || !count || count > 64) return;
    unsigned extended = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t tree = 0, n = 0, ptr[32];
        if (!Read(manager + 0x18 + i * 4, &tree, 4) || !tree || Tried(tree)) continue;
        if (!Read(tree + 0x170, &n, 4) || n < 2 || n > 32 || !Read(tree + 4, ptr, n * 4)) continue;
        uint32_t id = 0;
        if (!Read(tree, &id, 4) || !id) continue;
        bool hasSpecial = false;
        volatile LONG* kind = nullptr;
        for (uint32_t k = 0; k < n; ++k) {
            uint32_t key = 0;
            if (!Read(ptr[k], &key, 4)) continue;
            if (key == special) hasSpecial = true;
            if (key == hp && id == coop_shop::kRigTree) kind = &rigKey;
            if (key == rivetStart) kind = &rivetKey;
            if (key == lineWidth) kind = &lineKey;
        }
        if (!kind) continue;
        if (hasSpecial) {   // already there (a rebuild that kept it): just remember the tree
            InterlockedExchange(kind, LONG(id));
            gate::Event("bench special: live tree %08X already has its Special", id);
            continue;
        }
        if (!ExtendGuarded(tree)) gate::Event("bench special: live tree %08X faulted while extending", id);
        else { ++extended; gate::Event("bench special: live tree %08X extended (%u cells before)", id, n); }
    }
    if (extended && !reported) {
        reported = true;
        gate::Event("bench special: live trees extended %u (RIG %08X, RivetGun %08X, LineGun %08X)",
                    extended, unsigned(rigKey), unsigned(rivetKey), unsigned(lineKey));
    }
}

void Install(FILE* log) {
    constexpr unsigned char add[]={0x53,0x55,0x56,0x57,0x8b,0x7c,0x24,0x14,0x57,0x8b,0xf1};
    constexpr unsigned char nav[]={0x83,0xec,0x18,0x53,0x8b,0xd9,0x8b,0x83,0x70,1,0,0};
    unsigned char bytes[sizeof(add)];
    if (Read(base+0x776ed0,bytes,sizeof(bytes)) && !memcmp(add,bytes,sizeof(add)))
        hook_site::Install(log,"RIG special bench navigation",base+0x777210,nav,sizeof(nav),
                           reinterpret_cast<void*>(Build),navigation);
}

struct ScanState { uint32_t shown = 0; };
ScanState rigState, rivetState, lineState;
void Scan(volatile LONG* keyPtr, volatile LONG* ownedPtr, ScanState& st,
          const char* title, const char* activeText, const char* hint, uint32_t color, bool notice = true) {
    const LONG key = *keyPtr;
    if (!key) return;
    uint32_t count = 0, ptr[32];
    bool valid = false, bought = false;
    Cell cell{};
    const uint32_t tree = bot::TreeFor(uint32_t(key));
    if (tree && Read(tree + 0x170, &count, 4) && count >= 1 && count <= 32 &&
        Read(tree + 4, ptr, count * 4)) {
        for (uint32_t i = 0; i < count; ++i) {
            Cell cc{};
            if (!Read(ptr[i], &cc, sizeof(cc))) continue;
            if (cc.key == special) { cell = cc; valid = true; break; }
        }
    }
    if (valid) bought = cell.fill == 1;
    const bool changed = InterlockedExchange(ownedPtr, int(bought)) != int(bought);
    if (valid && (changed || st.shown != tree)) {
        gate::Event("bench special: %s %s", title, bought ? "active" : "unfilled");
        // 0.1.3.404 (the user: "disable the rig special and other similar messages in loading
        // screens"): no reminder each time a level loads (a new tree), only a change seen while
        // playing the same level: the SP filled at the bench, or taken away
        // 0.1.3.464 (the user: "disable the overlay messages for curses and node upgrades"): only with
        // [Shop] UpgradeNotices=1; the Special works the same either way
        if (notice && changed && st.shown == tree && shop::upgradeNotices) overlay::ShowCornerNotice(title, bought ? activeText : hint, color, 5500);
    }
    st.shown = valid ? tree : 0;
}
void Tick(DWORD now) {
    static DWORD checked = 0;
    ExtendLive(now);
    // 0.1.3.370 (the user: buying the Line Gun's Special in the RIG store "does not give the kinesis mine
    // upgrade but getting it in campaign with the bench does"): the store fills the same cell on Survival
    // maps, but this only read it in story and cleared lineOwned everywhere else. The Line Gun's Special
    // now counts in Survival too; the RIG and Rivet Specials stay story-only as before.
    const bool survival = play::SurvivalMode();
    if ((!rigKey && !rivetKey && !lineKey) || !inLevel || NetRole() != 0 || !(play::StoryCoop() || survival) || !LocalCampaignPlayer()) {
        InterlockedExchange(&owned, 0);
        InterlockedExchange(&rivetOwned, 0);
        InterlockedExchange(&lineOwned, 0);
        rigState.shown = 0;
        rivetState.shown = 0;
        lineState.shown = 0;
        return;
    }
    if (now - checked < 200) return;
    checked = now;
    Scan(&lineKey, &lineOwned, lineState, "LINE LASERS", "Mine lasers active",
         "Line Lasers: fill SP above the far right Duration", survival_buffs::Color(survival_buffs::kSuperKinesis),
         false);   // 0.1.3.375 (the user): no top-right notice for the Line Gun or Rivet Gun Specials
    if (survival) {
        static bool said = false;
        if (!said) { said = true; gate::Event("bench special: Survival: the Line Gun's Special read from tree %08X (RIG and Rivet Specials: story only)", unsigned(lineKey)); }
        InterlockedExchange(&owned, 0);
        InterlockedExchange(&rivetOwned, 0);
        return;
    }
    Scan(&rigKey, &owned, rigState, "RIG SPECIAL", "Super Kinesis active",
         "Super Kinesis: fill SP after lower-right Damage", survival_buffs::Color(survival_buffs::kSuperKinesis));
    Scan(&rivetKey, &rivetOwned, rivetState, "RIVET SPECIAL", "Rivet Gun full auto active",
         "Rivet full auto: fill SP at the final rivet upgrade", survival_buffs::Color(survival_buffs::kSuperKinesis),
         false);
}
}
