// Dead Space 2 United by Richard Hafer.
// [Shop] RigDatabase: the store on the RIG menu's Database (log) page. Included inside
// namespace shop (runtime_coop_shop.inc, before the tick).
// Whenever the store may open (Gate: the same rules as its key, [Shop] DuringWaves and the rest),
// the Database page lists the store instead of the logs: its tabs are the store's tabs, its rows
// the items with their price (or why not), its row icons the items' own store icons, and its select
// button (A, Enter, a click) buys the row. When the store may not open, the page is the game's.
//
// The page (VideoSubscreenSM, vtable 0x01B5C9A8; DS2LogProbe.log of 25.11.):
// - Its list for a tab comes from 0x00E9EAC0: the log manager's list for the tab (0x0108A850), kept
//   by reference at sm +0x7C (the list +0x10; the reference chain's head at list +0x14). The list
//   holds +0x58 and +0x70 the entry count, +0x6C the entries (8 bytes each: the entry +0x10, next).
//   A hook after the lookup (0x00E9EAD9) hands it our list instead: a copy of a real one with our
//   own entries. Nothing in the game frees or links an entry through the page's row vector (a plain
//   node list of entry pointers, 0x00EAFD80), so copies of a real entry serve as rows.
// - The tabs: a carousel of 3 slots (+0x14C) over the log's chapters (+0x148 of them, the chapter
//   shown +0x13C, its slot +0x144; nextPage 0x00ED2060 wraps at +0x148). The store makes them its
//   5 tabs: when the page loads its chapters (action 0x1A) the store sets 5 chapters, the first
//   shown, and chapter n is store tab n. A slot's name is the chapter's list +0x68 (0x00EB17A0,
//   the list fetched by 0x0108A850, hook after it at 0x00EB17CA): a list of ours with the tab's
//   name. Condition 0x1D (more chapters unlocked: growMaxPages) is refused on the store's page.
// - A row's text: 0x00EB0BC0 copies the char* at entry +0x350 (hook at 0x00EB0C5D, eax the text).
// - A row's icon: 0x00EB0C80 picks one of the layout's text/audio/video icon GUIDs by the entry's
//   type and spawns it (0x00B94010, the GUID at esp+0x10 when 0x00EB0DF5 runs). Every inventory
//   item's data holds its icons' VFX GUIDs (0x00E19007): +0x23C InventoryUnhighlightedVFX, +0x24C
//   InventoryHighlightedVFX, +0x25C InventoryTextVFX, +0x26C InventoryNewlyAddedVFX, +0x27C
//   UpgradeVFX, +0x28C StoreIconVFX. The store icon spawned nothing on this page (25.11.: the
//   store's VFX are not loaded with the RIG menu); RigDatabaseIcons=1 takes the inventory's
//   icon (the RIG's inventory page is part of the same menu), 2 the store icon.
// - The select button: the page's condition 0x15 (0x00ED1A70, its 3rd argument the condition) goes
//   to checkLogType and opens the log. Here it records a purchase instead and stays on the list.
//   0x17 (play a log at once), 0x18 (the tutorials) and 0x1A are refused for our rows too.
// - The page's actions (0x00EDE9C0) tell that it is open (the store is then refreshed for it).
// LogProbe (runtime_coop_logprobe.inc) sees the same hooks through logprobe::ActionSeen/RowSeen.

bool dbWanted = true, dbIcons = true, dbHooked = false;
safetyhook::MidHook dbActionHook, dbListHook, dbTextHook, dbIconHook, dbTabNameHook;
safetyhook::InlineHook dbCondHook;
constexpr uint32_t kDbActionRva = 0xADE9C0, kDbListRva = 0xA9EAD9, kDbTextRva = 0xAB0C5D, kDbIconRva = 0xAB0DF5, kDbCondRva = 0xAD1A70;
// push ebp / mov ebp,esp / and esp,-10h / sub esp,0B4h / push ebx / push esi / mov esi,ecx
const unsigned char kDbActionHead[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xB4, 0x00, 0x00, 0x00, 0x53, 0x56, 0x8B, 0xF1};
// lea edi,[esi+7Ch] / test eax,eax / je +5 / lea esi,[eax+10h]
const unsigned char kDbListHead[] = {0x8D, 0x7E, 0x7C, 0x85, 0xC0, 0x74, 0x05, 0x8D, 0x70, 0x10};
// push eax / mov ecx,esi / call 006F4230h
const unsigned char kDbTextHead[] = {0x50, 0x8B, 0xCE, 0xE8, 0xCB, 0x35, 0x84, 0xFF};
// mov edx,[ebp+8] / push ecx / push ecx / push 1 / lea ecx,[esp+2Ch]
const unsigned char kDbIconHead[] = {0x8B, 0x55, 0x08, 0x51, 0x51, 0x6A, 0x01, 0x8D, 0x4C, 0x24, 0x2C};
// mov edx,[esp+0Ch] / push ebx / push ebp / push esi / mov esi,ecx / lea ecx,[edx-0Bh]
const unsigned char kDbCondHead[] = {0x8B, 0x54, 0x24, 0x0C, 0x53, 0x55, 0x56, 0x8B, 0xF1, 0x8D, 0x4A, 0xF5};
constexpr uint32_t kSmPlayer = 0x50, kSmListRef = 0x7C, kSmSelected = 0x98, kSmTabPos = 0x144, kSmTabCount = 0x14C;
constexpr uint32_t kListCountA = 0x58, kListEntries = 0x6C, kListCountB = 0x70, kListChain = 0x14, kEntryData = 0xC, kEntryText = 0x350;
uint32_t dbIconOffset = 0x23C;
int dbIconShift = 400;            // [Shop] RigDatabaseIconPlace: percent of a tab's width to the right
bool dbLayoutLogged = false;
int dbIconRaise = 10;             // [Shop] RigDatabaseIconRaise: percent of a row's height up   // [Shop] RigDatabaseIcons: 1 the inventory icon, 2 the store icon (0x28C)
constexpr uint32_t kCondSelect = 0x15, kCondForcePlay = 0x17, kCondTutorials = 0x18, kCondForceCheck = 0x1A, kCondMoreChapters = 0x1D;
constexpr uint32_t kTextVtableRva = 0x1715AD0;   // the text objects the page names its rows and tabs with (0x00EB0C2E)
volatile LONG dbSlotsCleared = 0;
constexpr uint32_t kSmChapter = 0x13C, kSmChapters = 0x148, kSmSlotChapters = 0x108, kActionLoadChapters = 0x1A;
constexpr uint32_t kDbTabNameRva = 0xAB17CA;
// mov [esp+0Ch],eax / cmp esi,[edi+14Ch]
const unsigned char kDbTabNameHead[] = {0x89, 0x44, 0x24, 0x0C, 0x3B, 0xB7, 0x4C, 0x01, 0x00, 0x00};
constexpr unsigned kDbMax = 64, kDbEntryBytes = 0x400, kDbListBytes = 0x100, kDbTextLen = 64;

// What the tick prepares: every tab's items as the page will show them.
struct DbItem {
    Kind kind;
    int ref, sub;
    char text[kDbTextLen];
    uint32_t icon[4];
    bool hasIcon;
};
DbItem dbTabs[coop_shop::kTabs][kMaxItems]{};
int dbTabCount[coop_shop::kTabs]{};
bool dbReady = false;          // the tick has filled dbTabs while the store may open
bool dbMay = false;            // the store may open now (the tick's Gate)
// 27.11. (7): the page showed the logs because the store is closed: DbTick tells the player why
volatile LONG dbClosedNoticeDue = 0, dbClosedNotices = 0;
DWORD dbClosedNoticeAt = 0;
uint32_t dbTabsSm = 0, dbSaved[4]{};   // the page whose chapters are the store's tabs, its own before
DWORD dbBuiltAt = 0;
volatile LONG dbPageActionAt = 0;
DWORD dbPageOpenedAt = 0;   // the page's first action (0x17)   // GetTickCount() of the page's last action (0: not open)

// What the page shows now (set when it fetches a tab's list).
struct alignas(16) DbEntry { unsigned char bytes[kDbEntryBytes]; };
DbEntry dbEntries[kDbMax]{};
struct alignas(16) DbList { unsigned char bytes[kDbListBytes]; };
DbList dbList{};
uint32_t dbSlots[kDbMax][2]{};
bool dbTemplate = false;
struct DbRow { int tab; Kind kind; int ref, sub; char text[kDbTextLen]; uint32_t icon[4]; bool hasIcon; };
DbRow dbRows[kDbMax]{};
int dbRowCount = 0;
uint32_t dbShowingSm = 0;        // the page whose list is ours
volatile LONG dbBuyRow = -1;     // a purchase the page asked for (a row of dbRows), for the tick
DbRow dbBuy{};
volatile LONG dbFetches = 0, dbShown = 0, dbReal = 0, dbTexts = 0, dbIconsSet = 0, dbBuys = 0, dbRefusedConds = 0, dbNoTemplate = 0, dbFaults = 0;

int DbFilter(unsigned) { InterlockedIncrement(&dbFaults); return EXCEPTION_EXECUTE_HANDLER; }
uint32_t Addr(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
// An entry of ours (a row of the store, -1: the game's own); kDbMax for one of ours past the rows
// there are now (the list got shorter after a purchase, the page still holds the old row).
int DbRowOf(uint32_t entry) {
    const uint32_t first = Addr(&dbEntries[0]);
    if (entry < first || entry >= first + sizeof(dbEntries)) return -1;
    const unsigned i = (entry - first) / kDbEntryBytes;
    return static_cast<int>(i) < dbRowCount ? static_cast<int>(i) : static_cast<int>(kDbMax);
}
char dbNoText[1] = "";

// --- the tick: the items, their text and icons ---
// A VFX reference is no ASCII-tailed GUID: three equal words and a fourth (9A84CA0F x3 A059D461
// for ammo, DS2United.log of 25.11.), as the log entries' own icons. Any set one will do.
bool LooksLikeGuid(const uint32_t* g) { return (g[0] | g[1] | g[2] | g[3]) != 0; }
// An item's store icon from its data (+0x28C): the data of an object of that GUID, or the object.
bool IconFromObject(uint32_t object, uint32_t* out) {
    uint32_t data = 0;
    if (object && Read(object + kEntryData, &data, 4) && data > 0x10000 && Read(data + dbIconOffset, out, 16) && LooksLikeGuid(out)) return true;
    return false;
}
struct IconCache { uint32_t guid[4]; uint32_t icon[4]; bool found, made; DWORD at; };
IconCache iconCache[48]{};
volatile LONG iconLookups = 0, iconFound = 0;
// spawnable: a pickup (ammo, med and stasis packs) the game makes on request (the store's own
// delivery, GetGlobalPickupItem): when no object of it is loaded, one is made, its data read and
// it is deleted at once, never placed. Its icon is an asset reference: kept for the session.
// The inventory icons the game gave (DS2United.log of 25.11.: the objects' data +0x23C), so no
// gun needs to be made for its icon (a gun's requisition proxy, made and deleted, was the
// prime suspect of a crash): the item's GUID (first two words), the icon's first and last word
// (a VFX reference repeats its first word three times).
struct KnownIcon { uint32_t item0, item1, icon0, icon3; };
constexpr KnownIcon kKnownIcons[] = {
    {0x4BC78C36, 0x9D651322, 0x783984AE, 0xAFC67494},   // Plasma Cutter ammo
    {0x30C8692D, 0x6DBBF822, 0x562E251B, 0x69DCEBAD},   // Flamethrower ammo
    {0x4BC78C36, 0x9D5B89BA, 0x5118AE0F, 0x0DEFC3DA},   // small med pack
    {0x4BC78C36, 0x9D5DEC14, 0xB99EACC1, 0x4E5DA559},   // medium med pack
    {0x4BC78C36, 0x9D604E6E, 0xD5157E63, 0x1E889C19},   // large med pack
    {0x4BC806EA, 0x40D9D6F7, 0x8C03C1D6, 0x7088873A},   // stasis pack
    {0x30CAF6B7, 0xD12A955D, 0, 0},                     // Plasma Cutter: its own gun only
    {0x36C8BC4F, 0x67BB5F38, 0x7369C88A, 0x252327D6},   // Pulse Rifle
    {0x36C8BC49, 0x5F163CD0, 0x64EFC45D, 0xC501283A},   // Line Gun
    {0x30C95FEE, 0xBBA303B8, 0xCA9820FC, 0x8DF5D422},   // Javelin Gun
    {0x36C8BC4F, 0x6F9078E2, 0xB37E6C87, 0xA357BA15},   // Ripper
    {0x58CA30C7, 0x78E54CEB, 0xBC360639, 0x19B402CA},   // Detonator
    {0x36C8BC40, 0x0C67B69A, 0xBFE695C4, 0x0307AFC7},   // Flamethrower
    {0x45CB0685, 0xDD95DCDA, 0xE8F629E1, 0xFB5DE927},   // Seeker Rifle
    {0x36C8BC48, 0xED477CBA, 0x5F2B7938, 0xAA9A6B35},   // Force Gun
    {0x36C8BC3F, 0xF55615C8, 0x55E28D63, 0xD1A9BC6A},   // Contact Beam
    {0x38CB6750, 0x72BC9767, 0x94D976C8, 0xE26A3C2E},   // Hand Cannon
    {0x30C9B946, 0xE243D95F, 0xC417AEE5, 0xE08A8001},   // Engineering Suit
};
bool KnownIconOf(const uint32_t* guid, uint32_t* out) {
    if (dbIconOffset != 0x23C) return false;   // these are the inventory icons
    for (const KnownIcon& k : kKnownIcons)
        if (guid[0] == k.item0 && guid[1] == k.item1) {
            if (!k.icon0) return false;
            out[0] = out[1] = out[2] = k.icon0;
            out[3] = k.icon3;
            return true;
        }
    return false;
}
// Icons found once are kept in DS2Profile.ini [StoreIcons] (the item's first two words = the icon's
// first and last word): a suit is loaded only while somebody wears it, its icon is known after.
bool SavedIconOf(const uint32_t* guid, uint32_t* out) {
    if (mpnative::profilePath.empty()) return false;
    char name[24], text[32] = "";
    std::snprintf(name, sizeof(name), "%08X%08X", guid[0], guid[1]);
    GetPrivateProfileStringA("StoreIcons", name, "", text, sizeof(text), mpnative::profilePath.c_str());
    char* end = nullptr;
    const unsigned a = static_cast<unsigned>(std::strtoul(text, &end, 16)), b = end && *end ? static_cast<unsigned>(std::strtoul(end + 1, nullptr, 16)) : 0u;
    if (!(a | b)) return false;
    out[0] = out[1] = out[2] = a;
    out[3] = b;
    return true;
}
void SaveIcon(const uint32_t* guid, const uint32_t* icon) {
    if (mpnative::profilePath.empty()) return;
    char name[24], text[32];
    std::snprintf(name, sizeof(name), "%08X%08X", guid[0], guid[1]);
    std::snprintf(text, sizeof(text), "%08X %08X", icon[0], icon[3]);
    WritePrivateProfileStringA("StoreIcons", name, text, mpnative::profilePath.c_str());
}
bool IconOf(const uint32_t* guid, uint32_t* out, DWORD now, bool spawnable = false) {
    if (!guid || !(guid[0] | guid[1])) return false;
    if (KnownIconOf(guid, out)) return true;
    IconCache* c = nullptr;
    for (auto& e : iconCache) if (std::memcmp(e.guid, guid, 16) == 0) { c = &e; break; }
    if (c && (c->found || now - c->at < 5000)) {   // not found: asked again after a while (the item may load)
        if (c->found) std::memcpy(out, c->icon, 16);
        return c->found;
    }
    if (!c) for (auto& e : iconCache) if (!(e.guid[0] | e.guid[1])) { c = &e; break; }
    InterlockedIncrement(&iconLookups);
    uint32_t icon[4]{};
    uint32_t object = mirror::ObjectByGuid(guid);
    bool found = IconFromObject(object, icon);
    const char* how = "a loaded object";
    if (!found && spawnable && deliveryOk && !(c && c->made)) {   // one pickup made per item a session
        if (c) c->made = true;
        if (const uint32_t made = turret::SpawnRaw(guid)) {
            found = IconFromObject(made, icon);
            turret::DeleteRaw(made);
            object = made;
            how = "a pickup made and deleted";
        }
    }
    if (found) InterlockedIncrement(&iconFound);
    if (found && dbIconOffset == 0x23C) SaveIcon(guid, icon);
    if (!found && dbIconOffset == 0x23C && SavedIconOf(guid, icon)) { found = true; how = "DS2Profile.ini [StoreIcons]"; }
    if (c) {
        const bool first = !(c->guid[0] | c->guid[1]);
        std::memcpy(c->guid, guid, 16);
        std::memcpy(c->icon, icon, 16);
        c->found = found;
        c->at = now;
        if (first) {
            Line("database page: item %08X-%08X: %s %08X, icon +%X %s %08X-%08X-%08X-%08X", guid[0], guid[1], how, object, dbIconOffset, found ? "found" : "not found",
                 icon[0], icon[1], icon[2], icon[3]);
            uint32_t data = 0, v[6][4]{};
            if (found && Read(object + kEntryData, &data, 4) && Read(data + 0x23C, v, sizeof(v)))
                Line("database page:   its VFX +23C %08X-%08X +24C %08X-%08X +25C %08X-%08X +26C %08X-%08X +27C %08X-%08X +28C %08X-%08X", v[0][0], v[0][3], v[1][0], v[1][3],
                     v[2][0], v[2][3], v[3][0], v[3][3], v[4][0], v[4][3], v[5][0], v[5][3]);
        }
    }
    if (found) std::memcpy(out, icon, 16);
    return found;
}
// The guns the player carries: their own data, the most certain icon.
bool CarriedGunIcon(uint32_t player, int kindIdx, uint32_t* out) {
    uint32_t guns[8];
    const unsigned n = bot::GunsOf(player, guns, 8);
    for (unsigned g = 0; g < n; ++g) {
        uint32_t vtable = 0;
        if (Read(guns[g], &vtable, 4) && coop_shop::GunByVtableRva(vtable - static_cast<uint32_t>(base)) == kindIdx && IconFromObject(guns[g], out)) return true;
    }
    return false;
}
bool ItemIcon(const Item& it, uint32_t player, DWORD now, uint32_t* out) {
    switch (it.kind) {
    case Kind::Ammo: return it.ref >= 0 && IconOf(coop_shop::kGuns[it.ref].ammo, out, now, true);
    case Kind::MedSmall: return IconOf(coop_shop::kMedSmall, out, now, true);
    case Kind::MedMedium: return IconOf(coop_shop::kMedMedium, out, now, true);
    case Kind::MedLarge: return IconOf(coop_shop::kMedLarge, out, now, true);
    case Kind::StasisPack: case Kind::UpgradeStasis: return IconOf(coop_shop::kStasisPack, out, now, true);
    case Kind::SupplyDrop: return IconOf(coop_shop::kMedMedium, out, now, true);
    case Kind::TeamPlayer: return IconOf(coop_shop::kMedSmall, out, now, true);
    case Kind::Gun: case Kind::UpgradeGun:
        return it.ref >= 0 && it.ref < coop_shop::kGunCount && (CarriedGunIcon(player, it.ref, out) || IconOf(coop_shop::kGuns[it.ref].proxy, out, now));
    case Kind::Suit: {
        if (it.ref < 0 || it.ref >= bot::kSuitKinds) return false;
        if (IconOf(bot::kSuits[it.ref].guid, out, now)) return true;
        // not loaded and never seen: the Engineering Suit's icon (a suit, if not this one)
        static const uint32_t engineering[4] = {0x30C9B946, 0xE243D95F, 0x54544950, 0x32303153};
        return IconOf(engineering, out, now);
    }
    case Kind::UpgradeRig: {
        uint32_t worn[4]{};
        return bot::WornSuit(player, worn) && IconOf(worn, out, now);
    }
    default: return false;
    }
}
void DbText(const Item& it, char* out, size_t size) {
    char price[24];
    if (it.available && it.freeNode) {   // the RIG page is text only: the old price in brackets
        char was[16] = "";
        if (it.listPrice) coop_shop::FormatCredits(was, sizeof(was), it.listPrice);
        std::snprintf(price, sizeof(price), was[0] ? "FREE (was %s)" : "FREE%s", was);
    }
    else if (it.available) coop_shop::FormatCredits(price, sizeof(price), it.price);
    else std::snprintf(price, sizeof(price), "%s", it.reason[0] ? it.reason : "-");
    std::snprintf(out, size, "%s  %s", it.label, price);
    for (char* p = out; *p; ++p) *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
}
// Every tab built as the store would show it, the panel's own state kept as it was.
void DbBuild(uint32_t player, DWORD now) {
    static Item saved[kMaxItems];
    const coop_shop::Cursor savedCursor = cursor;
    const int savedCount = itemCount;
    const bool savedDirty = dirty;
    const DWORD savedAt = rebuiltAt;
    std::memcpy(saved, items, sizeof(items));
    for (int t = 0; t < coop_shop::kTabs; ++t) {
        cursor.tab = t;
        Rebuild(player);
        dbTabCount[t] = itemCount;
        for (int i = 0; i < itemCount; ++i) {
            DbItem& d = dbTabs[t][i];
            d.kind = items[i].kind;
            d.ref = items[i].ref;
            d.sub = items[i].sub;
            DbText(items[i], d.text, sizeof(d.text));
            d.hasIcon = dbIcons && ItemIcon(items[i], player, now, d.icon);
        }
    }
    std::memcpy(items, saved, sizeof(items));
    itemCount = savedCount;
    cursor = savedCursor;
    dirty = savedDirty;
    rebuiltAt = savedAt;
    dbBuiltAt = now;
    dbReady = true;
}
// --- the RIG menu's title and icon: STORE instead of DATABASE ---
// The title: the game's localised strings are one loaded block of text; the page's own chapter
// names (a real chapter list +0x68) point into it. "DATABASE" in that block (any case, a whole
// string) becomes "STORE" while the store may open, and is put back when it may not (the RIG
// menu copies the text whenever it shows the page, so the next showing has it).
bool dbTitleWanted = true;
volatile LONG dbTitleSwaps = 0;
// The title by the text copy itself (25.11.: "DATABASE" was not in the block of strings the
// chapter names come from): every holographic text the menus make is copied by 0x006F4230
// (thiscall(text object, char*), the RIG menu's title included); while the store may open, a
// copy of "DATABASE" (any case) copies "STORE" instead.
volatile bool dbTitleNow = false;
// The title in memory (25.11.: the frame test showed DATABASE is part of the page's 3D frame, and
// it is not in the exe: it comes from the game's data). A background scan, once, of the game's
// memory for "DATABASE" as a whole string (ASCII upper case, or UTF-16 any case: display text,
// never a name); while the store may open those become "STORE", and back when it may not.
// [Shop] RigTitleScan=1. DS2United.log names every place found.
struct TitleHit { uint32_t at; bool wide; char was[18]; };
TitleHit dbTitleHits[64]{};
volatile LONG dbTitleHitCount = 0, dbTitleScanState = 0;   // 0 not started, 1 running, 2 done
bool dbTitleScan = true, dbTitlePatched = false;
DWORD WINAPI DbTitleScanThread(void*) {
    static unsigned char chunk[0x10000 + 32];
    uint32_t at = 0x10000;
    unsigned regions = 0;
    while (at < 0x7FFE0000u && dbTitleHitCount < static_cast<LONG>(std::size(dbTitleHits))) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<void*>(static_cast<uintptr_t>(at)), &mbi, sizeof(mbi))) break;
        const uint32_t from = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mbi.BaseAddress)), size = static_cast<uint32_t>(mbi.RegionSize);
        const DWORD prot = mbi.Protect & 0xFF;
        const bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOCACHE)) &&
                              (prot == PAGE_READWRITE || prot == PAGE_READONLY || prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_READWRITE);
        if (readable && mbi.Type != MEM_IMAGE) {
            ++regions;
            for (uint32_t p = from; p < from + size; p += 0x10000) {
                const uint32_t n = std::min<uint32_t>(0x10000 + 18, from + size - p);
                if (!Read(p, chunk, n)) break;
                for (uint32_t i = 1; i + 18 <= n && dbTitleHitCount < static_cast<LONG>(std::size(dbTitleHits)); ++i) {
                    bool ascii = chunk[i - 1] == 0 && std::memcmp(chunk + i, "DATABASE", 8) == 0 && chunk[i + 8] == 0;
                    bool wide = false;
                    if (!ascii && i >= 2 && (i & 1) == 0 && chunk[i - 2] == 0 && chunk[i - 1] == 0 && chunk[i + 16] == 0 && chunk[i + 17] == 0) {
                        static const char kWord[] = "DATABASE";
                        wide = true;
                        for (int k = 0; k < 8 && wide; ++k) wide = chunk[i + k * 2 + 1] == 0 && (chunk[i + k * 2] | 0x20) == (kWord[k] | 0x20);
                    }
                    if (!ascii && !wide) continue;
                    TitleHit& h = dbTitleHits[dbTitleHitCount];
                    h.at = p + i;
                    h.wide = wide;
                    std::memcpy(h.was, chunk + i, wide ? 18 : 9);
                    InterlockedIncrement(&dbTitleHitCount);
                }
            }
        }
        const uint32_t next = from + size;
        if (next <= at) break;
        at = next;
    }
    gate::Event("shop: database page: title scan done: %ld place(s) with DATABASE in %u memory regions", dbTitleHitCount, regions);
    for (LONG i = 0; i < dbTitleHitCount; ++i) {
        MEMORY_BASIC_INFORMATION mbi{};
        VirtualQuery(reinterpret_cast<void*>(static_cast<uintptr_t>(dbTitleHits[i].at)), &mbi, sizeof(mbi));
        unsigned char before[16]{};
        Read(dbTitleHits[i].at - 16, before, 16);
        gate::Event("shop: database page:   %08X %s (region %08X+%X type %X protect %X), 16 bytes before: %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X",
             dbTitleHits[i].at, dbTitleHits[i].wide ? "UTF-16" : "ASCII", static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mbi.AllocationBase)),
             static_cast<uint32_t>(mbi.RegionSize), mbi.Type, mbi.Protect, before[0], before[1], before[2], before[3], before[4], before[5], before[6], before[7],
             before[8], before[9], before[10], before[11], before[12], before[13], before[14], before[15]);
    }
    InterlockedExchange(&dbTitleScanState, 2);
    return 0;
}
int DbTitleFilter(unsigned) { return EXCEPTION_EXECUTE_HANDLER; }
bool DbPoke(uint32_t at, const void* data, size_t n) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(static_cast<uintptr_t>(at)), n, PAGE_READWRITE, &old)) return false;
    bool ok = true;
    __try {
        std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(at)), data, n);
    } __except (DbTitleFilter(GetExceptionCode())) {
        ok = false;
    }
    VirtualProtect(reinterpret_cast<void*>(static_cast<uintptr_t>(at)), n, old, &old);
    return ok;
}
volatile LONG dbTitlePatches = 0;
// Game thread, each tick: the scan started the first time the store may open; the words written
// while it may (each place checked to still hold what was found, or ours), put back when not.
void DbTitleTick(bool want) {
    if (!dbTitleScan) return;
    if (want && InterlockedCompareExchange(&dbTitleScanState, 1, 0) == 0) {
        if (HANDLE t = CreateThread(nullptr, 0, DbTitleScanThread, nullptr, 0, nullptr)) CloseHandle(t);
        else InterlockedExchange(&dbTitleScanState, 2);
        return;
    }
    if (InterlockedCompareExchange(&dbTitleScanState, 0, 0) != 2 || want == dbTitlePatched) return;
    for (LONG i = 0; i < dbTitleHitCount; ++i) {
        TitleHit& h = dbTitleHits[i];
        const size_t n = h.wide ? 18 : 9;
        unsigned char now[18]{}, store[18]{};
        if (h.wide) {
            const bool lower = h.was[2] >= 'a' && h.was[2] <= 'z';
            const char* word = lower ? "Store" : "STORE";
            for (int k = 0; k < 5; ++k) store[k * 2] = static_cast<unsigned char>(word[k]);
        } else {
            std::memcpy(store, "STORE", 5);
        }
        if (!Read(h.at, now, n)) continue;
        const bool isWas = std::memcmp(now, h.was, n) == 0, isOurs = std::memcmp(now, store, n) == 0;
        if (want && isWas && DbPoke(h.at, store, n)) InterlockedIncrement(&dbTitlePatches);
        if (!want && isOurs) DbPoke(h.at, h.was, n);
    }
    dbTitlePatched = want;
}
safetyhook::MidHook dbTextCopyHook;
constexpr uint32_t kTextCopyRva = 0x2F4230;
// push ebx / push ebp / mov ebx,ecx / mov edx,[ebx+20h]
const unsigned char kTextCopyHead[] = {0x53, 0x55, 0x8B, 0xD9, 0x8B, 0x53, 0x20};
char dbStoreWord[2][8] = {"STORE", "Store"};
void OnTextCopyInner(safetyhook::Context& ctx) {
    uint32_t text = 0;
    if (!Read(static_cast<uint32_t>(ctx.esp) + 4, &text, 4) || text < 0x10000) return;
    char t[10]{};
    if (!Read(text, t, 9) || (t[0] | 0x20) != 'd' || t[8] != 0 || _strnicmp(t, "DATABASE", 8) != 0) return;
    const uint32_t mine = Addr(dbStoreWord[t[1] >= 'a' && t[1] <= 'z' ? 1 : 0]);
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(ctx.esp + 4)), &mine, 4);
    InterlockedIncrement(&dbTitleSwaps);
}
// [Buffs] UiProbe (set by buffs::Install): every distinct text the game copies into a UI text
// object is logged once (up to 400) with the caller's return address, to tell which code draws
// the tutorial boxes (26.11.: several tutorials showed in chapter 1 and the Flash dispatcher saw
// none of them, so they may be 3D UI with text objects, as the RIG is).
bool uiTextProbe = false;
uint32_t uiTextSeen[400]{};
volatile LONG uiTextSeenCount = 0, uiTextCalls = 0;
void UiTextProbe(uint32_t esp) {
    InterlockedIncrement(&uiTextCalls);
    uint32_t ret = 0, text = 0, object = 0;
    if (!Read(esp, &ret, 4) || !Read(esp + 4, &text, 4) || text < 0x10000) return;
    char t[120]{};
    if (!Read(text, t, sizeof(t) - 1)) return;
    t[sizeof(t) - 1] = 0;
    for (char* c = t; *c; ++c) if (static_cast<unsigned char>(*c) < 32) *c = ' ';
    if (!t[0]) return;
    uint32_t h = 2166136261u;
    for (const char* p = t; *p; ++p) h = (h ^ static_cast<unsigned char>(*p)) * 16777619u;
    const LONG n = InterlockedCompareExchange(&uiTextSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 400; ++i) if (uiTextSeen[i] == h) return;
    if (n >= 400) return;
    uiTextSeen[n] = h;
    InterlockedIncrement(&uiTextSeenCount);
    (void)object;
    gate::Event("ui probe text (copy %ld): from %08X: \"%s\"", static_cast<long>(InterlockedCompareExchange(&uiTextCalls, 0, 0)), ret, t);
}
void OnTextCopy(safetyhook::Context& ctx) {
    if (gadgets::dpadprobe::texts) {   // 0.1.3.452: the gadgets' d-pad menu probe ([Gadgets] DpadMenuProbe)
        __try {
            gadgets::dpadprobe::Text(static_cast<uint32_t>(ctx.esp), static_cast<uint32_t>(ctx.ecx));
        } __except (DbFilter(GetExceptionCode())) {
        }
    }
    if (uiTextProbe) {
        __try {
            UiTextProbe(static_cast<uint32_t>(ctx.esp));
        } __except (DbFilter(GetExceptionCode())) {
        }
    }
    // LogProbe: every text the menus copy in the first 4 s after the Database page opens
    if (logprobe::on && dbPageOpenedAt && GetTickCount() - dbPageOpenedAt < 4000) {
        uint32_t text = 0;
        if (Read(static_cast<uint32_t>(ctx.esp) + 4, &text, 4)) logprobe::TextSeen(static_cast<uint32_t>(ctx.esp), text);
    }
    if (!dbTitleNow) return;
    __try {
        OnTextCopyInner(ctx);
    } __except (DbFilter(GetExceptionCode())) {
    }
}
// The icon: every 3D element the menus spawn goes through 0x00B94010 (cdecl: parent, the GUID's
// address, the slot, the place, ...). [Shop] RigDatabaseMenuIcon names the Database icon's GUID
// (its first and last word, as the probe logs them); while the store may open, that icon
// spawns as the locator's store icon (the player's +0x734, CMD_SetBreadCrumbStoreInfoVFX).
// LogProbe=1 logs every spawn of the first 4 s after the Database page opens, to find it.
safetyhook::MidHook dbSpawnHook;
constexpr uint32_t kSpawnRva = 0x794010, kPlayerStoreIcon = 0x734;
// push ebx / mov ebx,[esp+0Ch] / cmp dword ptr [ebx],0
const unsigned char kSpawnHead[] = {0x53, 0x8B, 0x5C, 0x24, 0x0C, 0x83, 0x3B, 0x00};
uint32_t dbMenuIcon[2]{};   // the Database icon's first and last word
uint32_t dbStoreIcon[4]{};
volatile LONG dbMenuIconSwaps = 0, dbSpawnLines = 0;
uint32_t dbSpawnSeen[3000]{};
unsigned dbSpawnSeenCount = 0;
void buffs_fxprobe_Note(uint32_t out, const uint32_t* guid, uint32_t parent, uint32_t caller);   // runtime_coop.inc: buffs::fxprobe::Note (0.1.3.234)
void OnDbSpawnInner(safetyhook::Context& ctx) {
    const uint32_t esp = static_cast<uint32_t>(ctx.esp);
    uint32_t args[3]{}, guid[4]{};
    if (!Read(esp, args, sizeof(args)) || !Read(args[2], guid, 16)) return;   // return address, parent, the GUID's address
    gadgets::dpadprobe::Spawn(esp, args[0], args[1], guid);   // 0.1.3.452: the gadgets' d-pad menu probe ([Gadgets] DpadMenuProbe)
    {   // 0.1.3.234: the effect probe ([Debug] FxProbe): the slot is the third argument
        uint32_t slotAt = 0;
        if (Read(esp + 12, &slotAt, 4)) buffs_fxprobe_Note(slotAt, guid, args[1], args[0]);
    }
    const LONG at = InterlockedCompareExchange(&dbPageActionAt, 0, 0);
    // LogProbe: every kind of 3D element (who spawned which GUID) once in the session, wherever:
    // the RIG menu's pages and the game's own store (its STORE title, its icons)
    if (logprobe::on && InterlockedCompareExchange(&dbSpawnLines, 0, 0) < 3000) {
        const uint32_t mark = (args[0] * 2654435761u) ^ guid[0] ^ (guid[3] << 1);
        bool fresh = true;
        for (unsigned i = 0; i < dbSpawnSeenCount && fresh; ++i) fresh = dbSpawnSeen[i] != mark;
        if (fresh && dbSpawnSeenCount < std::size(dbSpawnSeen)) {
            dbSpawnSeen[dbSpawnSeenCount++] = mark;
            InterlockedIncrement(&dbSpawnLines);
            logprobe::SpawnSeen(args[0], args[1], guid);
        }
    }
    (void)at;
    // UiProbe: every element spawned with this Isaac as its parent, once per GUID, with the caller
    // (26.11.: the tutorial boxes spawn here, parented to Isaac; this tells which code shows them)
    // 0.213: the RIG probe: the first 150 GUIDs spawned with this Isaac as parent are logged too
    // (with the time: the RIG menu's elements come up as it opens)
    static LONG rigProbeSpawns = 0;
    if (uiTextProbe || InterlockedCompareExchange(&rigProbeSpawns, 0, 0) < 150) {
        const uint32_t isaac = LocalCampaignPlayer();
        if (isaac && (args[1] == isaac || args[1] == isaac + 0x10)) {
            static uint32_t seen[200][2]{};
            static LONG count = 0;
            bool fresh = true;
            for (LONG i = 0; i < count && fresh; ++i) fresh = !(seen[i][0] == guid[0] && seen[i][1] == guid[3]);
            if (fresh && count < 200) {
                seen[count][0] = guid[0];
                seen[count][1] = guid[3];
                ++count;
                InterlockedIncrement(&rigProbeSpawns);
                uint32_t slot = 0, pos[4]{};
                Read(esp + 12, &slot, 4);
                uint32_t posAt = 0;
                Read(esp + 16, &posAt, 4);
                if (posAt) Read(posAt, pos, sizeof(pos));
                gate::Event("ui probe isaac element: GUID %08X-%08X-%08X-%08X from %08X, slot %08X, position %08X %08X %08X (tick %lu)", guid[0], guid[1], guid[2], guid[3], args[0], slot,
                            pos[0], pos[1], pos[2], static_cast<unsigned long>(GetTickCount()));
            }
        }
    }
    if (!dbMenuIcon[0] || !dbMay || guid[0] != dbMenuIcon[0] || guid[3] != dbMenuIcon[1]) return;
    if (!(dbStoreIcon[0] | dbStoreIcon[3])) return;
    const uint32_t mine = Addr(dbStoreIcon);
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(esp + 8)), &mine, 4);   // the GUID argument: ours
    InterlockedIncrement(&dbMenuIconSwaps);
}
void OnDbSpawn(safetyhook::Context& ctx) {
    __try {
        OnDbSpawnInner(ctx);
    } __except (DbFilter(GetExceptionCode())) {
    }
}
// The store icon from the player, each tick while the store may open (logged once when found).
void DbStoreIconTick(uint32_t player) {
    uint32_t g[4]{};
    if (!player || !Read(player + kPlayerStoreIcon, g, 16) || !(g[0] | g[3])) return;
    if (std::memcmp(g, dbStoreIcon, 16) != 0) {
        std::memcpy(dbStoreIcon, g, 16);
        Line("database page: the locator's store icon %08X-%08X-%08X-%08X", g[0], g[1], g[2], g[3]);
    }
}

// After a purchase: the page's rows again (prices, OWNED, an upgrade gone), as its own action 0x22
// lays them out (0x00EC2B20, thiscall: the six rows from the page's row vector, each one's text
// and icon asked again). Only while the page is on screen and showing our list.
constexpr uint32_t kLayoutRowsRva = 0xAC2B20, kHighlightRva = 0xAC2D20;
volatile LONG dbRelayouts = 0;
void DbFill(uint32_t sm);
int DbRelayoutFilter(unsigned) { InterlockedIncrement(&dbFaults); return EXCEPTION_EXECUTE_HANDLER; }
// Asked for after a purchase and whenever a row's text changes (a gun or suit that arrived: BUSY
// to OWNED / WORN); done at most every 750 ms (three purchases in a row, three relayouts at once,
// crashed the game, 25.11.).
bool dbRelayoutWanted = false;
DWORD dbRelayoutAt = 0;
bool DbRowsChanged() {
    if (!dbShowingSm || dbRowCount <= 0) return false;
    const int tab = dbRows[0].tab;
    if (tab < 0 || tab >= coop_shop::kTabs) return false;
    if (dbTabCount[tab] != dbRowCount && !(dbTabCount[tab] == 0 && dbRowCount == 1)) return true;
    for (int i = 0; i < dbRowCount && i < dbTabCount[tab]; ++i)
        if (std::strcmp(dbTabs[tab][i].text, dbRows[i].text) != 0) return true;
    return false;
}
// The page closed (its action 0x02; 0x17 opens it again): rows laid out into a closed page are
// never taken down again and stay where the menu was, in the world (25.11.: a store row stuck in
// the level after a purchase and the menu closed within the relayout's pause).
volatile LONG dbClosedSm = 0;
volatile LONG dbRelayoutsSkipped = 0;
void DbRelayout(DWORD now) {
    const uint32_t sm = dbShowingSm;
    const LONG at = InterlockedCompareExchange(&dbPageActionAt, 0, 0);
    if (!sm || !at || now - static_cast<DWORD>(at) > 500) { dbRelayoutWanted = false; return; }
    if (static_cast<uint32_t>(InterlockedCompareExchange(&dbClosedSm, 0, 0)) == sm) {
        dbRelayoutWanted = false;
        if (InterlockedIncrement(&dbRelayoutsSkipped) <= 10) Line("database page: closed before its relayout: no rows laid out into it");
        return;
    }
    if (now - dbRelayoutAt < 750) return;   // still wanted: the next tick after the pause
    dbRelayoutWanted = false;
    dbRelayoutAt = now;
    __try {
        // 0x00EC2B20 walks the page's current row (+0x98) through the six rows and leaves it past
        // them (null with six rows or fewer); the page's own next action puts it back on the
        // selected row, ours must do the same (25.11.: the next A press read null, 0x00ED1EA9)
        uint32_t* current = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(sm + kSmSelected));
        const uint32_t selected = *current;
        DbFill(sm);
        reinterpret_cast<void(__thiscall*)(void*)>(base + kLayoutRowsRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(sm)));
        *current = selected;
        // and the selected row highlighted again, as the page's action 0x20 does on entering its
        // list (0x00EC2D20: the cursor row +0x140 drawn highlighted, +0x98 left on it)
        reinterpret_cast<void(__thiscall*)(void*)>(base + kHighlightRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(sm)));
        if (!*current) *current = selected;
        InterlockedIncrement(&dbRelayouts);
    } __except (DbRelayoutFilter(GetExceptionCode())) {
    }
}
// Each tick: the store's items while the page is open and the store may open; the page's purchase.
void DbTick(uint32_t player, bool mpMap, DWORD now) {
    if (!dbHooked) return;
    const bool may = player && Gate(player, mpMap) == coop_shop::GateOut::Open;
    const LONG at = InterlockedCompareExchange(&dbPageActionAt, 0, 0);
    const bool pageOpen = at && now - static_cast<DWORD>(at) < 2000;
    dbMay = may;
    // the page showed the logs: the store may not open now; the player is told why (once in 5 s)
    if (InterlockedExchange(&dbClosedNoticeDue, 0) && !may && player && now - dbClosedNoticeAt > 5000) {
        dbClosedNoticeAt = now;
        const coop_shop::GateOut gate = Gate(player, mpMap);
        InterlockedIncrement(&dbClosedNotices);
        Line("database page opened while the store is closed (%s): the game's logs shown", coop_shop::GateName(gate));
        Announce("%s", coop_shop::GateNotice(gate));
    }
    dbTitleNow = may && dbTitleWanted;
    DbTitleTick(may && dbTitleWanted);
    if (may) DbStoreIconTick(player);
    if (!may) dbReady = false;
    else if (pageOpen && (!dbReady || now - dbBuiltAt > 500)) DbBuild(player, now);
    if (may && pageOpen && DbRowsChanged()) dbRelayoutWanted = true;
    if (dbRelayoutWanted) DbRelayout(now);
    const LONG row = InterlockedExchange(&dbBuyRow, -1);
    if (row < 0) return;
    const DbRow want = dbBuy;
    if (!may) {
        const coop_shop::GateOut gate = Gate(player, mpMap);
        Line("database page: purchase refused: %s", coop_shop::GateName(gate));
        Announce("%s", coop_shop::GateNotice(gate));
        return;
    }
    // the store's own purchase, on the row the page showed (Buy checks it is still that item)
    const coop_shop::Cursor savedCursor = cursor;
    cursor.tab = want.tab;
    Rebuild(player);
    int found = -1;
    for (int i = 0; i < itemCount; ++i)
        if (items[i].kind == want.kind && items[i].ref == want.ref && items[i].sub == want.sub) { found = i; break; }
    if (found < 0) {
        Line("database page: purchase skipped: %s is no longer offered", want.text);
        Announce("THE LIST CHANGED, CHECK AND TRY AGAIN");
    } else {
        InterlockedIncrement(&dbBuys);
        Line("database page: buying %s", want.text);
        cursor.row[want.tab] = found;
        status[0] = 0;
        Buy(player);
        // the result as a notice: the page has no status line
        if (status[0]) Announce("%s", status);
        int32_t credits = Credits(player);
        char number[24];
        coop_shop::FormatCredits(number, sizeof(number), credits < 0 ? 0 : credits);
        Line("database page: %s, %s credits left", status[0] ? status : "done", number);
    }
    cursor = savedCursor;
    dirty = true;
    DbBuild(player, now);
    dbRelayoutWanted = true;
}

// --- the page's hooks (game thread) ---
// Before the page loads its chapters: the store's 5 tabs as its chapters, the first shown; the
// page's own back when the store may not open.
void DbChapters(uint32_t sm) {
    constexpr uint32_t fields[4] = {kSmChapter, kSmTabPos, kSmChapters, kSmTabCount};
    uint32_t* at[4];
    for (int i = 0; i < 4; ++i) at[i] = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(sm + fields[i]));
    if (dbMay && dbHooked) {
        // the page's own values, kept to put back: whenever they are not ours (a page freed and a new
        // one made at the same address is a new page: 25.11., crash 33660)
        if (dbTabsSm != sm || *at[2] != static_cast<uint32_t>(coop_shop::kTabs) || *at[3] != 3) {
            for (int i = 0; i < 4; ++i) dbSaved[i] = *at[i];
            dbTabsSm = sm;
        }
        // the page made only as many tab slots as it had chapters (0x00EC2780: 3 at most; on a
        // survival map 2). A slot (12 bytes at +0x100: its element, its name's text object, its
        // chapter) that holds no element and no text object of the page's own kind starts empty
        // instead of with whatever the memory held (25.11.: the RIG menu stopped following Isaac;
        // crash 33660 at 0x00E9ED3D releasing a "text object" at 0x79)
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t slot = sm + 0x100 + i * 12;
            uint32_t element = 0, text = 0, vt = 0;
            Read(slot, &element, 4);
            Read(slot + 4, &text, 4);
            const bool textOk = !text || (text >= 0x10000 && Read(text, &vt, 4) && vt == base + kTextVtableRva);
            // a live element links back to its slot (+8, as 0x006D8020 clears it): one of those is
            // never forgotten (a forgotten element stays in the world where the menu was)
            uint32_t back = 0;
            const bool elementLive = element >= 0x10000 && Read(element + 8, &back, 4) && back == slot;
            const bool elementOk = !element || elementLive;
            if (!elementOk) {
                std::memset(reinterpret_cast<void*>(static_cast<uintptr_t>(slot)), 0, 4);
                InterlockedIncrement(&dbSlotsCleared);
            }
            if (!textOk) {
                std::memset(reinterpret_cast<void*>(static_cast<uintptr_t>(slot + 4)), 0, 8);
                InterlockedIncrement(&dbSlotsCleared);
            }
        }
        *at[0] = 0;
        *at[1] = 0;
        *at[2] = coop_shop::kTabs;
        *at[3] = 3;
    } else if (dbTabsSm == sm) {
        for (int i = 0; i < 4; ++i) *at[i] = dbSaved[i];
        dbTabsSm = 0;
    }
}
// 0.211: the pages open now (opened by action 0x17, closed by 0x02): the break between waves
// counted the RIG as open only within 2 s of the page's last action, so a RIG left open without
// pressing anything ended the break (the user: "the break ends with my rig open")
volatile LONG dbOpenSm[4]{};
volatile LONG dbOpenSince = 0;
bool DbPageOpen() {
    for (const volatile LONG& s : dbOpenSm) if (InterlockedCompareExchange(const_cast<volatile LONG*>(&s), 0, 0)) return true;
    return false;
}
void DbPagesForget() { for (volatile LONG& s : dbOpenSm) InterlockedExchange(&s, 0); }
// 0.217: the RIG menu itself (the user: "break still ends with rig open"; only its Database page was
// known). From the game's code (the image dump, 29.11.): PlayerUIMainSM is made by its state table's
// factory (0x010BEE20, 0x6C bytes; its constructor 0x010A1F40 sets the vtable 0x01B756AC at
// 0x010A1F56) and let go by its deleting destructor (vtable[1], 0x010A2010); +0x50 is its player.
// Each one made and let go is tracked here; while one of this Isaac's lives, the RIG counts as
// open. Logged with the time (the first 60), to see that it follows the RIG opening and closing.
constexpr uint32_t kRigSmCtorAt = 0xCA1F56, kRigSmDtor = 0xCA2010, kRigSmPlayer = 0x50;
const unsigned char kRigSmCtorHead[] = {0xC7, 0x06, 0xAC, 0x56, 0xB7, 0x01};   // mov dword ptr [esi], 01B756AC
const unsigned char kRigSmDtorHead[] = {0x56, 0x8B, 0xF1, 0xE8};               // push esi / mov esi,ecx / call
safetyhook::MidHook rigSmCtorHook, rigSmDtorHook;
volatile LONG rigSms[8]{};
volatile LONG rigMade = 0, rigGone = 0, rigLines = 0;
bool rigHooked = false;
void OnRigSmCtor(safetyhook::Context& ctx) {
    const LONG sm = static_cast<LONG>(ctx.esi);
    for (volatile LONG& s : rigSms) if (InterlockedCompareExchange(&s, sm, 0) == 0) break;
    InterlockedIncrement(&rigMade);
    uint32_t player = 0;
    Read(static_cast<uint32_t>(ctx.esi) + kRigSmPlayer, &player, 4);
    if (InterlockedIncrement(&rigLines) <= 60) gate::Event("rig: PlayerUIMainSM %08X made for %08X (tick %lu)", static_cast<uint32_t>(sm), player, static_cast<unsigned long>(GetTickCount()));
}
void OnRigSmDtor(safetyhook::Context& ctx) {
    const LONG sm = static_cast<LONG>(ctx.ecx);
    bool ours = false;
    for (volatile LONG& s : rigSms) ours = InterlockedCompareExchange(&s, 0, sm) == sm || ours;
    if (!ours) return;
    InterlockedIncrement(&rigGone);
    if (InterlockedIncrement(&rigLines) <= 60) gate::Event("rig: PlayerUIMainSM %08X let go (tick %lu)", static_cast<uint32_t>(sm), static_cast<unsigned long>(GetTickCount()));
}
// This Isaac's RIG menu is up (a live PlayerUIMainSM whose player is him).
// 0.218: any one made and not let go counts (0.217 also asked for its vtable and its player, and the
// break still ended with the RIG open the whole break: "rig: ... made" at the break's start, "let go"
// after the next wave began). Solo and on a client there is only this Isaac's; the log says why.
bool RigOpen() {
    if (!rigHooked) return false;
    for (const volatile LONG& s : rigSms)
        if (InterlockedCompareExchange(const_cast<volatile LONG*>(&s), 0, 0)) return true;
    return false;
}
void OnDbAction(safetyhook::Context& ctx) {
    InterlockedExchange(&dbPageActionAt, static_cast<LONG>(GetTickCount() | 1));
    uint32_t action = 0;
    // 0.213: the RIG probe (the user: "the break skips when the rig is open"; only the Database page
    // is known to the break): each page and action this hook sees, once, the page's class with it,
    // to tell whether the RIG's other pages pass here too
    if (Read(static_cast<uint32_t>(ctx.esp) + 0x10, &action, 4)) {
        static uint32_t seen[120]{};
        static LONG count = 0;
        uint32_t vt = 0;
        Read(static_cast<uint32_t>(ctx.ecx), &vt, 4);
        const uint32_t key = (vt * 2654435761u) ^ action;
        bool fresh = true;
        for (LONG i = 0; i < count && fresh; ++i) fresh = seen[i] != key;
        if (fresh && count < 120) {
            seen[count++] = key;
            gate::Event("rig probe: page %08X (class %08X) action %X", static_cast<uint32_t>(ctx.ecx), vt ? vt - static_cast<uint32_t>(base) : 0, action);
        }
    }
    action = 0;
    if (Read(static_cast<uint32_t>(ctx.esp) + 0x10, &action, 4) && action == 0x17) {
        dbPageOpenedAt = GetTickCount();
        InterlockedCompareExchange(&dbClosedSm, 0, static_cast<LONG>(ctx.ecx));
        bool have = false;
        for (volatile LONG& s : dbOpenSm) have = have || s == static_cast<LONG>(ctx.ecx);
        if (!have)
            for (volatile LONG& s : dbOpenSm)
                if (InterlockedCompareExchange(&s, static_cast<LONG>(ctx.ecx), 0) == 0) break;
    }
    if (action == 0x02) {   // the page closing: no relayout of ours may follow
        InterlockedExchange(&dbClosedSm, static_cast<LONG>(ctx.ecx));
        dbRelayoutWanted = false;
        for (volatile LONG& s : dbOpenSm) InterlockedCompareExchange(&s, 0, static_cast<LONG>(ctx.ecx));
    }
    if (Read(static_cast<uint32_t>(ctx.esp) + 0x10, &action, 4) && action == kActionLoadChapters) {
        __try {
            DbChapters(static_cast<uint32_t>(ctx.ecx));
        } __except (DbFilter(GetExceptionCode())) {
        }
    }
    logprobe::ActionSeen(static_cast<uint32_t>(ctx.esp), static_cast<uint32_t>(ctx.ecx));
}
// A tab's name: a list of ours with only the name (+0x68), for the slot's chapter.
struct alignas(16) DbTabName { unsigned char bytes[0x80]; };
DbTabName dbTabNames[coop_shop::kTabs]{};
char dbTabText[coop_shop::kTabs][24]{};
void OnDbTabNameInner(safetyhook::Context& ctx) {
    const uint32_t sm = static_cast<uint32_t>(ctx.edi), slot = static_cast<uint32_t>(ctx.esi);
    if (sm != dbTabsSm || !sm || slot >= 16) return;
    uint32_t chapter = 0;
    if (!Read(sm + kSmSlotChapters + slot * 12, &chapter, 4) || chapter >= static_cast<uint32_t>(coop_shop::kTabs)) return;
    char* text = dbTabText[chapter];
    std::snprintf(text, sizeof(dbTabText[0]), "%s", coop_shop::TabName(static_cast<int>(chapter)));
    for (char* p = text; *p; ++p) *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
    const uint32_t at = Addr(text);
    std::memcpy(dbTabNames[chapter].bytes + 0x68, &at, 4);
    ctx.eax = reinterpret_cast<uintptr_t>(&dbTabNames[chapter]);
}
void OnDbTabName(safetyhook::Context& ctx) {
    __try {
        OnDbTabNameInner(ctx);
    } __except (DbFilter(GetExceptionCode())) {
    }
}
// The store tabs a page tab lists: with n page tabs, page tab p lists store tabs p, p+n, ...
int DbStoreTabs(uint32_t sm, int* out) {
    uint32_t chapter = 0;
    if (sm == dbTabsSm && Read(sm + kSmChapter, &chapter, 4) && chapter < static_cast<uint32_t>(coop_shop::kTabs)) {
        out[0] = static_cast<int>(chapter);   // the store's tabs are the page's chapters
        return 1;
    }
    uint32_t pos = 0, count = 0;
    Read(sm + kSmTabPos, &pos, 4);
    Read(sm + kSmTabCount, &count, 4);
    if (count < 1 || count > 16) count = 1;
    if (pos >= count) pos = 0;
    int n = 0;
    if (count >= static_cast<uint32_t>(coop_shop::kTabs)) out[n++] = static_cast<int>(pos % coop_shop::kTabs);
    else
        for (uint32_t t = pos; t < static_cast<uint32_t>(coop_shop::kTabs); t += count) out[n++] = static_cast<int>(t);
    return n;
}
// A real list seen: the template of ours. The survival maps have the chapters' lists but no
// entries in them (+0x58 the chapter's log count, +0x70 0: DS2LogProbe.log of 25.11., the rows
// blank): the entries are then made here, a log entry's two vtables, its data (our own, zeroed,
// the text log type) and its text, which is all the page reads of a row.
constexpr uint32_t kLogEntryVtableRva = 0x1772D98, kLogEntryRefVtableRva = 0x1772D94, kDataFlags = 0x30C;
struct alignas(16) DbData { unsigned char bytes[0x400]; };
DbData dbData{};
bool dbRealEntry = false;
volatile LONG dbMadeEntries = 0;
void DbTakeTemplate(uint32_t list) {
    if (!list) return;
    // the list object: copied again while nothing refers to our copy (a new level's lists)
    uint32_t chain = 0;
    std::memcpy(&chain, dbList.bytes + kListChain, 4);
    if (!chain) {
        if (!Read(list, dbList.bytes, sizeof(dbList.bytes))) return;
        std::memset(dbList.bytes + kListChain, 0, 4);   // no references to our copy yet
    }
    uint32_t count = 0, entries = 0, ref = 0, vtable = 0;
    static unsigned char entry[kDbEntryBytes];
    const bool real = Read(list + kListCountB, &count, 4) && count && Read(list + kListEntries, &entries, 4) && Read(entries, &ref, 4) && ref >= 0x10010 &&
                      Read(ref - 0x10, entry, sizeof(entry)) && Read(ref - 0x10, &vtable, 4) && vtable == base + kLogEntryVtableRva;
    if (real) {
        for (auto& e : dbEntries) std::memcpy(e.bytes, entry, sizeof(entry));
        dbRealEntry = true;
    } else if (!dbTemplate || dbRealEntry) {   // a copy from another map would point at its data
        std::memset(dbData.bytes, 0, sizeof(dbData.bytes));
        const uint32_t flags = 1, data = Addr(&dbData), vt = base + kLogEntryVtableRva, refVt = base + kLogEntryRefVtableRva;
        std::memcpy(dbData.bytes + kDataFlags, &flags, 4);
        for (auto& e : dbEntries) {
            std::memset(e.bytes, 0, sizeof(e.bytes));
            std::memcpy(e.bytes, &vt, 4);
            std::memcpy(e.bytes + kEntryData, &data, 4);
            std::memcpy(e.bytes + 0x10, &refVt, 4);
        }
        dbRealEntry = false;
        if (InterlockedIncrement(&dbMadeEntries) == 1) Line("database page: no log entry on this map to copy: the rows are made from scratch");
    }
    dbTemplate = true;
}
void DbFill(uint32_t sm);
void OnDbListInner(safetyhook::Context& ctx) {
    InterlockedIncrement(&dbFetches);
    const uint32_t sm = static_cast<uint32_t>(ctx.esi), real = static_cast<uint32_t>(ctx.eax);
    DbTakeTemplate(real);
    if (!dbReady && dbMay && sm == dbTabsSm) {   // the page came before the tick could fill the tabs
        if (const uint32_t player = inLevel ? LocalCampaignPlayer() : 0) DbBuild(player, GetTickCount());
    }
    if (!dbReady) {
        dbShowingSm = 0;
        InterlockedIncrement(&dbReal);
        InterlockedExchange(&dbClosedNoticeDue, 1);   // 27.11. (7): "there was no store in the RIG": DbTick says why
        return;
    }
    if (!dbTemplate) {
        dbShowingSm = 0;
        if (InterlockedIncrement(&dbNoTemplate) == 1) Line("database page: no log entry to copy yet: the page shows the logs (read one log first)");
        return;
    }
    DbFill(sm);
    dbShowingSm = sm;
    InterlockedIncrement(&dbShown);
    ctx.eax = reinterpret_cast<uintptr_t>(&dbList);
}
// The store's rows for the page's tab into our list.
void DbFill(uint32_t sm) {
    int tabs[coop_shop::kTabs];
    const int n = DbStoreTabs(sm, tabs);
    dbRowCount = 0;
    for (int k = 0; k < n; ++k)
        for (int i = 0; i < dbTabCount[tabs[k]] && dbRowCount < static_cast<int>(kDbMax); ++i) {
            const DbItem& d = dbTabs[tabs[k]][i];
            DbRow& r = dbRows[dbRowCount];
            r.tab = tabs[k];
            r.kind = d.kind;
            r.ref = d.ref;
            r.sub = d.sub;
            if (n > 1 && i == 0) std::snprintf(r.text, sizeof(r.text), "%s: %s", coop_shop::TabName(tabs[k]), d.text);
            else std::snprintf(r.text, sizeof(r.text), "%s", d.text);
            for (char* p = r.text; *p; ++p) *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
            std::memcpy(r.icon, d.icon, 16);
            r.hasIcon = d.hasIcon;
            const uint32_t text = Addr(r.text);
            std::memcpy(dbEntries[dbRowCount].bytes + kEntryText, &text, 4);
            dbSlots[dbRowCount][0] = Addr(&dbEntries[dbRowCount]) + 0x10;
            dbSlots[dbRowCount][1] = 0;
            ++dbRowCount;
        }
    if (dbRowCount == 0) {   // an empty store tab: one line that says so
        DbRow& r = dbRows[0];
        r = DbRow{};
        r.tab = tabs[0];
        r.ref = -2;
        std::snprintf(r.text, sizeof(r.text), "%s: NOTHING ON OFFER", coop_shop::TabName(tabs[0]));
        for (char* p = r.text; *p; ++p) *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
        const uint32_t text = Addr(r.text);
        std::memcpy(dbEntries[0].bytes + kEntryText, &text, 4);
        dbSlots[0][0] = Addr(&dbEntries[0]) + 0x10;
        dbSlots[0][1] = 0;
        dbRowCount = 1;
    }
    const uint32_t count = static_cast<uint32_t>(dbRowCount), slots = Addr(dbSlots);
    std::memcpy(dbList.bytes + kListCountA, &count, 4);
    std::memcpy(dbList.bytes + kListCountB, &count, 4);
    std::memcpy(dbList.bytes + kListEntries, &slots, 4);
}
void OnDbList(safetyhook::Context& ctx) {
    __try {
        OnDbListInner(ctx);
    } __except (DbFilter(GetExceptionCode())) {
    }
}
void OnDbText(safetyhook::Context& ctx) {
    const uint32_t entry = static_cast<uint32_t>(ctx.edx);
    logprobe::RowSeen(entry, static_cast<uint32_t>(ctx.eax), static_cast<uint32_t>(ctx.esp));
    const int row = DbRowOf(entry);
    if (row < 0) return;
    ctx.eax = reinterpret_cast<uintptr_t>(row < dbRowCount ? dbRows[row].text : dbNoText);   // copied by the text object at once
    InterlockedIncrement(&dbTexts);
}
constexpr uint32_t kReleaseRva = 0x29DF90;
volatile LONG dbIconsHidden = 0;
void OnDbIconInner(safetyhook::Context& ctx) {
    uint32_t node = 0, entry = 0;
    if (!Read(static_cast<uint32_t>(ctx.esi) + kSmSelected, &node, 4) || !Read(node, &entry, 4)) return;
    const int row = DbRowOf(entry);
    if (row < 0) return;
    if (row >= dbRowCount || !dbRows[row].hasIcon) {
        // a row of ours without an item icon: no log icon either. The slot's old icon goes (as
        // 0x00B94010 itself lets it go before a new one: 0x0069DF90 on the slot), and a zero GUID
        // spawns nothing.
        uint32_t slot = 0, held = 0;
        if (Read(static_cast<uint32_t>(ctx.ebp) + 8, &slot, 4) && slot && Read(slot, &held, 4) && held)
            reinterpret_cast<void(__thiscall*)(void*)>(base + kReleaseRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(slot)));
        std::memset(reinterpret_cast<void*>(static_cast<uintptr_t>(ctx.esp + 0x10)), 0, 16);
        InterlockedIncrement(&dbIconsHidden);
        return;
    }
    std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(ctx.esp + 0x10)), dbRows[row].icon, 16);
    InterlockedIncrement(&dbIconsSet);
    // to the row's right end: the page lays its 3 tabs out side by side 0x178 of its layout data
    // apart (0x00EC37D0: x minus slot * that), which spans the rows' width; the icon (at the
    // row's start + 0x174, 0x00EB0CF2) moves dbIconShift percent of a tab's width that way
    if (dbIconShift) {
        uint32_t layoutRef = 0, layoutData = 0;
        float tabStep = 0.0f, iconAt = 0.0f, rowStep = 0.0f;
        if (Read(static_cast<uint32_t>(ctx.esi) + 0x6C, &layoutRef, 4) && layoutRef > 0x10 && Read(layoutRef - 0x10 + 0xC, &layoutData, 4) &&
            Read(layoutData + 0x178, &tabStep, 4) && std::isfinite(tabStep) && std::fabs(tabStep) < 1000.0f) {
            float* x = reinterpret_cast<float*>(static_cast<uintptr_t>(ctx.esp + 0x20));
            if (!dbLayoutLogged) {
                dbLayoutLogged = true;
                Read(layoutData + 0x174, &iconAt, 4);
                Read(layoutData + 0x170, &rowStep, 4);
                Line("database page: layout row step %.3f, icon at +%.3f, tab step %.3f; the icon moves %d%% of a tab step (x %.3f -> %.3f)", rowStep, iconAt,
                     tabStep, dbIconShift, *x, *x - tabStep * static_cast<float>(dbIconShift) / 100.0f);
            }
            *x -= tabStep * static_cast<float>(dbIconShift) / 100.0f;
            // up: the rows go down the page by the layout's row step (+0x170) less y each
            float step = 0.0f;
            if (dbIconRaise && Read(layoutData + 0x170, &step, 4) && std::isfinite(step) && std::fabs(step) < 1000.0f)
                x[1] += step * static_cast<float>(dbIconRaise) / 100.0f;
        }
    }
}
void OnDbIcon(safetyhook::Context& ctx) {
    __try {
        OnDbIconInner(ctx);
    } __except (DbFilter(GetExceptionCode())) {
    }
}
// LT or RT held on a pad (the game's own XInputGetState, through the input gate).
constexpr uint32_t kCondPrevTab = 0x12, kCondNextTab = 0x13;
volatile LONG dbTriggerTabs = 0, dbNullSelects = 0;
int dbPadUser = 0;
bool DbTriggerHeld() {
    struct PadState { DWORD packet; uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } state{};
    const auto fn = focusrate::realPad;
    if (!fn) return false;
    for (int k = 0; k < 4; ++k) {
        const DWORD user = static_cast<DWORD>((dbPadUser + k) & 3);
        if (fn(user, &state) == ERROR_SUCCESS) {
            dbPadUser = static_cast<int>(user);
            return state.lt > 40 || state.rt > 40;
        }
    }
    return false;
}
bool __fastcall OnDbCond(uint32_t sm, void*, uint32_t a1, uint32_t a2, uint32_t cond, uint32_t a4) {
    // the select check reads the current row unchecked (0x00ED1EA3): none on our page, no select
    if (cond == kCondSelect && sm && sm == dbShowingSm) {
        uint32_t current = 0;
        if (!Read(sm + kSmSelected, &current, 4) || !current) { InterlockedIncrement(&dbNullSelects); return false; }
    }
    const bool result = dbCondHook.thiscall<bool>(reinterpret_cast<void*>(static_cast<uintptr_t>(sm)), a1, a2, cond, a4);
    if (!result || sm != dbShowingSm || !dbShowingSm) return result;
    if (cond == kCondForcePlay || cond == kCondTutorials || cond == kCondForceCheck || cond == kCondMoreChapters) { InterlockedIncrement(&dbRefusedConds); return false; }
    // the tabs with the d-pad (and the keyboard) only: LT / RT held, the page's next / previous
    // tab is refused (the page reads both as one action of its own)
    if ((cond == kCondPrevTab || cond == kCondNextTab) && sm == dbTabsSm && DbTriggerHeld()) { InterlockedIncrement(&dbTriggerTabs); return false; }
    if (cond != kCondSelect) return result;
    uint32_t node = 0, entry = 0;
    Read(sm + kSmSelected, &node, 4);
    if (node) Read(node, &entry, 4);
    const int row = DbRowOf(entry);
    if (row < 0) return result;   // not ours after all: the game's log
    if (row < dbRowCount && dbRows[row].ref != -2 && InterlockedCompareExchange(&dbBuyRow, 0, 0) < 0) {
        dbBuy = dbRows[row];
        InterlockedExchange(&dbBuyRow, row);
    }
    return false;   // the page stays on the list
}
// The page's row layout (0x00EC2B20) lets each row slot's text object go first (+8, its count
// down, at zero freed) and, on a row with no entry (a list shorter than the six rows), never
// clears the pointer: the next layout lets the same object go again, freed memory written (25.11.:
// crash 8968, the game's heap broken, after store tabs with fewer than six items and relayouts).
// Here, on that branch (0x00EC2CD9, after the empty row's frame came up), the slot forgets it.
safetyhook::MidHook dbEmptyRowHook;
constexpr uint32_t kEmptyRowRva = 0xAC2CD9;
// lea ecx,[edi+4] / add esp,1Ch / cmp dword ptr [ecx],0
const unsigned char kEmptyRowHead[] = {0x8D, 0x4F, 0x04, 0x83, 0xC4, 0x1C, 0x83, 0x39, 0x00};
volatile LONG dbEmptyRowsCleared = 0;
void OnDbEmptyRow(safetyhook::Context& ctx) {
    __try {
        uint32_t* text = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(ctx.edi + 8));
        if (*text) {
            *text = 0;
            InterlockedIncrement(&dbEmptyRowsCleared);
        }
    } __except (DbFilter(GetExceptionCode())) {
    }
}
bool DbStoreOn() { return dbHooked; }
// 0.1.3.383: the grab prompt wants the UI element spawns too (the game's grab button icon is
// most likely one: the struggle data's m_buttonMashVFXGUID at m_buttonMashVFXBone on Isaac, and
// 0.1.3.381's world-effect probe did not see it). Installed once, by whichever asks first.
bool ArmUiSpawns(FILE* log) {
    if (dbSpawnHook) return true;
    return hook_site::InstallMid(log, "menu element spawns (UI elements: the grab icon probe)", base + kSpawnRva, kSpawnHead, sizeof(kSpawnHead), OnDbSpawn, dbSpawnHook);
}
// 0.1.3.452: the gadgets' d-pad menu probe wants the UI text copies too (installed once; the
// store's DATABASE title shares the hook).
bool ArmUiTexts(FILE* log) {
    if (dbTextCopyHook) return true;
    return hook_site::InstallMid(log, "menu text copies (the d-pad menu probe)", base + kTextCopyRva, kTextCopyHead, sizeof(kTextCopyHead), OnTextCopy, dbTextCopyHook);
}
void InstallDb(FILE* log, const std::string& ini) {
    dbWanted = GetPrivateProfileIntA("Shop", "RigDatabase", 1, ini.c_str()) != 0;
    const int iconMode = static_cast<int>(GetPrivateProfileIntA("Shop", "RigDatabaseIcons", 1, ini.c_str()));
    dbIcons = iconMode > 0;
    dbIconOffset = iconMode == 2 ? 0x28C : 0x23C;
    dbIconShift = static_cast<int>(GetPrivateProfileIntA("Shop", "RigDatabaseIconPlace", 400, ini.c_str()));
    dbIconRaise = static_cast<int>(GetPrivateProfileIntA("Shop", "RigDatabaseIconRaise", 10, ini.c_str()));
    const bool probe = logprobe::Wanted(ini);
    {   // [Buffs] UiProbe in DS2Survival.ini: the texts of the game's UI (UiTextProbe)
        const size_t slash = ini.find_last_of("\\/");
        const std::string survival = ds2coop::ConfigFile(slash == std::string::npos ? std::string() : ini.substr(0, slash + 1), "DS2Survival.ini");
        uiTextProbe = GetPrivateProfileIntA("Buffs", "UiProbe", 0, survival.c_str()) != 0;
    }
    if (!dbWanted && !probe) return;
    // the layout's empty rows: on whenever the store is (the logs' own short chapters gain too)
    if (dbWanted) hook_site::InstallMid(log, "database page empty rows (their text let go once)", base + kEmptyRowRva, kEmptyRowHead, sizeof(kEmptyRowHead), OnDbEmptyRow, dbEmptyRowHook);
    // 0.217: the RIG menu's state machine, made and let go (the break counts an open RIG)
    rigHooked = hook_site::InstallMid(log, "rig menu made (PlayerUIMainSM constructor)", base + kRigSmCtorAt, kRigSmCtorHead, sizeof(kRigSmCtorHead), OnRigSmCtor, rigSmCtorHook) &&
                hook_site::InstallMid(log, "rig menu let go (PlayerUIMainSM destructor)", base + kRigSmDtor, kRigSmDtorHead, sizeof(kRigSmDtorHead), OnRigSmDtor, rigSmDtorHook);
    bool ok = hook_site::InstallMid(log, "database page actions", base + kDbActionRva, kDbActionHead, sizeof(kDbActionHead), OnDbAction, dbActionHook);
    ok = hook_site::InstallMid(log, "database page row text", base + kDbTextRva, kDbTextHead, sizeof(kDbTextHead), OnDbText, dbTextHook) && ok;
    if (dbWanted && ok) {
        bool store = hook_site::InstallMid(log, "database page list", base + kDbListRva, kDbListHead, sizeof(kDbListHead), OnDbList, dbListHook);
        store = store && hook_site::Install(log, "database page select", base + kDbCondRva, kDbCondHead, sizeof(kDbCondHead), reinterpret_cast<void*>(OnDbCond), dbCondHook);
        if (store) hook_site::InstallMid(log, "database page tab names", base + kDbTabNameRva, kDbTabNameHead, sizeof(kDbTabNameHead), OnDbTabName, dbTabNameHook);
        if (store && dbIcons) dbIcons = hook_site::InstallMid(log, "database page row icon", base + kDbIconRva, kDbIconHead, sizeof(kDbIconHead), OnDbIcon, dbIconHook);
        if (!store) dbListHook = {};   // no purchases: no store rows either
        dbHooked = store;
        if (store) {
            dbTitleWanted = GetPrivateProfileIntA("Shop", "RigDatabaseTitle", 1, ini.c_str()) != 0;
            if (dbTitleWanted || probe || uiTextProbe) {
                const bool copies = dbTextCopyHook || hook_site::InstallMid(log, "menu text copies (the DATABASE title)", base + kTextCopyRva, kTextCopyHead, sizeof(kTextCopyHead), OnTextCopy,
                                                                        dbTextCopyHook);
                dbTitleWanted = dbTitleWanted && copies;
            }
            char text[64] = "";
            GetPrivateProfileStringA("Shop", "RigDatabaseMenuIcon", "", text, sizeof(text), ini.c_str());
            // "1234ABCD-5678EF90" or "1234ABCD 5678EF90"
            char* end = nullptr;
            const unsigned a = static_cast<unsigned>(std::strtoul(text, &end, 16)), b = end && *end ? static_cast<unsigned>(std::strtoul(end + 1, nullptr, 16)) : 0u;
            if (a && b) { dbMenuIcon[0] = a; dbMenuIcon[1] = b; }
            dbTitleScan = GetPrivateProfileIntA("Shop", "RigTitleScan", 1, ini.c_str()) != 0;
            if (!dbSpawnHook && (dbMenuIcon[0] || probe || uiTextProbe || GetPrivateProfileIntA("Debug", "FxProbe", 0, ini.c_str()) != 0))   // 0.1.3.234: the effect probe sees UI spawns here
                hook_site::InstallMid(log, "menu element spawns (the Database icon)", base + kSpawnRva, kSpawnHead, sizeof(kSpawnHead), OnDbSpawn, dbSpawnHook);
            std::fprintf(log, "shop: the RIG menu's DATABASE title %s, its icon %s\n", dbTitleWanted ? "becomes STORE" : "stays",
                         dbMenuIcon[0] ? "becomes the store's ([Shop] RigDatabaseMenuIcon)" : "stays (no [Shop] RigDatabaseMenuIcon yet)");
        }
    }
    std::fprintf(log, "shop: the store on the RIG menu's Database page %s%s ([Shop] RigDatabase)\n",
                 dbHooked ? "on" : dbWanted ? "OFF (the page did not verify)" : "off", dbHooked ? (dbIcons ? ", item icons on" : ", item icons off") : "");
}
void WriteDbDiagnostics(FILE* log) {
    if (!dbHooked) return;
    static LONG last = -1;
    const LONG sum = dbFetches + dbShown * 3 + dbBuys * 7 + dbFaults * 11 + iconFound * 13 + dbNoTemplate * 17 + dbRefusedConds * 19 + dbRelayouts * 23 + dbTriggerTabs * 29;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "shop database page: lists=%ld ours=%ld logs=%ld no_template=%ld | texts=%ld icons=%ld (found %ld of %ld) | buys=%ld relayouts=%ld refused_conditions=%ld "
                      "trigger_tabs_refused=%ld title_swaps=%ld title_memory=%ld/%ld menu_icon_swaps=%ld log_icons_hidden=%ld null_selects=%ld tab_slots_cleared=%ld faults=%ld\n",
                 dbFetches, dbShown, dbReal, dbNoTemplate, dbTexts, dbIconsSet, iconFound, iconLookups, dbBuys, dbRelayouts, dbRefusedConds, dbTriggerTabs, dbTitleSwaps, dbTitlePatches, dbTitleHitCount, dbMenuIconSwaps, dbIconsHidden, dbNullSelects, dbSlotsCleared, dbFaults);
}
