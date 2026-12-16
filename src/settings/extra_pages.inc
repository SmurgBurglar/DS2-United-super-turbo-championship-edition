// Dead Space 2 United by Richard Hafer.
// Included by native_menu.inc within native_settings, after extra_tab.inc.
//
// 0.1.3.387: the Extra page gets switches and sub pages. The user (11.12.):
//   "edit the mods new extra setting menu in the native menu and add toggles for random qte's,
//    each of the new weapon alt fire's including theblaser mines which should be greyd out and
//    unselectable, a submenu for toggling the games weapon/suit dlc,"
//   "add a submenu for each curses and buffs to individualy set the likelyhood in campaign from
//    100% to 0% in incraments of 5"
//   "add a new submenu to story called settings where the randomizer can be customised the first
//    option should be seed which when when pressing X on it randomizes it and selecting it alows
//    typing of a seed"
//
// The Extra page is still the Controls screen (PC07, extra_tab.inc). It now always holds
// kExtraSlots of United's rows (added after the game's 8, moved to the front); a page fills the
// first n of them and the list is cut to n. Every page has more than 8 rows, so the viewport
// (native_menu.inc, WindowFor) is always on and scrolls them, and slot 7's value is folded into
// its label as on the other pages. Each slot has its own action and text getter
// (ChangeSlot<slot>, DisplaySlot<slot>) that look the slot up on the page shown now.
// 0.1.3.463: the Extra page's Button Icons row; 0.1.3.473 (the user, 16.12.: "the controller ui
// option shoild be moved and merged with the option in controls"): it moved into the Controls
// page's UI Button Prompts row (options.inc, kDevices).
//  - Main: the three Controls rows as before, Random QTEs ([Gameplay] GrabPrompt), the two alt
//    fires ([Loadout] RivetShotgun, DetonatorProximityMines), Line Gun Laser Mines ([Loadout]
//    LineGunMineLasers shown as "On (locked)": nothing changes it here and the cursor steps over
//    it; the game's list has no greyed look this side can draw), then the sub pages.
//  - Weapon / Suit DLC: first DLC Suits Share Engineer Stats ([Suits] DlcLikeEngineering, live),
//    then the 14 DLC and bonus suits (coop_suit_stats::kDlc), [DLC] <name>=0/1 in
//    DS2United.ini. Off keeps the suit out of the survival RIG store and off the bots
//    (DlcSuitAllowed). The campaign's own store and the DLC weapons are not reached yet, but
//    0.1.3.391 writes the suit's pack in MarkerPatch.ini too (SyncMarkerPatchPack), which the
//    campaign store follows from the next game start.
//    Its last row opens MarkerPatch DLC and Bonus Items: every [DLC] switch of MarkerPatch.ini
//    (the three packs, Severed, Hacker, Zealot, Rivet Gun, Ignition rooms, original Plasma
//    Cutter), written to MarkerPatch.ini, used from the next game start (0.1.3.391).
//  - Line Gun Mine Settings (0.1.3.391): [Loadout] LineGunDurationLife, LineGunMineLifeHalf (0.1.3.467), LineGunMineLifeFull,
//    LineGunField, LineGunFieldHeight in DS2United.ini, used at once (DurationLife needs a restart
//    when it was off at start).
//  - MarkerPatch Settings (0.1.3.391): MarkerPatch.ini [General] AchievementSupport, SkipIntro,
//    SkipHackingMinigame, IncreasedEntityPersistence (+Bodies 0-35, Limbs 0-120) and
//    IncreasedDecalPersistence, used from the next game start.
//  - Bots ("add a bot submenu"): the co-op bot's player-facing [Bot] keys in DS2United.ini, on two
//    pages (Bots, then More Bot Settings). 0.1.3.389: the plain ones count at once, Enabled,
//    Count and the shop and kinesis features at the next loading screen or the menu (bot::ReloadSettings);
//    a feature that was off when the game started still waits for a restart. Keys, offsets,
//    timings and poses stay in the file.
//  - Campaign Curses / Campaign Buffs: one row per curse or buff that the campaign uses, 0 to
//    100 % in steps of 5, saved to DS2Survival.ini as [Curses] / [Buffs] CampaignChance<key>.
//  - Randomizer Settings: Seed first, then the main randomizer switches and six more pages,
//    saved to the randomizer's file ([DS2Randomizer] etc. in DS2Randomizer.ini or the merged
//    DS2United.ini). 0.1.3.389: the randomizer reads them again at the next loading screen or the
//    menu (DS2Randomizer_ReloadSettings); Twitchers, ExtraSpawns, the schematic and bench
//    switches and the bench seed are still read when the game starts.
//     - Necromorphs (the user, 11.12.: "another submenu for Necromorphs where the spawn chance of
//       each necro can be set"): [Weights] <family>, how often a kind is picked as a replacement,
//       shown in percent of normal (100 = normal, 0 = never, up to 1000).
//     - Replacement Chance ("individual necros can have there rando chance set between 100% and
//       0%"): [SourceChance] <family>, the percent of that family's spawns that are replaced, 0 to
//       100 in steps of 5; left from 0% gives "Default" (-1: the family uses Replace Chance).
//       [Sources] then scales it (the next page).
//     - Source Chance ("add source chance aswell"): [Sources] <family>, 0 to 100 in steps of 5, in
//       percent of the family's chance (100 = as it is, 0 = never replaced). The 15 necromorph
//       families; the file's other sources (bosses, tentacles, tripods, ...) have no row.
//     - Schematics and Bench ("a scematic and bench submenu with all of its settings"): every
//       [SchematicRandomizer] and [BenchRandomizer] key: the switches, and each part's own Seed
//       ("Main seed" = no line, the main seed).
//     - Multiplier ("first a toggle called multplication ... the second for weather the multipled
//       enemys are randomized and the rest are for how many of each enemy spawn"):
//       [DS2Randomizer] MoreEnemies, MoreEnemiesMixKinds, ExtraSpawns ("add hand placed extra
//       spawns": the Spawner Editor's DS2ExtraSpawns.tsv rows), then [MoreEnemies] Default and one total
//       per kind (1 to 8; swarmer spawn points are never multiplied, so they get no row).
//     - Behaviour ("a behaviour sub menu for the pregnant brood and infector ignore setting"):
//       [DS2Randomizer] PregnantBrood*, SeveredPregnantChance and [Gameplay] InfectorIgnoresPlayer
//       (read by the randomizer half from this same file, observer.cpp).
//    The user: "all the settings i have described already exist i just want to have the config
//    ingame": these rows write the same keys the configurator does.
// 0.1.3.399 (the user's menu layout, 12.12.): Main holds Gameplay and the other sub pages (and the
// three Controls rows while the Controls movie is not the v4 one); Gameplay holds Random QTEs,
// the two alt fires and the locked Line Gun Laser Mines. 0.1.3.472 (the user, 16.12.: "move the
// marker patch submenu option to the extra page bellow bots"): the Marker Patch row (the
// MarkerPatch Settings page) sits on Main below Bots. The Line Gun Mine Settings row is gone. Every page is filled with blank rows to whole
// windows, and the header reads "///extra 1/2", "////gameplay" (UpdateExtraTitle).
// A Link row and the Back row (the last row of every sub page) open their page with Enter / A
// (ExtraTick). 0.1.3.471 (the user, 16.12.: "the new submenus accessed with A and exited with B
// not dpad right and left"): dpad / arrow left and right no longer open or leave a page, and the
// pad's B button, the B key or Escape on any sub page goes back to its parent from any row.
// 0.1.3.475: the game's own accept / cancel events count too and no longer close the menu from a
// sub page (the guards in extra_tab.inc, page_press.h). B on the Main page still closes it.
// Seed: left / right step it by one; X (pad) or the X key draws a random one; Enter / A starts
// typing (number keys, Backspace), Enter / A again or leaving the row saves it. While typing,
// left / right do nothing (0.1.3.388: they threw the typed digits away).
// Greppable: "native settings: Extra:".

// 0.1.3.399: 24 slots, so every page fills whole windows of 8 (or 11 with the v4 Controls movie)
// with blank rows after its last one (FillItems).
constexpr int kExtraSlots = 24;
enum class Page : int { Main, Dlc, Curses, Buffs, Randomizer, Necromorphs, Multiplier, Behaviour, ReplaceChance, SourceScale, Schematics, Bots, BotsMore, MarkerDlc, LineGun, MarkerGeneral, Gameplay, Servers, Count };
enum class Kind : uint8_t { Setting, Locked, Link, Back, Dlc, Curse, Buff, RandomSwitch, RandomPercent, Seed, Weight, Count, Behaviour, SuitStats, SourceChance, SourceScale, PartSwitch, PartSeed, Bot, MarkerDlc, LineGun, Blank,
                         GameRefresh, Game, GameNone, GameMore, GameCode };   // 0.1.3.407: the Online Games page
struct Item {
    Kind kind;
    int arg;
    const char* label;
};

Page extraPage = Page::Main;
Item items[kExtraSlots]{};
int itemCount = 0;
uintptr_t extraScreen = 0;     // the Controls screen built as the Extra page, 0 when it is not
DWORD pageOpenedAt = 0;
DWORD wentUpAt = 0;            // 0.1.3.475: when B or a Back row last went up a page
char slotText[kExtraSlots][coop_browser_menu::kValueSize]{};   // 0.1.3.408: 64 cut the longest game rows
volatile LONG pageOpens = 0, dlcChanges = 0, chanceChanges = 0, randomizerChanges = 0, seedRolls = 0;
std::string survivalPath, randomizerPath;

// --- Weapon / Suit DLC -----------------------------------------------------------------------
bool dlcOn[coop_suit_stats::kDlcCount];
bool laserMinesOn = true;   // [Loadout] LineGunMineLasers, shown on the locked row
char dlcKeys[coop_suit_stats::kDlcCount][32]{};
const char* DlcKey(int i) {
    if (!dlcKeys[i][0]) {   // the name without spaces: "Arctic Security Suit" -> ArcticSecuritySuit
        size_t n = 0;
        for (const char* p = coop_suit_stats::kDlc[i].name; *p && n + 1 < sizeof(dlcKeys[i]); ++p)
            if (*p != ' ') dlcKeys[i][n++] = *p;
        dlcKeys[i][n] = 0;
    }
    return dlcKeys[i];
}
void ReadDlc() {
    for (int i = 0; i < coop_suit_stats::kDlcCount; ++i)
        dlcOn[i] = GetPrivateProfileIntA("DLC", DlcKey(i), 1, unitedPath.c_str()) != 0;
    laserMinesOn = GetPrivateProfileIntA("Loadout", "LineGunMineLasers", 1, unitedPath.c_str()) != 0;
}
// The survival RIG store (runtime_coop_shop.inc, BuildSuits) and the bots' suits (runtime_coop_bot.inc,
// OwnedSuits) ask this. Not a DLC suit: always allowed.
bool DlcSuitAllowed(const uint32_t* uniform) {
    const int i = coop_suit_stats::DlcIndex(uniform);
    return i < 0 || dlcOn[i];
}

// 0.1.3.391: MarkerPatch.ini (in the game folder, next to the MarkerPatch dinput8.dll) shows or hides
// whole DLC packs in the shop ([DLC] EnableHazardPack ...). A DLC suit switched on here switches its
// pack on there; switched off, the pack goes off once none of its suits is on. Its weapons go with
// it. Arctic Security, Riot Security and Soldier have no pack in MarkerPatch.ini. Only an existing
// MarkerPatch.ini is written (WritePrivateProfileString keeps its comments and other lines), and
// MarkerPatch reads it when the game starts: the shop shows the change from the next start.
struct MarkerPack { const char* key; const char* suits[3]; };
constexpr MarkerPack kMarkerPacks[] = {
    {"EnableHazardPack", {"Hazard Suit", "Triage Suit", "Shockpoint Suit"}},
    {"EnableMartialLawPack", {"EarthGov Security Suit", "Bloody Vintage Suit", nullptr}},
    {"EnableSupernovaPack", {"Forged Engineering Suit", "Heavy Duty Vintage Suit", "Agility Advanced Suit"}},
    {"EnableSeveredDLC", {"Patrol Suit", nullptr, nullptr}},
    {"EnableHackerDLC", {"Hacker Suit", nullptr, nullptr}},
    {"EnableZealotDLC", {"Zealot Suit", nullptr, nullptr}},
};
// 0.1.3.391: every [DLC] switch MarkerPatch.ini has (MultiplayerSuit stays off in the United
// edition, so it is not offered), on their own page under Weapon / Suit DLC. Each row writes the
// file at once; MarkerPatch reads it at the next game start.
// The [General] ones after them are on their own page, MarkerPatch Settings, under the Extra page.
// DS2PCVR keeps AchievementSupport off (MarkerPatch-United's ReadConfig), so with DS2PCVR in the
// game folder that row shows it and does not write. step 0 = on/off; else a number from lo to hi
// (MarkerPatch's own clamps).
struct MarkerKey { const char* section; const char* key; const char* label; int fallback, lo, hi, step; };
constexpr MarkerKey kMarkerKeys[] = {
    {"DLC", "EnableHazardPack", "Hazard Pack", 0, 0, 1, 0},
    {"DLC", "EnableMartialLawPack", "Martial Law Pack", 0, 0, 1, 0},
    {"DLC", "EnableSupernovaPack", "Supernova Pack", 0, 0, 1, 0},
    {"DLC", "EnableSeveredDLC", "Severed Pack", 0, 0, 1, 0},
    {"DLC", "EnableHackerDLC", "Hacker Suit and Contact Beam", 0, 0, 1, 0},
    {"DLC", "EnableZealotDLC", "Zealot Suit and Force Gun", 0, 0, 1, 0},
    {"DLC", "EnableRivetGunDLC", "Rivet Gun", 0, 0, 1, 0},
    {"DLC", "EnableIgnitionRooms", "Ignition Conduit Rooms", 0, 0, 1, 0},
    {"DLC", "EnableOriginalPlasmaCutter", "Original Plasma Cutter", 0, 0, 1, 0},
    {"General", "AchievementSupport", "Achievements (MarkerPatch)", 1, 0, 1, 0},
    {"General", "SkipIntro", "Skip Intro Video", 1, 0, 1, 0},
    {"General", "SkipHackingMinigame", "Skip Hacking Minigame", 0, 0, 1, 0},
    {"General", "IncreasedEntityPersistence", "More Bodies Stay", 1, 0, 1, 0},
    {"General", "IncreasedEntityPersistenceBodies", "Bodies Kept", 25, 0, 35, 1},
    {"General", "IncreasedEntityPersistenceLimbs", "Limbs Kept", 96, 0, 120, 4},
    {"General", "IncreasedDecalPersistence", "More Decals Stay", 1, 0, 1, 0},
};
constexpr int kMarkerDlcRows = 9;          // kMarkerKeys[0..8]: the MarkerPatch DLC page
constexpr int kMarkerAchievements = 9;     // the row DS2PCVR keeps off
constexpr int kMarkerKeyCount = static_cast<int>(sizeof(kMarkerKeys) / sizeof(kMarkerKeys[0]));
int markerOn[kMarkerKeyCount]{};   // the value in MarkerPatch.ini (0/1 for a switch)
bool markerFound = false;   // the game folder has a MarkerPatch.ini (read on opening the page)
bool markerVr = false;      // DS2PCVR in the game folder: AchievementSupport stays off
volatile LONG markerChanges = 0;

// 0.1.3.391: the Line Gun mines' 0.1.3.390 settings ([Loadout] in DS2United.ini) on a page of their
// own under the Extra page. Saved at once and read again by buffs::lineLasers::ReloadMineSettings.
// LineGunFieldHeight is kept in tenths of a metre here.
struct LineGunOption { const char* label; const char* key; unsigned fallback, lo, hi, step; int kind; };   // kind 0 on/off, 1 seconds, 2 tenths of a metre
constexpr LineGunOption kLineGunOptions[] = {
    {"Duration Nodes Extend Mines", "LineGunDurationLife", 1, 0, 1, 0, 0},
    {"Mine Life Half Upgraded", "LineGunMineLifeHalf", 8, 5, 120, 1, 1},   // 0.1.3.467 ("make it 5 8 12"), steps of 1 s
    {"Mine Life Fully Upgraded", "LineGunMineLifeFull", 12, 5, 120, 1, 1},
    {"3+ Mines Make a Field", "LineGunField", 1, 0, 1, 0, 0},
    {"Damage Wall Height", "LineGunFieldHeight", 15, 0, 50, 5, 2},
};
constexpr int kLineGunCount = static_cast<int>(sizeof(kLineGunOptions) / sizeof(kLineGunOptions[0]));
unsigned lineGunValues[kLineGunCount]{};
bool lineGunRestart = false;   // LineGunDurationLife on, but its fuse patch is not in (off at start)
void ReadLineGun() {
    for (int i = 0; i < kLineGunCount; ++i) {
        const auto& o = kLineGunOptions[i];
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", o.key, "", text, sizeof(text), unitedPath.c_str());
        double v = text[0] ? std::atof(text) : (o.kind == 2 ? o.fallback / 10.0 : o.fallback);
        if (!std::isfinite(v)) v = o.kind == 2 ? o.fallback / 10.0 : o.fallback;
        if (o.kind == 2) v *= 10.0;
        long n = std::lround(v);
        if (o.kind == 0) n = n != 0;
        lineGunValues[i] = static_cast<unsigned>(std::clamp<long>(n, o.lo, o.hi));
    }
}
int DlcByName(const char* name) {
    for (int i = 0; i < coop_suit_stats::kDlcCount; ++i)
        if (std::strcmp(coop_suit_stats::kDlc[i].name, name) == 0) return i;
    return -1;
}
std::string MarkerPatchPath() {
    char exe[MAX_PATH]{};
    const DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    std::string path(exe, n);
    const size_t slash = path.find_last_of("\\/");
    path = (slash == std::string::npos ? std::string() : path.substr(0, slash + 1)) + "MarkerPatch.ini";
    return GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES ? std::string() : path;
}
void SyncMarkerPatchPack(int suit) {
    for (const MarkerPack& pack : kMarkerPacks) {
        bool member = false, anyOn = false;
        for (const char* name : pack.suits) {
            if (!name) continue;
            const int i = DlcByName(name);
            if (i < 0) continue;
            member = member || i == suit;
            anyOn = anyOn || dlcOn[i];
        }
        if (!member) continue;
        if (!dlcOn[suit] && anyOn) return;   // switched off, another suit of the pack still on: the pack stays as it is
        const std::string path = MarkerPatchPath();
        if (path.empty()) {
            gate::Event("native settings: Extra: no MarkerPatch.ini in the game folder; [DLC] %s left alone", pack.key);
            return;
        }
        const bool was = GetPrivateProfileIntA("DLC", pack.key, 0, path.c_str()) != 0;
        if (was == anyOn) return;
        if (!WritePrivateProfileStringA("DLC", pack.key, anyOn ? "1" : "0", path.c_str())) {
            gate::Event("native settings: Extra: failed to save MarkerPatch.ini [DLC] %s (Win32 error %lu)", pack.key, GetLastError());
            return;
        }
        for (int k = 0; k < kMarkerKeyCount; ++k)
            if (std::strcmp(kMarkerKeys[k].section, "DLC") == 0 && std::strcmp(kMarkerKeys[k].key, pack.key) == 0) markerOn[k] = anyOn;
        gate::Event("native settings: Extra: MarkerPatch.ini [DLC] %s=%d (the shop shows it from the next game start)", pack.key, anyOn ? 1 : 0);
        return;
    }
}
void ReadMarkerPatch() {
    const std::string path = MarkerPatchPath();
    markerFound = !path.empty();
    markerVr = ds2_vr::Detect() == ds2_vr::Detection::DS2PCVR;
    for (int i = 0; i < kMarkerKeyCount; ++i)
    {
        const MarkerKey& k = kMarkerKeys[i];
        const int v = markerFound ? static_cast<int>(GetPrivateProfileIntA(k.section, k.key, k.fallback, path.c_str())) : k.fallback;
        markerOn[i] = k.step == 0 ? (v != 0 ? 1 : 0) : std::clamp(v, k.lo, k.hi);
    }
}
void ToggleMarkerPatch(int i, bool left) {
    const MarkerKey& k = kMarkerKeys[i];
    if (i == kMarkerAchievements && markerVr) {
        gate::Event("native settings: Extra: MarkerPatch.ini [General] AchievementSupport not changed: DS2PCVR keeps it off");
        return;
    }
    const std::string path = MarkerPatchPath();
    if (path.empty()) {
        markerFound = false;
        gate::Event("native settings: Extra: no MarkerPatch.ini in the game folder; [%s] %s not saved", k.section, k.key);
        return;
    }
    const int now = static_cast<int>(GetPrivateProfileIntA(k.section, k.key, k.fallback, path.c_str()));
    int next;
    if (k.step == 0) next = now == 0 ? 1 : 0;
    else next = std::clamp(std::clamp(now, k.lo, k.hi) + (left ? -k.step : k.step), k.lo, k.hi);
    if (k.step && next == now) return;
    char text[16];
    std::snprintf(text, sizeof(text), "%d", next);
    if (!WritePrivateProfileStringA(k.section, k.key, text, path.c_str())) {
        gate::Event("native settings: Extra: failed to save MarkerPatch.ini [%s] %s (Win32 error %lu)", k.section, k.key, GetLastError());
        return;
    }
    markerOn[i] = next;
    InterlockedIncrement(&markerChanges);
    gate::Event("native settings: Extra: MarkerPatch.ini [%s] %s=%d (the game uses it from the next start)", k.section, k.key, next);
}

// --- Campaign curses and buffs ---------------------------------------------------------------
constexpr const char* kCurseLabels[14] = {"", "Frail", "Thick Skin", "Drought", "Poverty", "Stasis Jam", "Horde", "Phantom",
                                          "Twitchy", "Play Time", "Pop", "Hunted", "Miasma", "Regeneration"};
constexpr const char* kBuffKeys[survival_buffs::kBuffCount] = {"EndlessMag", "SuperStasis", "DoublePoints", "Invulnerable", "Berserk", "HandCannon",
                                                               "SuperKinesis", "PowerNodeWeight", "Chaos", "SeeNoEvil", "Repellant", "StasisCoat"};
constexpr const char* kBuffLabels[survival_buffs::kBuffCount] = {"Endless Mag", "Super Stasis", "Double Points", "Invulnerable", "Berserk", "Hand Cannon",
                                                                 "Super Kinesis", "Power Node", "Chaos", "See No Evil", "Repellant", "Stasis Coating"};
// survival_buffs::Config's weights: the INI's fallbacks
constexpr unsigned kBuffWeights[survival_buffs::kBuffCount] = {2, 2, 3, 0, 2, 2, 2, 0, 2, 2, 2, 2};
unsigned curseChance[14]{}, curseWeight[14]{}, buffChance[survival_buffs::kBuffCount]{}, buffWeight[survival_buffs::kBuffCount]{};

unsigned Step5(unsigned v) { return v > 100 ? 100 : v / 5 * 5; }
void ReadChances() {
    const char* f = survivalPath.c_str();
    char key[48];
    for (int c = 1; c < 14; ++c) {
        std::snprintf(key, sizeof(key), "CampaignChance%s", escalation::campaigncurse::kKeys[c]);
        curseChance[c] = Step5(GetPrivateProfileIntA("Curses", key, 100, f));
        curseWeight[c] = GetPrivateProfileIntA("Curses", escalation::campaigncurse::kKeys[c], c == survival_curses::kMiasma ? 0 : 1, f);
    }
    for (unsigned b = 0; b < survival_buffs::kBuffCount; ++b) {
        std::snprintf(key, sizeof(key), "CampaignChance%s", kBuffKeys[b]);
        buffChance[b] = Step5(GetPrivateProfileIntA("Buffs", key, 100, f));
        buffWeight[b] = GetPrivateProfileIntA("Buffs", kBuffKeys[b], kBuffWeights[b], f);
    }
}

// --- Randomizer ------------------------------------------------------------------------------
struct RandomizerOption {
    const char* label;
    const char* key;
    int fallback;   // as the randomizer reads it (runtime_selection.inc, runtime_more_enemies.inc)
};
// Index 0 is the seed, the rest switches (On/Off) or percentages (kPercent).
constexpr RandomizerOption kRandomizer[] = {
    {"Seed", "Seed", 1},
    {"Randomizer", "Enabled", 0},
    {"Replace Chance", "Chance", 100},
    {"Cross Family", "CrossFamily", 0},
    {"Twitchers", "Twitchers", 1},
    {"Twitcher Chance", "TwitcherChance", 15},
    // the Multiplier page's first two rows
    {"Multiplication", "MoreEnemies", 0},
    {"Randomize Copies", "MoreEnemiesMixKinds", 0},
    // and its third: the extra enemies placed with the Spawner Editor (plugins\DS2ExtraSpawns.tsv);
    // runtime_more_enemies.inc reads it with 1 as the fallback
    {"Hand-Placed Extra Spawns", "ExtraSpawns", 1},
};
constexpr int kRandomizerPageRows = 6, kMultiplication = 6, kRandomizeCopies = 7, kExtraSpawns = 8;
constexpr int kRandomizerCount = static_cast<int>(std::size(kRandomizer));
bool RandomizerPercent(int i) { return i == 2 || i == 5; }
unsigned randomizerValues[kRandomizerCount]{};
constexpr unsigned kSeedMax = 999999999u;   // nine digits: what GetPrivateProfileInt gives back whole
bool seedTyping = false;
char seedTyped[12]{};

void ReadRandomizer() {
    for (int i = 0; i < kRandomizerCount; ++i) {
        const UINT v = GetPrivateProfileIntA("DS2Randomizer", kRandomizer[i].key, kRandomizer[i].fallback, randomizerPath.c_str());
        randomizerValues[i] = i == 0 ? (v > kSeedMax ? v % (kSeedMax + 1) : v) : RandomizerPercent(i) ? Step5(v) : (v ? 1u : 0u);
    }
}
bool WriteRandomizer(int i, unsigned v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%u", v);
    if (!WritePrivateProfileStringA("DS2Randomizer", kRandomizer[i].key, text, randomizerPath.c_str())) {
        gate::Event("native settings: Extra: failed to save [DS2Randomizer] %s (Win32 error %lu)", kRandomizer[i].key, GetLastError());
        return false;
    }
    randomizerValues[i] = v;
    InterlockedIncrement(&randomizerChanges);
    gate::Event("native settings: Extra: [DS2Randomizer] %s=%u in %s (read again at the next loading screen or the menu)", kRandomizer[i].key, v, randomizerPath.c_str());
    return true;
}
// Necromorphs: [Weights] (runtime_selection.inc: 0 to 1000, 100 when missing). The configurator's kinds
// and names (tools/RandomizerConfig/Schema.cs, WeightFamilies, FamilyLabel).
struct Family { const char* key; const char* label; };
constexpr Family kWeightFamilies[] = {
    {"Zombie", "Slasher"}, {"Exploder", "Exploder"}, {"Leaper", "Leaper"}, {"Lurker", "Lurker"}, {"PackEnemy", "Pack"},
    {"Pregnant", "Pregnant"}, {"Puker", "Puker"}, {"TubeBeetle", "Crawler"}, {"Infector", "Infector"}, {"Stalker", "Stalker"},
    {"SwarmEnemy", "Swarmer"}, {"Brute", "Brute"}, {"DividerCore", "Divider"}, {"DividerPart", "Divider Part"}, {"Hunter", "Ubermorph"},
};
constexpr int kWeightCount = static_cast<int>(std::size(kWeightFamilies));
constexpr unsigned kWeightMax = 1000;
unsigned weightValues[kWeightCount]{};
// Replacement Chance: [SourceChance] (runtime_selection.inc: -1 to 100 per family, -1 or no line =
// the page's Replace Chance). The same 15 families as [Weights]. -1 shows as "Default".
int sourceChanceValues[kWeightCount]{};
// Source Chance: [Sources] (runtime_selection.inc: 0 to 100 per family, 100 when missing), how likely
// a family's spawns are to be replaced in percent of its chance. The 15 necromorph families only: the
// bosses, tentacles, tripods and the rest stay in the file (more than one page could hold).
unsigned sourceScaleValues[kWeightCount]{};
// Schematics and Bench: every [SchematicRandomizer] and [BenchRandomizer] setting (runtime_schematics.inc,
// runtime_bench.inc, read at the game start from the randomizer's file), with the readers' fallbacks.
struct PartSwitch { const char* label; const char* section; const char* key; unsigned fallback; };
constexpr PartSwitch kPartSwitches[] = {
    {"Schematic Randomizer", "SchematicRandomizer", "Enabled", 0},
    {"Store Follows Schematics", "SchematicRandomizer", "StoreFollowsSchematics", 1},
    {"First Pickup Is a Weapon", "SchematicRandomizer", "FirstIsWeapon", 1},
    {"Second Pickup Is a Suit", "SchematicRandomizer", "SecondIsSuit", 1},
    {"Bench Stat Shuffle", "BenchRandomizer", "StatShuffle", 0},
    {"Bench Node Shuffle", "BenchRandomizer", "NodeShuffle", 0},
    {"Bench Protect Start Points", "BenchRandomizer", "ProtectStartPoints", 1},
};
constexpr int kPartSwitchCount = static_cast<int>(std::size(kPartSwitches));
unsigned partSwitchValues[kPartSwitchCount]{};
// Bots: the co-op bot's [Bot] keys in DS2United.ini (runtime_coop_bot.inc reads them at start and
// again when the file is saved, bot::ReloadSettings), with the readers' fallbacks and ranges. The tuning that only makes sense
// in the file (offsets, keys, timings, poses) stays there. Two pages: kBotFirstPage rows, then the rest.
struct BotOption { const char* label; const char* key; unsigned fallback, lo, hi, step; bool percent; };
constexpr BotOption kBotOptions[] = {
    {"Bots", "Enabled", 0, 0, 1, 0, false},
    {"Bot Count", "Count", 1, 1, 3, 1, false},
    {"Own Suits", "Suit", 0, 0, 1, 0, false},
    {"Infinite Ammo", "InfiniteAmmo", 0, 0, 1, 0, false},
    {"Kinesis", "Kinesis", 0, 0, 1, 0, false},
    {"Bots Can Die", "Mortal", 0, 0, 1, 0, false},
    {"Use the Bench", "Bench", 0, 0, 1, 0, false},
    {"Use the Store", "Store", 0, 0, 1, 0, false},
    {"Walk to Kiosks", "UseKiosks", 0, 0, 1, 0, false},
    {"Buy Guns", "BuyGuns", 0, 0, 1, 0, false},
    {"Own Guns Only", "OwnGunsOnly", 1, 0, 1, 0, false},
    {"Credit Share", "CreditShare", 0, 0, 200, 5, true},
    {"Heal Below", "HealBelowPercent", 60, 10, 95, 5, true},
    {"Rescue the Leader", "RescueLeader", 1, 0, 1, 0, false},
    {"Share Air", "ShareAir", 0, 0, 1, 0, false},
    {"No Bot Friendly Fire", "NoBotFriendlyFire", 1, 0, 1, 0, false},
    {"No Damage to Humans", "NoDamageToHumans", 1, 0, 1, 0, false},
    {"Auto Teleport", "AutoTeleport", 0, 0, 1, 0, false},
    // the second page
    {"Loot Containers", "LootContainers", 1, 0, 1, 0, false},
    {"Shoot Crates", "CrateShootPercent", 50, 0, 100, 5, true},
    {"Keep Corpse Loot", "KeepCorpseLoot", 0, 0, 1, 0, false},
    {"Stomp Corpses", "StompCorpses", 1, 0, 1, 0, false},
    {"Use Stasis Stations", "UseStasisStations", 1, 0, 1, 0, false},
    {"Stasis Big Enemies First", "StasisPriority", 1, 0, 1, 0, false},
    {"Human Aim", "HumanAim", 1, 0, 1, 0, false},
    {"Human Senses", "HumanSenses", 1, 0, 1, 0, false},
    {"Zero-G Flight", "ZeroGFlight", 0, 0, 1, 0, false},
    {"Hide in Scenes", "HideInScenes", 0, 0, 1, 0, false},
    {"Player Collision", "PlayerCollision", 1, 0, 1, 0, false},
    {"Bot Profiles", "Profiles", 0, 0, 1, 0, false},
    {"Antics", "AnticsEnabled", 1, 0, 1, 0, false},
    {"Progression", "Progression", 1, 0, 1, 0, false},
    {"Keep Bot Progress per Save", "PerSaveInventory", 1, 0, 1, 0, false},
};
constexpr int kBotCount = static_cast<int>(std::size(kBotOptions)), kBotFirstPage = 18;
unsigned botValues[kBotCount]{};
void ReadBots() {
    for (int i = 0; i < kBotCount; ++i) {
        const auto& o = kBotOptions[i];
        const unsigned v = std::clamp<unsigned>(GetPrivateProfileIntA("Bot", o.key, o.fallback, unitedPath.c_str()), o.lo, o.hi);
        botValues[i] = o.step == 0 ? (v ? 1u : 0u) : v;
    }
}
// Their own seeds: no Seed line = the main [DS2Randomizer] Seed (shown as "Main seed", -1 here).
// Right from Main starts an own seed at the main one; left from 0 goes back to Main (the line is
// removed); X rolls an own seed; Enter / A goes back to Main.
const char* const kPartSeedSections[] = {"SchematicRandomizer", "BenchRandomizer"};
long long partSeedValues[2]{-1, -1};
// Multiplier: [MoreEnemies] Default (1 when missing) and the ordinary kinds (their own line, else
// Default; runtime_more_enemies.inc), 1 to 8 (kMoreEnemiesMaxPerTrigger). Swarmers: never multiplied.
constexpr Family kCountFamilies[] = {
    {"Default", "Default (other kinds)"}, {"Zombie", "Slasher"}, {"PackEnemy", "Pack"}, {"TubeBeetle", "Crawler"}, {"Leaper", "Leaper"},
    {"Lurker", "Lurker"}, {"Puker", "Puker"}, {"Exploder", "Exploder"}, {"Pregnant", "Pregnant"}, {"Infector", "Infector"},
    {"Stalker", "Stalker"}, {"Brute", "Brute"},
};
constexpr int kCountCount = static_cast<int>(std::size(kCountFamilies));
constexpr unsigned kCountMax = 8;
unsigned countValues[kCountCount]{};
// Behaviour: the ranges and fallbacks the readers use (runtime_pregnant_brood.inc, runtime_selection.inc,
// runtime_infector_behavior.inc). step 0 = a switch (On/Off).
struct BehaviourOption { const char* label; const char* section; const char* key; unsigned fallback, lo, hi, step; bool percent; };
constexpr BehaviourOption kBehaviour[] = {
    {"Pregnant Brood Chance", "DS2Randomizer", "PregnantBroodChance", 25, 0, 100, 5, true},
    {"Brood Lurker Share", "DS2Randomizer", "PregnantBroodLurkerShare", 40, 0, 100, 5, true},
    {"Brood Crawler Share", "DS2Randomizer", "PregnantBroodCrawlerShare", 30, 0, 100, 5, true},
    {"Brood Lurkers (most)", "DS2Randomizer", "PregnantBroodLurkers", 2, 1, 6, 1, false},
    {"Brood Crawlers (most)", "DS2Randomizer", "PregnantBroodCrawlers", 3, 1, 8, 1, false},
    {"Brood Pack (most)", "DS2Randomizer", "PregnantBroodPack", 4, 1, 8, 1, false},
    {"Severed Pregnant Chance", "DS2Randomizer", "SeveredPregnantChance", 15, 0, 100, 5, true},
    {"Infectors Ignore Player", "Gameplay", "InfectorIgnoresPlayer", 0, 0, 1, 0, false},
};
constexpr int kBehaviourCount = static_cast<int>(std::size(kBehaviour));
unsigned behaviourValues[kBehaviourCount]{};
void ReadEnemies() {
    const char* f = randomizerPath.c_str();
    for (int i = 0; i < kWeightCount; ++i) weightValues[i] = std::min<unsigned>(GetPrivateProfileIntA("Weights", kWeightFamilies[i].key, 100, f), kWeightMax);
    for (int i = 0; i < kWeightCount; ++i)
        sourceChanceValues[i] = std::clamp(static_cast<int>(GetPrivateProfileIntA("SourceChance", kWeightFamilies[i].key, -1, f)), -1, 100);
    for (int i = 0; i < kWeightCount; ++i) sourceScaleValues[i] = std::min<unsigned>(GetPrivateProfileIntA("Sources", kWeightFamilies[i].key, 100, f), 100);
    for (int i = 0; i < kPartSwitchCount; ++i)
        partSwitchValues[i] = GetPrivateProfileIntA(kPartSwitches[i].section, kPartSwitches[i].key, kPartSwitches[i].fallback, f) ? 1u : 0u;
    for (int i = 0; i < 2; ++i) {
        char text[32]{};
        GetPrivateProfileStringA(kPartSeedSections[i], "Seed", "", text, sizeof(text), f);
        partSeedValues[i] = text[0] ? static_cast<long long>(std::strtoul(text, nullptr, 10) % (kSeedMax + 1ull)) : -1;
    }
    countValues[0] = std::clamp<unsigned>(GetPrivateProfileIntA("MoreEnemies", "Default", 1, f), 1, kCountMax);
    for (int i = 1; i < kCountCount; ++i)
        countValues[i] = std::clamp<unsigned>(GetPrivateProfileIntA("MoreEnemies", kCountFamilies[i].key, countValues[0], f), 1, kCountMax);
    for (int i = 0; i < kBehaviourCount; ++i) {
        const auto& o = kBehaviour[i];
        const unsigned v = std::clamp<unsigned>(GetPrivateProfileIntA(o.section, o.key, o.fallback, f), o.lo, o.hi);
        behaviourValues[i] = o.step == 0 ? (v ? 1u : 0u) : v;
    }
}
bool WriteEnemyValue(const char* section, const char* key, unsigned v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%u", v);
    if (!WritePrivateProfileStringA(section, key, text, randomizerPath.c_str())) {
        gate::Event("native settings: Extra: failed to save [%s] %s (Win32 error %lu)", section, key, GetLastError());
        return false;
    }
    InterlockedIncrement(&randomizerChanges);
    gate::Event("native settings: Extra: [%s] %s=%u (read again at the next loading screen or the menu)", section, key, v);
    return true;
}

// -1 removes the section's Seed line (the reader then takes the main seed).
bool SetPartSeed(int i, long long seed, const char* why) {
    char text[16];
    if (seed >= 0) std::snprintf(text, sizeof(text), "%lld", seed);
    if (!WritePrivateProfileStringA(kPartSeedSections[i], "Seed", seed >= 0 ? text : nullptr, randomizerPath.c_str())) {
        gate::Event("native settings: Extra: failed to save [%s] Seed (Win32 error %lu)", kPartSeedSections[i], GetLastError());
        return false;
    }
    partSeedValues[i] = seed;
    InterlockedIncrement(&randomizerChanges);
    if (seed >= 0) gate::Event("native settings: Extra: [%s] Seed=%lld (%s; the schematic seed at the next loading screen, the bench seed at the next game start)", kPartSeedSections[i], seed, why);
    else gate::Event("native settings: Extra: [%s] Seed removed: the main seed (%s; the schematic seed at the next loading screen, the bench seed at the next game start)", kPartSeedSections[i], why);
    return true;
}

unsigned RandomSeed() {
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    uint32_t x = static_cast<uint32_t>(counter.QuadPart) ^ (GetTickCount() * 2654435761u) ^ static_cast<uint32_t>(randomizerValues[0] * 40503u);
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return 1u + x % kSeedMax;
}

// --- Online Games (0.1.3.407) ----------------------------------------------------------------
// The user (14.12.): "i want an in game server browser", "could the keyboard binding menu be used?",
// "can details like gametype, current players and difficulty be shown?". The server browser's list
// (runtime_coop_browser.inc) on a page of its own: Refresh first (its value: how the list stands, or
// how the last join went), one row per game (its name; "2/4 players, Survival, Zealot"), "N more
// games" when the list is longer than the page (the overlay panel shows them all), Join With
// Invite Code, Back. Enter / A on a game joins it (the main menu only, as the overlay's); X
// refreshes; the list is asked for when the page opens and every 15 s while it is shown. A game
// with a password and an invite code open the overlay panel for the typing.
// The key binding screen was not used: this mod never mapped it, and picking one of its rows
// starts rebinding a key. This list is the one the Extra pages already fill.
char gameLabels[kExtraSlots][coop_browser::kNameChars + 16]{};
char gameIds[kExtraSlots][17]{};   // the id of the game on each row shown (kept when the list comes again)
char gameMoreLabel[40] = "";
int gamesShown = 0, gamesListed = 0;
constexpr DWORD kGamesRefreshMs = 15000;
volatile LONG gamePageOpens = 0, gameJoins = 0, gameRebuilds = 0, busyPauses = 0, gameLost = 0;   // busyPauses: 0.1.3.408, gameLost: 0.1.3.411
bool busySeen = false;

// --- Pages -----------------------------------------------------------------------------------
void Add(Kind kind, int arg, const char* label) {
    if (itemCount < kExtraSlots) items[itemCount++] = Item{kind, arg, label};
}
// The rows of one window of the Extra page: the Controls movie's 8 clips, 11 with the v4 movie.
int ExtraWindowRows() { return kControlsRows + (gamemode::native::SettingsMenuExpanded() ? ControlsMovieExtra() : 0); }
void FillItems(Page page) {
    itemCount = 0;
    switch (page) {
    case Page::Main:
        // 0.1.3.399: with the v4 movie the three Controls rows are on Controls (native_menu.inc).
        if (!controlsRowsAdded) {
            Add(Kind::Setting, QuickTurn, kOptions[QuickTurn].label);
            Add(Kind::Setting, QuickTurnButton, kOptions[QuickTurnButton].label);
            Add(Kind::Setting, PromptDevice, kOptions[PromptDevice].label);
        }
        // 0.1.3.473: the Button Icons row is gone from here; the Controls page's UI Button Prompts
        // row is the one option now (Automatic / PC / Xbox / PS3, options.inc).
        Add(Kind::Link, static_cast<int>(Page::Gameplay), "Gameplay");   // 0.1.3.399
        Add(Kind::Link, static_cast<int>(Page::Dlc), "Weapon / Suit DLC");
        Add(Kind::Link, static_cast<int>(Page::Curses), "Campaign Curses");
        Add(Kind::Link, static_cast<int>(Page::Buffs), "Campaign Buffs");
        Add(Kind::Link, static_cast<int>(Page::Randomizer), "Randomizer Settings");
        Add(Kind::Link, static_cast<int>(Page::Bots), "Bots");
        Add(Kind::Link, static_cast<int>(Page::MarkerGeneral), "Marker Patch");   // 0.1.3.472: moved here from Gameplay (the user, 16.12.: "move the marker patch submenu option to the extra page bellow bots")
        Add(Kind::Link, static_cast<int>(Page::Servers), "Online Games");   // 0.1.3.407
        break;
    case Page::Servers: {   // 0.1.3.407
        Add(Kind::GameRefresh, 0, "Refresh (X)");
        gamesListed = browser::MenuAvailable() ? browser::MenuCount() : 0;
        gamesShown = coop_browser_menu::GamesShown(gamesListed, kExtraSlots);
        for (int i = 0; i < gamesShown; ++i) {
            const coop_browser::Server* sv = browser::MenuServer(i);
            if (!sv) { gamesShown = i; break; }
            coop_browser_menu::Label(*sv, gameLabels[i], sizeof(gameLabels[i]));
            std::snprintf(gameIds[i], sizeof(gameIds[i]), "%s", sv->id);
            Add(Kind::Game, i, gameLabels[i]);
        }
        if (!gamesListed) Add(Kind::GameNone, 0, browser::MenuAvailable() ? "No games listed right now" : "Server browser off ([Browser] Enabled)");
        if (gamesListed > gamesShown) {
            std::snprintf(gameMoreLabel, sizeof(gameMoreLabel), "%d more game%s", gamesListed - gamesShown, gamesListed - gamesShown == 1 ? "" : "s");
            Add(Kind::GameMore, 0, gameMoreLabel);
        }
        Add(Kind::GameCode, 0, "Join With Invite Code");
        Add(Kind::Back, static_cast<int>(Page::Servers), "Back");
        break;
    }
    case Page::Dlc:
        Add(Kind::SuitStats, 0, "DLC Suits Share Engineer Stats");
        for (int i = 0; i < coop_suit_stats::kDlcCount; ++i) Add(Kind::Dlc, i, coop_suit_stats::kDlc[i].name);
        Add(Kind::Link, static_cast<int>(Page::MarkerDlc), "MarkerPatch DLC and Bonuses");
        Add(Kind::Back, static_cast<int>(Page::Dlc), "Back");
        break;
    case Page::Gameplay:   // 0.1.3.399 (the user's layout, 12.12.: "////gameplay")
        Add(Kind::Setting, RandomQte, kOptions[RandomQte].label);
        Add(Kind::Setting, QteButtons, kOptions[QteButtons].label);   // 0.1.3.461: buttons in a row
        Add(Kind::Setting, RivetShotgun, kOptions[RivetShotgun].label);
        Add(Kind::Setting, DetonatorMines, kOptions[DetonatorMines].label);
        Add(Kind::Locked, 0, "Line Gun Laser Mines");   // "disabled in menu until finished"
        Add(Kind::Back, static_cast<int>(Page::Gameplay), "Back");   // 0.1.3.472: the Marker Patch row moved to Main, below Bots
        break;
    case Page::LineGun:   // 0.1.3.391: [Loadout] in DS2United.ini. 0.1.3.399: no row opens it any more
        // (the user, 12.12.: "line gun mine setting # get rid of this"); the keys stay in the file.
        ReadLineGun();
        for (int i = 0; i < kLineGunCount; ++i) Add(Kind::LineGun, i, kLineGunOptions[i].label);
        Add(Kind::Back, static_cast<int>(Page::LineGun), "Back (saved: used at once)");
        break;
    case Page::MarkerGeneral:   // 0.1.3.391: MarkerPatch.ini [General]
        ReadMarkerPatch();
        for (int i = kMarkerDlcRows; i < kMarkerKeyCount; ++i) Add(Kind::MarkerDlc, i, kMarkerKeys[i].label);
        Add(Kind::Back, static_cast<int>(Page::MarkerGeneral), "Back (applies at next start)");
        break;
    case Page::MarkerDlc:   // 0.1.3.391: MarkerPatch.ini [DLC], read again each time the page fills
        ReadMarkerPatch();
        for (int i = 0; i < kMarkerDlcRows; ++i) Add(Kind::MarkerDlc, i, kMarkerKeys[i].label);
        Add(Kind::Back, static_cast<int>(Page::MarkerDlc), "Back (applies at next start)");
        break;
    case Page::Curses:
        ReadChances();
        for (int c = 1; c < 14; ++c)
            if (escalation::campaigncurse::Fits(c)) Add(Kind::Curse, c, kCurseLabels[c]);
        Add(Kind::Back, static_cast<int>(Page::Curses), "Back");
        break;
    case Page::Buffs:
        ReadChances();
        for (unsigned b = 0; b < survival_buffs::kBuffCount; ++b)
            if (b != survival_buffs::kPowerNode - 1) Add(Kind::Buff, static_cast<int>(b), kBuffLabels[b]);   // the Power Node has its own roll
        Add(Kind::Back, static_cast<int>(Page::Buffs), "Back");
        break;
    case Page::Randomizer:
        ReadRandomizer();
        seedTyping = false;
        Add(Kind::Seed, 0, kRandomizer[0].label);
        for (int i = 1; i < kRandomizerPageRows; ++i) Add(RandomizerPercent(i) ? Kind::RandomPercent : Kind::RandomSwitch, i, kRandomizer[i].label);
        Add(Kind::Link, static_cast<int>(Page::Necromorphs), "Necromorphs");
        Add(Kind::Link, static_cast<int>(Page::ReplaceChance), "Replacement Chance");
        Add(Kind::Link, static_cast<int>(Page::SourceScale), "Source Chance");
        Add(Kind::Link, static_cast<int>(Page::Schematics), "Schematics and Bench");
        Add(Kind::Link, static_cast<int>(Page::Multiplier), "Multiplier");
        Add(Kind::Link, static_cast<int>(Page::Behaviour), "Behaviour");
        Add(Kind::Back, static_cast<int>(Page::Randomizer), "Back (applies at next load)");
        break;
    case Page::Necromorphs:
        ReadEnemies();
        for (int i = 0; i < kWeightCount; ++i) Add(Kind::Weight, i, kWeightFamilies[i].label);
        Add(Kind::Back, static_cast<int>(Page::Necromorphs), "Back (applies at next load)");
        break;
    case Page::ReplaceChance:
        ReadRandomizer();
        ReadEnemies();
        for (int i = 0; i < kWeightCount; ++i) Add(Kind::SourceChance, i, kWeightFamilies[i].label);
        Add(Kind::Back, static_cast<int>(Page::ReplaceChance), "Back (applies at next load)");
        break;
    case Page::SourceScale:
        ReadEnemies();
        for (int i = 0; i < kWeightCount; ++i) Add(Kind::SourceScale, i, kWeightFamilies[i].label);
        Add(Kind::Back, static_cast<int>(Page::SourceScale), "Back (applies at next load)");
        break;
    case Page::Bots:
        ReadBots();
        for (int i = 0; i < kBotFirstPage; ++i) Add(Kind::Bot, i, kBotOptions[i].label);
        Add(Kind::Link, static_cast<int>(Page::BotsMore), "More Bot Settings");
        Add(Kind::Back, static_cast<int>(Page::Bots), "Back (now or at next load)");
        break;
    case Page::BotsMore:
        ReadBots();
        for (int i = kBotFirstPage; i < kBotCount; ++i) Add(Kind::Bot, i, kBotOptions[i].label);
        Add(Kind::Back, static_cast<int>(Page::BotsMore), "Back (now or at next load)");
        break;
    case Page::Schematics:
        ReadRandomizer();
        ReadEnemies();
        for (int i = 0; i < 4; ++i) Add(Kind::PartSwitch, i, kPartSwitches[i].label);
        Add(Kind::PartSeed, 0, "Schematic Seed");
        for (int i = 4; i < kPartSwitchCount; ++i) Add(Kind::PartSwitch, i, kPartSwitches[i].label);
        Add(Kind::PartSeed, 1, "Bench Seed");
        Add(Kind::Back, static_cast<int>(Page::Schematics), "Back (applies at restart)");
        break;
    case Page::Multiplier:
        ReadRandomizer();
        ReadEnemies();
        Add(Kind::RandomSwitch, kMultiplication, kRandomizer[kMultiplication].label);
        Add(Kind::RandomSwitch, kRandomizeCopies, kRandomizer[kRandomizeCopies].label);
        Add(Kind::RandomSwitch, kExtraSpawns, kRandomizer[kExtraSpawns].label);
        for (int i = 0; i < kCountCount; ++i) Add(Kind::Count, i, kCountFamilies[i].label);
        Add(Kind::Back, static_cast<int>(Page::Multiplier), "Back (applies at next load)");
        break;
    case Page::Behaviour:
        ReadEnemies();
        for (int i = 0; i < kBehaviourCount; ++i) Add(Kind::Behaviour, i, kBehaviour[i].label);
        Add(Kind::Back, static_cast<int>(Page::Behaviour), "Back (applies at next load)");
        break;
    default:
        break;
    }
    // 0.1.3.399 (the user, 12.12.: "when scrolling past the bottom of the page on the next page the
    // selected item will be the third on the list rather that first"; a short page "overlays the
    // menu over the previous screen"): the viewport keeps its last window full, so a page of 14
    // rows showed rows 7-14 as its second window, and a page of 8 rows or fewer was drawn by the
    // game over what the slots showed before. Blank rows, which the cursor steps over, fill the
    // page up to whole windows: each window starts with its own first row, and every slot is drawn.
    const int window = ExtraWindowRows();
    while (itemCount < kExtraSlots && (itemCount < window || itemCount % window)) Add(Kind::Blank, 0, "");
}

// 0.1.3.460 (the user, 15.12., Deck screenshots: "100% of its chance" and "100% (weight 0: off)" run
// into the next row): the value column holds about 12 characters (it wraps at about 15, and the
// selected row's arrows sit closer), labels about 30. Values say the short form: "100%" for a
// source scale, "Off (100%)" for a weight-0 curse or buff, "Default 100%", "Main seed"; the long
// Back labels name only when their page's changes apply.
const char* ItemText(int slot) {
    if (slot < 0 || slot >= itemCount) return "";
    const Item& item = items[slot];
    char* out = slotText[slot];
    const size_t size = sizeof(slotText[slot]);
    switch (item.kind) {
    case Kind::Setting: return SettingText(item.arg);
    case Kind::Locked: return laserMinesOn ? "On (locked)" : "Off (locked)";
    case Kind::Blank: return "";
    case Kind::GameNone: return "";
    case Kind::GameRefresh: {
        coop_browser_menu::ListState st;
        browser::MenuState(st, GetTickCount());
        coop_browser_menu::TopValue(st, out, size);
        return out;
    }
    case Kind::Game: {
        const coop_browser::Server* sv = browser::MenuServer(item.arg);
        if (!sv || std::strcmp(sv->id, gameIds[item.arg])) return "";   // the list moved on: the page is rebuilt next tick
        coop_browser_menu::Value(*sv, browser::MenuBuild(), out, size);
        return out;
    }
    case Kind::GameMore: return "Open";
    case Kind::GameCode: return "Open";
    case Kind::Link: return "Open";
    case Kind::Back: return "Return";
    case Kind::Dlc: return kOnOff[dlcOn[item.arg] ? 1 : 0];
    case Kind::LineGun: {
        const auto& o = kLineGunOptions[item.arg];
        const unsigned v = lineGunValues[item.arg];
        if (o.kind == 0) return item.arg == 0 && v && lineGunRestart ? "On (restart)" : kOnOff[v ? 1 : 0];
        if (o.kind == 1) std::snprintf(out, size, "%u s", v);
        else std::snprintf(out, size, "%u.%u m", v / 10, v % 10);
        return out;
    }
    case Kind::MarkerDlc:
        if (item.arg == kMarkerAchievements && markerVr) return "Off (VR)";
        if (!markerFound) return "No ini file";
        if (kMarkerKeys[item.arg].step == 0) return kOnOff[markerOn[item.arg] ? 1 : 0];
        std::snprintf(out, size, "%d", markerOn[item.arg]);
        return out;
    case Kind::SuitStats: return kOnOff[suitstats::enabled ? 1 : 0];
    case Kind::Curse:
        std::snprintf(out, size, curseWeight[item.arg] ? "%u%%" : "Off (%u%%)", curseChance[item.arg]);
        return out;
    case Kind::Buff:
        std::snprintf(out, size, buffWeight[item.arg] ? "%u%%" : "Off (%u%%)", buffChance[item.arg]);
        return out;
    case Kind::RandomSwitch: return kOnOff[randomizerValues[item.arg] ? 1 : 0];
    case Kind::RandomPercent:
        std::snprintf(out, size, "%u%%", randomizerValues[item.arg]);
        return out;
    case Kind::Seed:
        if (seedTyping) std::snprintf(out, size, "%s_", seedTyped);
        else std::snprintf(out, size, "%u", randomizerValues[0]);
        return out;
    case Kind::Weight:   // in percent of normal: 100 = normal, 0 = never
        if (!std::strcmp(kWeightFamilies[item.arg].key, "Brute")) return "Not used";   // not used in this build
        std::snprintf(out, size, "%u%%", weightValues[item.arg]);
        return out;
    case Kind::Count:
        std::snprintf(out, size, "%u", countValues[item.arg]);
        return out;
    case Kind::SourceChance:
        if (sourceChanceValues[item.arg] < 0) std::snprintf(out, size, "Default %u%%", randomizerValues[2]);
        else std::snprintf(out, size, "%d%%", sourceChanceValues[item.arg]);
        return out;
    case Kind::PartSwitch: return kOnOff[partSwitchValues[item.arg] ? 1 : 0];
    case Kind::Bot: {
        const auto& o = kBotOptions[item.arg];
        if (o.step == 0) return kOnOff[botValues[item.arg] ? 1 : 0];
        std::snprintf(out, size, o.percent ? "%u%%" : "%u", botValues[item.arg]);
        return out;
    }
    case Kind::PartSeed:
        if (partSeedValues[item.arg] < 0) std::snprintf(out, size, "%s", "Main seed");
        else std::snprintf(out, size, "%lld", partSeedValues[item.arg]);
        return out;
    case Kind::SourceScale:   // in percent of the family's chance: 100 = as it is, 0 = never
        std::snprintf(out, size, "%u%%", sourceScaleValues[item.arg]);
        return out;
    case Kind::Behaviour: {
        const auto& o = kBehaviour[item.arg];
        if (o.step == 0) return kOnOff[behaviourValues[item.arg] ? 1 : 0];
        std::snprintf(out, size, o.percent ? "%u%%" : "%u", behaviourValues[item.arg]);
        return out;
    }
    }
    return "";
}

// The cursor steps over these: Line Gun Laser Mines and the blank rows that fill a page (0.1.3.399).
bool ItemLocked(int slot) { return slot >= 0 && slot < itemCount && (items[slot].kind == Kind::Locked || items[slot].kind == Kind::Blank || items[slot].kind == Kind::GameNone); }
void UpdateExtraTitle(int first);   // below

void SetSlotRow(Row& row, int slot);   // below, with the slot tables
using FixedSelect = void(__thiscall*)(void*, int);

// 0.1.3.476 (the user, 16.12.: "pressing b in the native ingame store crashed the game"): a screen
// that only reads like the Extra page is not enough (page_open.h). The pause menu had built one,
// still on the Marker Patch page; B in the store went "up a page" there and selected a row on a
// cursor without a list (exe+11E91B6). The same stale page took A, X and Enter during play.
settings_open::ShownScreen controlsShown;
safetyhook::MidHook controlsOpenHook, controlsHideHook;
bool controlsTracked = false;   // both hooks are in (native_menu.inc, Install)

// The Extra page's screen while it is on the player's screen, else 0.
uintptr_t LiveExtraScreen() {
    const uintptr_t screen = extraScreen;
    if (!screen || VisibleSlots(screen) != kControlsRows) return 0;
    uintptr_t cursorList = 0;
    if (!Read(screen + kIteratorOffset + kIteratorList, &cursorList, sizeof(cursorList)) ||
        !controlsShown.TakesKeys(screen, cursorList, controlsTracked)) return 0;
    RowList list{};
    if (!Read(screen + kRowListOffset, &list, sizeof(list)) || !list.rows || list.capacity < kControlsRows + kExtraSlots) return 0;
    return screen;
}

// Fills the slots with `page` and shows it from `select` on. Game thread (a row's action or ExtraTick).
bool OpenPage(Page page, int select) {
    const uintptr_t screen = LiveExtraScreen();
    if (!screen) return false;
    auto& list = ListOf(reinterpret_cast<void*>(screen));
    if (seedTyping) seedTyping = false;   // leaving the page drops an unfinished seed
    extraPage = page;
    FillItems(page);
    for (int i = 0; i < kExtraSlots; ++i) SetSlotRow(list.rows[i], i);
    list.count = list.navigationCount = itemCount;
    if (select < 0 || select >= itemCount || ItemLocked(select)) select = 0;
    void* iterator = reinterpret_cast<void*>(screen + kIteratorOffset);
    reinterpret_cast<FixedSelect>(base + 0x11E91B0)(iterator, select);
    const auto window = WindowFor(screen + kIteratorOffset);
    for (int slot = 0; slot < window.size; ++slot) DrawFixedRow(iterator, nullptr, window.Row(slot));
    UpdateExtraTitle(window.first);
    pageOpenedAt = GetTickCount() | 1;
    InterlockedIncrement(&pageOpens);
    if (settingsLog) {
        std::fprintf(settingsLog, "native settings: Extra: page %d with %d rows (viewport %s)\n", static_cast<int>(page), itemCount, window.size ? "on" : "OFF");
        std::fflush(settingsLog);
    }
    return true;
}
// Back from a sub page: the page above it, with the cursor on this page's own row there.
Page ParentOf(Page page) {
    if (page == Page::BotsMore) return Page::Bots;
    if (page == Page::MarkerDlc) return Page::Dlc;
    if (page == Page::MarkerGeneral) return Page::Main;   // 0.1.3.472: the row sits on Main below Bots now (0.1.3.399: Gameplay)
    if (page == Page::LineGun || page == Page::Gameplay) return Page::Main;
    return page == Page::Necromorphs || page == Page::ReplaceChance || page == Page::SourceScale || page == Page::Schematics || page == Page::Multiplier || page == Page::Behaviour ? Page::Randomizer : Page::Main;
}
int RowOf(Page parent, Page page) {
    FillItems(parent);
    for (int i = 0; i < itemCount; ++i)
        if (items[i].kind == Kind::Link && items[i].arg == static_cast<int>(page)) return i;
    return 0;
}
void GoBack(Page page) {
    const Page parent = ParentOf(page);
    if (OpenPage(parent, RowOf(parent, page))) wentUpAt = GetTickCount() | 1;
}
bool ExtraOnMain() { return extraPage == Page::Main; }
bool ExtraJustWentUp() { return wentUpAt && GetTickCount() - wentUpAt < 300; }

// 0.1.3.399: the header, "///extra", a sub page one slash more for each step down
// ("////gameplay", "/////necromorphs"), and " 2/3" when the page has more than one window.
const char* PageTitle(Page page) {
    switch (page) {
    case Page::Main: return "extra";
    case Page::Gameplay: return "gameplay";
    case Page::MarkerGeneral: return "marker patch";
    case Page::Dlc: return "weapon / suit dlc";
    case Page::MarkerDlc: return "marker patch dlc";
    case Page::LineGun: return "line gun mines";
    case Page::Curses: return "campaign curses";
    case Page::Buffs: return "campaign buffs";
    case Page::Randomizer: return "randomizer";
    case Page::Necromorphs: return "necromorphs";
    case Page::ReplaceChance: return "replacement chance";
    case Page::SourceScale: return "source chance";
    case Page::Schematics: return "schematics and bench";
    case Page::Multiplier: return "multiplier";
    case Page::Behaviour: return "behaviour";
    case Page::Bots: return "bots";
    case Page::BotsMore: return "more bot settings";
    case Page::Servers: return "online games";
    default: return "extra";
    }
}
std::string ExtraTitleText(Page page, int first, int count, int window) {
    int depth = 3;
    for (Page p = page; p != Page::Main && depth < 8; p = ParentOf(p)) ++depth;
    std::string text(depth, '/');
    text += PageTitle(page);
    const int pages = window > 0 && count > window ? (count + window - 1) / window : 1;
    if (pages > 1) text += " " + std::to_string(first / window + 1) + "/" + std::to_string(pages);
    return text;
}
void UpdateExtraTitle(int first) {
    const std::string text = ExtraTitleText(extraPage, first, itemCount, ExtraWindowRows());
    std::snprintf(extraTitle, sizeof(extraTitle), "%s", text.c_str());
}
bool ExtraScreenShown(uintptr_t screen) { return screen && screen == extraScreen && extraWanted.load(); }
void ExtraWindowShown(uintptr_t iterator, int first) {
    if (ExtraScreenShown(iterator - kIteratorOffset)) UpdateExtraTitle(first);
}

void RedrawSlot(int slot) {
    if (const uintptr_t screen = LiveExtraScreen()) DrawFixedRow(reinterpret_cast<void*>(screen + kIteratorOffset), nullptr, slot);
}

bool WriteChance(const char* section, const char* name, unsigned pct) {
    char key[48], text[8];
    std::snprintf(key, sizeof(key), "CampaignChance%s", name);
    std::snprintf(text, sizeof(text), "%u", pct);
    if (!WritePrivateProfileStringA(section, key, text, survivalPath.c_str())) {
        gate::Event("native settings: Extra: failed to save [%s] %s (Win32 error %lu)", section, key, GetLastError());
        return false;
    }
    InterlockedIncrement(&chanceChanges);
    gate::Event("native settings: Extra: [%s] %s=%u", section, key, pct);
    return true;
}
unsigned StepChance(unsigned v, bool left) { return left ? (v >= 5 ? v - 5 : 0) : (v + 5 > 100 ? 100 : v + 5); }

void SetSeed(unsigned seed, const char* why) {
    if (seed > kSeedMax) seed %= kSeedMax + 1;
    if (WriteRandomizer(0, seed)) gate::Event("native settings: Extra: seed %u (%s)", seed, why);
}

void ChangeItem(int slot, void* descriptor, int direction) {
    if (slot < 0 || slot >= itemCount) return;
    const Item item = items[slot];
    const bool left = direction == 2;
    switch (item.kind) {
    case Kind::Setting: ChangeSetting(item.arg, descriptor, direction); break;
    case Kind::Locked: case Kind::Blank: break;
    // 0.1.3.407: left / right do nothing on the Online Games rows; Enter / A acts (ExtraTick)
    case Kind::GameRefresh: case Kind::Game: case Kind::GameNone: case Kind::GameMore: case Kind::GameCode: RedrawSlot(slot); break;
    // 0.1.3.471: the user: sub pages open with A, not dpad left / right, and are left with B
    // (ExtraTick). Left / right on a Link or Back row does nothing; A / Enter still opens (below).
    case Kind::Link: case Kind::Back: break;
    case Kind::Dlc: {
        const bool next = !dlcOn[item.arg];
        if (!WriteUnited("DLC", DlcKey(item.arg), next ? "1" : "0")) {
            gate::Event("native settings: Extra: failed to save [DLC] %s (Win32 error %lu)", DlcKey(item.arg), GetLastError());
            break;
        }
        dlcOn[item.arg] = next;
        InterlockedIncrement(&dlcChanges);
        gate::Event("native settings: Extra: [DLC] %s=%d", DlcKey(item.arg), next ? 1 : 0);
        SyncMarkerPatchPack(item.arg);   // 0.1.3.391: the suit's pack in MarkerPatch.ini
        break;
    }
    case Kind::MarkerDlc: ToggleMarkerPatch(item.arg, left); break;
    case Kind::LineGun: {
        const auto& o = kLineGunOptions[item.arg];
        const unsigned v = lineGunValues[item.arg];
        unsigned next;
        if (o.step == 0) next = v ? 0u : 1u;
        else if (left) next = v >= o.lo + o.step ? v - o.step : o.lo;
        else next = std::min(o.hi, v + o.step);
        if (next == v) break;
        char text[16];
        if (o.kind == 2) std::snprintf(text, sizeof(text), "%u.%u", next / 10, next % 10);
        else std::snprintf(text, sizeof(text), "%u", next);
        if (!WritePrivateProfileStringA("Loadout", o.key, text, unitedPath.c_str())) {
            gate::Event("native settings: Extra: failed to save [Loadout] %s (Win32 error %lu)", o.key, GetLastError());
            break;
        }
        lineGunValues[item.arg] = next;
        lineGunRestart = !buffs::lineLasers::ReloadMineSettings(unitedPath);
        gate::Event("native settings: Extra: [Loadout] %s=%s (%s)", o.key, text, lineGunRestart ? "LineGunDurationLife from the next start" : "used at once");
        break;
    }
    case Kind::SuitStats: {
        // [Suits] DlcLikeEngineering (runtime_coop_suitstats.inc), live: a DLC suit put on from now
        // gets the Engineering Suit's armour and inventory, or (off) keeps the values its data has.
        const bool next = !suitstats::enabled;
        if (!WriteUnited("Suits", "DlcLikeEngineering", next ? "1" : "0")) {
            gate::Event("native settings: Extra: failed to save [Suits] DlcLikeEngineering (Win32 error %lu)", GetLastError());
            break;
        }
        suitstats::enabled = next;
        gate::Event("native settings: Extra: [Suits] DlcLikeEngineering=%d", next ? 1 : 0);
        break;
    }
    case Kind::Curse: {
        const unsigned next = StepChance(curseChance[item.arg], left);
        if (next == curseChance[item.arg] || !WriteChance("Curses", escalation::campaigncurse::kKeys[item.arg], next)) break;
        curseChance[item.arg] = next;
        escalation::campaigncurse::SetChance(item.arg, next);   // at once; the file for the next start
        break;
    }
    case Kind::Buff: {
        // The survival director (observer.cpp) reads DS2Survival.ini again within about 2 s while no
        // survival run goes on (runtime_survival.inc, ConfigReload), so the campaign uses it at once.
        const unsigned next = StepChance(buffChance[item.arg], left);
        if (next == buffChance[item.arg] || !WriteChance("Buffs", kBuffKeys[item.arg], next)) break;
        buffChance[item.arg] = next;
        break;
    }
    case Kind::RandomSwitch: WriteRandomizer(item.arg, randomizerValues[item.arg] ? 0u : 1u); break;
    case Kind::RandomPercent: {
        const unsigned next = StepChance(randomizerValues[item.arg], left);
        if (next != randomizerValues[item.arg]) WriteRandomizer(item.arg, next);
        break;
    }
    case Kind::SourceChance: {
        // Default (-1) sits below 0%: left from 0% gives the family back to Replace Chance.
        const int v = sourceChanceValues[item.arg];
        const int next = left ? (v < 0 ? -1 : v == 0 ? -1 : (v % 5 ? v / 5 * 5 : v - 5)) : (v < 0 ? 0 : std::min(100, v / 5 * 5 + 5));
        if (next == v) break;
        char text[8];
        std::snprintf(text, sizeof(text), "%d", next);
        if (!WritePrivateProfileStringA("SourceChance", kWeightFamilies[item.arg].key, text, randomizerPath.c_str())) {
            gate::Event("native settings: Extra: failed to save [SourceChance] %s (Win32 error %lu)", kWeightFamilies[item.arg].key, GetLastError());
            break;
        }
        sourceChanceValues[item.arg] = next;
        InterlockedIncrement(&randomizerChanges);
        gate::Event("native settings: Extra: [SourceChance] %s=%d (read again at the next loading screen or the menu)", kWeightFamilies[item.arg].key, next);
        break;
    }
    case Kind::Bot: {
        const auto& o = kBotOptions[item.arg];
        const unsigned v = botValues[item.arg];
        unsigned next;
        if (o.step == 0) next = v ? 0u : 1u;
        else if (left) next = v >= o.lo + o.step ? (v - o.lo) / o.step * o.step + o.lo - (((v - o.lo) % o.step) ? 0 : o.step) : o.lo;
        else next = std::min(o.hi, (v - o.lo) / o.step * o.step + o.lo + o.step);
        if (next == v) break;
        char text[16];
        std::snprintf(text, sizeof(text), "%u", next);
        if (!WritePrivateProfileStringA("Bot", o.key, text, unitedPath.c_str())) {
            gate::Event("native settings: Extra: failed to save [Bot] %s (Win32 error %lu)", o.key, GetLastError());
            break;
        }
        botValues[item.arg] = next;
        gate::Event("native settings: Extra: [Bot] %s=%u (at once, or at the next loading screen or the menu)", o.key, next);
        break;
    }
    case Kind::PartSwitch: {
        const auto& o = kPartSwitches[item.arg];
        const unsigned next = partSwitchValues[item.arg] ? 0u : 1u;
        if (WriteEnemyValue(o.section, o.key, next)) partSwitchValues[item.arg] = next;
        break;
    }
    case Kind::PartSeed: {
        const long long v = partSeedValues[item.arg];
        const long long next = left ? (v <= 0 ? -1 : v - 1) : (v < 0 ? static_cast<long long>(randomizerValues[0]) : std::min<long long>(kSeedMax, v + 1));
        if (next != v) SetPartSeed(item.arg, next, left ? "left" : "right");
        break;
    }
    case Kind::SourceScale: {
        const unsigned v = sourceScaleValues[item.arg];
        const unsigned next = left ? (v % 5 ? v / 5 * 5 : (v >= 5 ? v - 5 : 0)) : std::min(100u, v / 5 * 5 + 5);
        if (next != v && WriteEnemyValue("Sources", kWeightFamilies[item.arg].key, next)) sourceScaleValues[item.arg] = next;
        break;
    }
    case Kind::Weight: {
        const unsigned v = weightValues[item.arg];
        const unsigned next = left ? (v % 5 ? v / 5 * 5 : (v >= 5 ? v - 5 : 0)) : std::min(kWeightMax, v / 5 * 5 + 5);
        if (next != v && WriteEnemyValue("Weights", kWeightFamilies[item.arg].key, next)) weightValues[item.arg] = next;
        break;
    }
    case Kind::Count: {
        const unsigned v = countValues[item.arg];
        const unsigned next = left ? (v > 1 ? v - 1 : 1) : std::min(kCountMax, v + 1);
        if (next == v || !WriteEnemyValue("MoreEnemies", kCountFamilies[item.arg].key, next)) break;
        countValues[item.arg] = next;
        if (item.arg == 0) ReadEnemies();   // kinds without a line of their own follow Default
        break;
    }
    case Kind::Behaviour: {
        const auto& o = kBehaviour[item.arg];
        const unsigned v = behaviourValues[item.arg];
        unsigned next;
        if (o.step == 0) next = v ? 0u : 1u;
        else if (left) next = v >= o.lo + o.step ? (v - o.lo) / o.step * o.step + o.lo - (((v - o.lo) % o.step) ? 0 : o.step) : o.lo;
        else next = std::min(o.hi, (v - o.lo) / o.step * o.step + o.lo + o.step);
        if (next != v && WriteEnemyValue(o.section, o.key, next)) behaviourValues[item.arg] = next;
        break;
    }
    case Kind::Seed: {
        // 0.1.3.388 (the user: "pressing left or right while typing a seed throws away the digits
        // typed so far"): while a seed is being typed, left / right leave it as it is; Enter / A
        // saves it, then left / right step the saved seed again.
        if (seedTyping) {
            RedrawSlot(slot);
            break;
        }
        const unsigned seed = randomizerValues[0];
        SetSeed(left ? (seed ? seed - 1 : kSeedMax) : (seed >= kSeedMax ? 0 : seed + 1), left ? "left" : "right");
        break;
    }
    }
}

template<int slot>
void __cdecl ChangeSlot(void* descriptor, int, int direction) { ChangeItem(slot, descriptor, direction); }
template<int slot>
const char* __cdecl DisplaySlot(void*, int, int) { return ItemText(slot); }
template<int... slots>
constexpr std::array<Action, sizeof...(slots)> SlotActions(std::integer_sequence<int, slots...>) { return {ChangeSlot<slots>...}; }
template<int... slots>
constexpr std::array<ValueText, sizeof...(slots)> SlotTexts(std::integer_sequence<int, slots...>) { return {DisplaySlot<slots>...}; }
constexpr auto kSlotActions = SlotActions(std::make_integer_sequence<int, kExtraSlots>{});
constexpr auto kSlotTexts = SlotTexts(std::make_integer_sequence<int, kExtraSlots>{});

void SetSlotRow(Row& row, int slot) {
    const bool used = slot < itemCount;
    row.label = used ? items[slot].label : "";
    row.value = used && items[slot].kind == Kind::Setting ? values[items[slot].arg] : 0;
    row.cycle = 1;
    row.action = kSlotActions[slot];
    row.text = kSlotTexts[slot];
}

// One of the Extra page's slots (by its action): how a rebuild tells our rows from the game's.
bool IsUnitedRow(const Row& row) {
    for (Action a : kSlotActions)
        if (row.action == a) return true;
    return false;
}

// Moving onto Line Gun Laser Mines moves on past it, the way the cursor was going. Called by
// SelectRow (native_menu.inc) with the logical row asked for.
int SkipLocked(uintptr_t iterator, int logical, int count) {
    if (iterator != extraScreen + kIteratorOffset || !ItemLocked(logical) || count < 2) return logical;
    int current = 0;
    Read(iterator + kIteratorSelection, &current, sizeof(current));
    int step = logical >= current ? 1 : -1;
    if (current == count - 1 && logical == 0) step = 1;    // wrapped down past the end
    if (current == 0 && logical == count - 1) step = -1;   // wrapped up past the top
    int next = logical;
    for (int n = 0; n < count && ItemLocked(next); ++n) next = (next + step + count) % count;
    return next;
}

// --- Keys and pad on the Extra page (coop::Poll, game thread) ---------------------------------
struct XPad { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
using XGetState = DWORD(WINAPI*)(DWORD, XPad*);
XGetState PadReader() {
    static bool tried = false;
    static XGetState get = nullptr;
    if (tried) return get;
    tried = true;
    for (const char* dll : {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"}) {
        HMODULE m = GetModuleHandleA(dll);
        if (!m) m = LoadLibraryA(dll);
        if (m && (get = reinterpret_cast<XGetState>(GetProcAddress(m, "XInputGetState")))) break;
    }
    return get;
}
WORD PadButtons() {
    WORD down = 0;
    if (XGetState get = PadReader())
        for (DWORD i = 0; i < 4; ++i) {
            XPad pad{};
            if (get(i, &pad) == 0) down |= pad.buttons;
        }
    return down;
}
constexpr WORD kPadA = 0x1000, kPadB = 0x2000, kPadX = 0x4000;   // 0.1.3.471: B leaves a sub page

void FinishSeed(const char* why) {
    if (!seedTyping) return;
    seedTyping = false;
    if (seedTyped[0]) SetSeed(static_cast<unsigned>(std::strtoul(seedTyped, nullptr, 10)), why);
}

// --- Online Games, each tick while the Extra page is shown (0.1.3.407) --------------------------
Page gamesSeenPage = Page::Count;   // the page the last tick saw (Count: a new screen)
// A new list: the same games in the same order get their new text in place (no jump); otherwise
// the page is filled again with the cursor on the same game (by id) or the same kind of row.
// Returns the cursor's row after it. 0.1.3.408: a rebuild is not a page opening: the 300 ms guard
// (pageOpenedAt) stays as it was, so a press in the same tick still counts.
int RebuildGames(int selection) {
    Kind kind = Kind::GameRefresh;
    int arg = 0;
    char id[17] = "";
    if (selection >= 0 && selection < itemCount) {
        kind = items[selection].kind;
        arg = items[selection].arg;
        if (kind == Kind::Game && arg >= 0 && arg < kExtraSlots) std::snprintf(id, sizeof(id), "%s", gameIds[arg]);
    }
    const int listed = browser::MenuAvailable() ? browser::MenuCount() : 0;
    bool same = listed == gamesListed && coop_browser_menu::GamesShown(listed, kExtraSlots) == gamesShown;
    for (int i = 0; same && i < gamesShown; ++i) {
        const coop_browser::Server* sv = browser::MenuServer(i);
        same = sv && !std::strcmp(sv->id, gameIds[i]);
    }
    if (same) {
        for (int i = 0; i < gamesShown; ++i)
            if (const coop_browser::Server* sv = browser::MenuServer(i)) coop_browser_menu::Label(*sv, gameLabels[i], sizeof(gameLabels[i]));
        for (int slot = 0; slot < itemCount; ++slot) RedrawSlot(slot);
        return selection;
    }
    FillItems(Page::Servers);
    int target = 0;
    if (kind == Kind::Game) {
        const int game = coop_browser_menu::KeepGame(gameIds, gamesShown, id, arg);
        target = game < 0 ? 0 : game + 1;   // row 0 is Refresh
    } else {
        for (int i = 0; i < itemCount; ++i)
            if (items[i].kind == kind) { target = i; break; }
    }
    InterlockedIncrement(&gameRebuilds);
    const DWORD openedAt = pageOpenedAt;
    if (!OpenPage(Page::Servers, target)) return selection;
    pageOpenedAt = openedAt;
    return target < 0 || target >= itemCount || ItemLocked(target) ? 0 : target;   // as OpenPage picks it
}
// true: the press was the page's own (ExtraTick does nothing more with it). `selection` follows
// the cursor when a new list rebuilds the page.
bool GamesTick(DWORD now, int& selection, bool select, bool roll) {
    static DWORD askedAt = 0, drawnAt = 0;
    static LONG generation = -1;
    const Page seen = gamesSeenPage;
    gamesSeenPage = extraPage;
    if (extraPage != Page::Servers) return false;
    if (seen != Page::Servers) {   // the page just opened
        InterlockedIncrement(&gamePageOpens);
        generation = browser::MenuGeneration();
        askedAt = now;
        browser::MenuRefresh("online games page opened");
        gate::Event("native settings: Extra: online games page opened (%d games listed, %d shown)", gamesListed, gamesShown);
    }
    if (now - askedAt >= kGamesRefreshMs) { askedAt = now; browser::MenuRefresh("online games page, every 15 s"); }
    const LONG g = browser::MenuGeneration();
    bool moved = false;
    if (g != generation) {   // a new list: rebuild first, then the press goes to the row now under the cursor
        generation = g;
        // 0.1.3.411: unless the cursor was on a game that has left: KeepGame then puts it on the
        // game that took its row, and the press would join that one
        char before[17] = "";
        if (selection >= 0 && selection < itemCount && items[selection].kind == Kind::Game && items[selection].arg >= 0 && items[selection].arg < kExtraSlots)
            std::snprintf(before, sizeof(before), "%s", gameIds[items[selection].arg]);
        selection = RebuildGames(selection);
        const char* after = selection >= 0 && selection < itemCount && items[selection].kind == Kind::Game && items[selection].arg >= 0 && items[selection].arg < kExtraSlots
                                ? gameIds[items[selection].arg] : "";
        moved = coop_browser_menu::GameMoved(before, after);
    }
    if (now - drawnAt >= 1000) { drawnAt = now; RedrawSlot(0); }
    using coop_browser_menu::RowKind;
    RowKind row = RowKind::Other;
    if (selection >= 0 && selection < itemCount)
        switch (items[selection].kind) {
        case Kind::GameRefresh: row = RowKind::Refresh; break;
        case Kind::Game: row = RowKind::Game; break;
        case Kind::GameCode: row = RowKind::Code; break;
        case Kind::GameMore: row = RowKind::More; break;
        default: break;
        }
    const bool fresh = pageOpenedAt && now - pageOpenedAt < 300;   // the press that opened the page
    switch (coop_browser_menu::Decide(false, fresh, select, roll, row, moved)) {   // busy: ExtraTick already returned
    case coop_browser_menu::PagePress::Lost:   // 0.1.3.411
        InterlockedIncrement(&gameLost);
        browser::MenuLost();
        RedrawSlot(0);
        return true;
    case coop_browser_menu::PagePress::Refresh:
        askedAt = now;
        browser::MenuRefresh(roll ? "X on the online games page" : "Enter / A on Refresh");
        RedrawSlot(0);
        return true;
    case coop_browser_menu::PagePress::Join:
        InterlockedIncrement(&gameJoins);
        browser::MenuJoin(items[selection].arg);
        RedrawSlot(0);
        return true;
    case coop_browser_menu::PagePress::JoinCode: browser::MenuJoinCode(); return true;
    case coop_browser_menu::PagePress::OpenPanel: browser::MenuOpenPanel(); return true;
    case coop_browser_menu::PagePress::Ignore: return true;
    default: return false;
    }
}

void ExtraTick(DWORD now) {
    static uintptr_t seenScreen = 0;
    static bool keyWas[256]{};
    static WORD padWas = 0;
    static int lastSelection = -1;
    static settings_press::PagePress acceptPress, cancelPress;   // 0.1.3.475
    const bool gameA = gameAccept.exchange(false), gameB = gameCancel.exchange(false);
    const uintptr_t screen = extraWanted.load() ? LiveExtraScreen() : 0;
    const bool focused = necro::GameWindowFocused();
    WORD pad = 0;
    if (screen) pad = PadButtons();
    auto keyDown = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    if (!screen || screen != seenScreen) {
        // a new screen: whatever is down now (the press that opened it) does nothing until let go
        if (seedTyping && !screen) FinishSeed("the page closed");
        seenScreen = screen;
        gamesSeenPage = Page::Count;   // 0.1.3.407: the Online Games page counts as opened again
        for (int vk = 1; vk < 256; ++vk) keyWas[vk] = screen && keyDown(vk);
        padWas = pad;
        lastSelection = -1;
        acceptPress.Reset();
        cancelPress.Reset();
        return;
    }
    Row first{};
    RowList list{};
    if (!Read(screen + kRowListOffset, &list, sizeof(list)) || !Read(reinterpret_cast<uintptr_t>(list.rows), &first, sizeof(first)) || !IsUnitedRow(first)) return;
    int selection = -1;
    Read(screen + kIteratorOffset + kIteratorSelection, &selection, sizeof(selection));
    auto pressed = [&](int vk) {
        const bool down = keyDown(vk);
        const bool edge = down && !keyWas[vk];
        keyWas[vk] = down;
        return edge;
    };
    const WORD padEdge = static_cast<WORD>(pad & ~padWas);
    padWas = pad;
    // every key is read each tick, so a press is seen once whatever row it lands on
    bool digits[10]{};
    bool anyDigit = false;
    for (int d = 0; d < 10; ++d) {
        const bool top = pressed('0' + d), numpad = pressed(VK_NUMPAD0 + d);
        digits[d] = top || numpad;
        anyDigit = anyDigit || digits[d];
    }
    const bool back = pressed(VK_BACK), enter = pressed(VK_RETURN), xKey = pressed('X');
    // 0.1.3.471: the B key or Escape, read every tick like the others, is the pad's B button's
    // twin: both leave a sub page for its parent (ExtraTick, below).
    const bool cancel = pressed(VK_ESCAPE) || pressed('B');
    // 0.1.3.475: or the game's own A / B (extra_tab.inc). While the button is still down here the
    // game's event is that same press, or a repeat of it.
    const bool holdA = keyWas[VK_RETURN] || (pad & kPadA), holdB = keyWas[VK_ESCAPE] || (pad & kPadB);
    const bool select = acceptPress.Take(enter || (padEdge & kPadA), gameA && !holdA, now);
    const bool roll = xKey || (padEdge & kPadX);
    const bool leave = cancelPress.Take(cancel || (padEdge & kPadB), gameB && !holdB, now);
    // 0.1.3.408: while the overlay panel, a field being typed in or the lobby-screen browser has
    // the keys, this page leaves them alone (the presses above are still read, so none comes back
    // as a new press once it closes). Before, Enter in the overlay's password box started the same
    // join again from the Online Games row under it, and a seed row took the digits typed there.
    if (coop_browser_menu::Decide(browser::MenuBusy(), false, select, roll, coop_browser_menu::RowKind::Other) == coop_browser_menu::PagePress::Ignore) {
        if (!busySeen) { busySeen = true; InterlockedIncrement(&busyPauses); gate::Event("native settings: Extra: the browser panel has the keys, the page waits"); }
        return;
    }
    busySeen = false;
    if (GamesTick(now, selection, select, roll)) return;   // 0.1.3.407: the Online Games page
    if (selection != lastSelection) {
        if (seedTyping && (lastSelection < 0 || lastSelection >= itemCount || items[lastSelection].kind != Kind::Seed)) seedTyping = false;
        else if (seedTyping) FinishSeed("left the row");
        lastSelection = selection;
    }
    // a press the game may have handled as left/right on the same row just opened a page
    if (pageOpenedAt && now - pageOpenedAt < 300) return;
    // 0.1.3.471: B (pad), the B key or Escape leaves any sub page for the page above it, wherever
    // the cursor is; while a seed is typed it is saved first. Main is the top: the game's own
    // cancel closes Extra, and A on a sub page's Back row still works as before.
    if (leave && extraPage != Page::Main) {
        if (seedTyping) {
            FinishSeed("B");
            if (selection >= 0 && selection < itemCount) RedrawSlot(selection);
            return;
        }
        gate::Event("native settings: Extra: B left the %s page", PageTitle(extraPage));
        GoBack(extraPage);
        return;
    }
    if (selection < 0 || selection >= itemCount) return;   // 0.1.3.475: below B, which needs no row
    const Item item = items[selection];
    if (item.kind == Kind::Seed) {
        if (roll) {
            seedTyping = false;
            InterlockedIncrement(&seedRolls);
            SetSeed(RandomSeed(), "X: random");
            RedrawSlot(selection);
            return;
        }
        if (select) {
            if (seedTyping) FinishSeed("Enter / A");
            else { seedTyping = true; seedTyped[0] = 0; }
            RedrawSlot(selection);
            return;
        }
        if (!seedTyping) return;
        bool changed = false;
        size_t len = std::strlen(seedTyped);
        if (back && len) { seedTyped[--len] = 0; changed = true; }
        for (int d = 0; d < 10; ++d)
            if (digits[d] && len < 9) { seedTyped[len++] = static_cast<char>('0' + d); seedTyped[len] = 0; changed = true; }
        if (changed) RedrawSlot(selection);
        return;
    }
    (void)anyDigit;
    if (item.kind == Kind::PartSeed && (roll || select)) {
        SetPartSeed(item.arg, roll ? static_cast<long long>(RandomSeed()) : -1, roll ? "X: random" : "Enter / A: main seed");
        RedrawSlot(selection);
        return;
    }
    if (select && item.kind == Kind::Link) {
        gate::Event("native settings: Extra: A opened the %s page", PageTitle(static_cast<Page>(item.arg)));
        OpenPage(static_cast<Page>(item.arg), 0);
    }
    else if (select && item.kind == Kind::Back) GoBack(static_cast<Page>(item.arg));
}

void InitExtraPages() {
    const size_t slash = unitedPath.find_last_of("\\/");
    const std::string folder = slash == std::string::npos ? std::string() : unitedPath.substr(0, slash + 1);
    survivalPath = ds2coop::ConfigFile(folder, "DS2Survival.ini");
    randomizerPath = ds2coop::ConfigFile(folder, "DS2Randomizer.ini");
    ReadDlc();
    if (settingsLog) {
        int off = 0;
        for (bool on : dlcOn) off += on ? 0 : 1;
        std::fprintf(settingsLog, "native settings: Extra: %d slots; DLC suits off %d of %d; curses/buffs in %s; randomizer in %s\n", kExtraSlots, off,
                     coop_suit_stats::kDlcCount, survivalPath.c_str(), randomizerPath.c_str());
        std::fflush(settingsLog);
    }
}
