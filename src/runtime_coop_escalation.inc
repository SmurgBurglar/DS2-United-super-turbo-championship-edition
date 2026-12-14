// Dead Space 2 United by Richard Hafer.
// The survival escalation on the co-op side ([Escalation] in DS2Survival.ini,
// computed by the randomizer's director for the current wave): the companion
// bots' hits shrink, shop prices grow, and the Ubermorph and the Brute shrug off
// part of every stasis. The wave is survmusic's: the host's own, or what the
// host sent a client.
namespace arena { bool RunningNow(); }   // runtime_coop_arena.inc
namespace buffs { void EndRound(DWORD now); void ShowBox(const char* title, const char* body, const char* footer, DWORD ms);
                  void QueueBox(const char* title, const char* body, const char* footer, DWORD ms); void QueueClear();   // 0.1.3.232: one after another
                  void KillWaveStart(LONG w); void RoundStartHands(); void WaveStatsEnd(LONG w); void KillWaveEnd(LONG w, char* out, size_t size); void KillRunEnd(LONG w, char* out, size_t size); }   // runtime_coop_buffs.inc: the power-ups end with the wave
namespace cursepick { int ClientPicked(uint32_t entity, int curse); }   // runtime_coop_cursepick.inc (0.192)
namespace buffs { namespace curseicons { void ShowOnCard(const int* curses, int count, DWORD ms); } }   // runtime_coop_buffs.inc (0.200)
namespace escalation {
using EscalationFn = int(__cdecl*)(int, int*, int);
using PauseFn = int(__cdecl*)(int);
PauseFn pauseFn = nullptr, enemiesFn = nullptr;
using ArmFn = int(__cdecl*)(int*);
ArmFn armFn = nullptr;   // DS2Survival_ArmLeftMs: the time to the first wave
ArmFn breakFn = nullptr;   // 0.213: DS2Survival_BreakLeftMs: the break's time left (stands while paused)
volatile LONG breakFromDirector = 0, breakFromClock = 0;
DWORD armSeenAt = 0;     // survmusic went to arming (a partner counts from there)
// The round's start and end (survmusic's state: 2 a wave, 3 the break, 4 the run over), seen here
// as the curse is: a card for each, the power-ups ended, the break counted down in the air timer.
LONG roundState = 0, roundWave = 0;
DWORD breakStartedAt = 0, breakMs = 0;
volatile LONG roundCards = 0;
// 0.1.3.464 (the user: "disable the overlay messages for curses and node upgrades"): [Curses]
// Announcements in DS2Survival.ini. 0 (the default): a curse comes with no box and no icons, the
// Survival wave's own box (WAVE n, its enemies) and the curses themselves stay; 1: as before 0.1.3.464
// (a box per curse, the permanent curses' box, the icons under them; the campaign curse's card).
bool curseAnnouncements = false;
volatile LONG cursesUnannounced = 0;
// The break's time left (0 when no break runs); total: its whole length.
uint32_t NextWaveLeftMs(DWORD now, uint32_t& total) {
    total = breakMs;
    const LONG st = InterlockedCompareExchange(&survmusic::state, 0, 0);
    if (st == 1) {   // before the first wave: the start delay
        int whole = 0;
        const int left = armFn ? armFn(&whole) : -1;
        total = whole > 0 ? static_cast<uint32_t>(whole) : 0;
        if (left >= 0) return static_cast<uint32_t>(left);   // this machine's director arms the run
        if (!total || !armSeenAt) return 0;                   // a partner: from when the host's arming was seen
        const DWORD gone = now - armSeenAt;
        return gone >= total ? 0 : total - gone;
    }
    if (st != 3) return 0;
    // 0.213: this machine's director runs the break: its own time left, which stands while the game
    // is paused (the user: the air timer on Isaac's back ran on in the pause menu) and ends with an
    // early end. A partner without a break of its own: from when the break was seen, as before.
    if (breakFn) {
        int whole = 0;
        const int left = breakFn(&whole);
        if (left >= 0) {
            if (whole > 0) total = static_cast<uint32_t>(whole);
            InterlockedIncrement(&breakFromDirector);
            return static_cast<uint32_t>(left);
        }
    }
    if (!breakStartedAt || !breakMs) return 0;
    InterlockedIncrement(&breakFromClock);
    const DWORD gone = now - breakStartedAt;
    return gone >= breakMs ? 0 : breakMs - gone;
}
EscalationFn escalationFn = nullptr;
// [Curses] (survival_curses.h): the curse of the running survival wave, as the director's
// DS2Survival_CurseFor names it for the wave survmusic has (the host's own, or what it sent), and
// only while that wave runs (survmusic state 2). Frail, Thick Skin, Poverty and Stasis Jam act here.
EscalationFn curseFn = nullptr;
volatile LONG curse = 0, frailPercent = 100, thickSkinPercent = 100, povertyPercent = 100, stasisJamPercent = 100;
// 0.191: curse levels. Every curse's share of the running wave's enemies (DS2Survival_CursePercents:
// [c] for curse c, [14] the wave curse's level, [15] the permanent curses); a curse acts on the
// enemies Picked for it (each machine its own share of the enemies it sees). The strengths above
// (Frail's, Thick Skin's, Stasis Jam's) are the settings, used for the picked enemies.
EscalationFn curseSharesFn = nullptr;
volatile LONG curseShare[16]{};
volatile LONG curseLootRefused = 0;
extern volatile LONG wave;   // below
// 0.1.3.271 (the user: "curses randomly cycle" in the campaign, "dont let them be permanent unless
// enabled"): [Curses] Campaign=1: while a story level runs, one random curse at a time acts on
// CampaignPercent of the enemies, a new one every CampaignMinutes (the usual card). Only the curses
// that work on enemies already there: Frail, Thick Skin, Drought, Poverty, Stasis Jam, Phantom,
// Miasma, Regeneration (their [Curses] weights; Horde, Twitchy, Play Time!, POP!, Hunted need the
// director's waves). With CampaignPermanent=1 a curse that came PermanentFromLevel times stays on
// (PermanentStartPercent, +PermanentStepPercent each time again, at most PermanentCapPercent);
// otherwise never. The host (or a solo game) picks; it tells its partners once a second (survnet
// kind 33, cursepick::Tick), so everybody has the same curse and, through cursepick, the same enemies.
// 0.1.3.272 (the user: "replace the curse cheat with options to set the level of each curse in a new
// tab called Gameplay", "and have it work in campaign"): the GAMEPLAY tab's level of each curse (0 the
// schedule's / the campaign cycle's, 1..10, survival_curses::kLevelOff never). Applied here to the
// shares in survival waves and in story levels; the host's (or a solo game's) own, a partner the
// host's (survnet kind 34, cursepick::Tick, once a second). The director gets them too (admin
// kCurseLevel) for the curses it runs itself (Horde, Twitchy, Play Time!, POP!, Hunted, Drought).
namespace curselevel {
volatile LONG level[14]{};
LONG fromHost[14]{};
DWORD receivedAt = 0;
SRWLOCK lock = SRWLOCK_INIT;
survival_curses::Config cfg;   // only its level numbers ([Curses] LevelBasePercent ..., campaigncurse::ReadSettings)
volatile LONG packets = 0;
LONG Get(int c) { return c > 0 && c < 14 ? InterlockedCompareExchange(&level[c], 0, 0) : 0; }
void Set(int c, int l) { if (c > 0 && c < 14) InterlockedExchange(&level[c], l < 0 || l > survival_curses::kLevelOff ? 0 : l); }
unsigned Percent(int c) { return survival_curses::PercentOfLevel(static_cast<int>(Get(c)), cfg); }
// For cursepick::Tick on the host: the levels as 14 bytes.
void Bytes(char* out) { for (int c = 0; c < 14; ++c) out[c] = static_cast<char>(Get(c)); }
// The receive thread on a partner.
void OnPacket(const char* text, size_t size) {
    if (size < 14) return;
    AcquireSRWLockExclusive(&lock);
    for (int c = 0; c < 14; ++c) fromHost[c] = static_cast<unsigned char>(text[c]);
    receivedAt = GetTickCount() | 1;
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&packets);
}
// From escalation::Tick: a partner takes the host's (none once they stop coming).
void Tick(DWORD now) {
    if (!network || IsHost()) return;
    LONG s[14]{};
    AcquireSRWLockShared(&lock);
    if (receivedAt && now - receivedAt < 5000) std::memcpy(s, fromHost, sizeof(s));
    ReleaseSRWLockShared(&lock);
    for (int c = 1; c < 14; ++c) {
        const LONG was = InterlockedExchange(&level[c], s[c]);
        if (was != s[c]) gate::Event("curse level: the host set %s to %ld", survival_curses::Name(c), s[c]);
    }
}
}  // namespace curselevel
namespace campaigncurse {
bool enabled = true, permanent = false;
unsigned minutes = 5, percent = 25, permFrom = 5, permStart = 5, permStep = 5, permCap = 50;
unsigned weights[14]{};
// 0.1.3.387 (the user: "a submenu for each curses and buffs to individualy set the likelyhood in
// campaign from 100% to 0% in incraments of 5"): [Curses] CampaignChance<Key>, 0 to 100 in steps of
// 5, set on the Extra page's Campaign Curses rows (extra_pages.inc). A turn draws its curse by the
// [Curses] weights as before (curses at 0 left out), then that curse comes with this chance; when
// it does not, the turn has no curse (the permanent ones stay). 100 is the old behaviour.
constexpr const char* kKeys[14] = {"", "Frail", "ThickSkin", "Drought", "Poverty", "StasisJam", "Horde", "Phantom", "Twitchy", "PlayTime", "Pop", "Hunted", "Miasma", "Regeneration"};
volatile LONG chance[14] = {100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100};
unsigned ChanceOf(int c) { return c > 0 && c < 14 ? static_cast<unsigned>(InterlockedCompareExchange(&chance[c], 0, 0)) : 0u; }
void SetChance(int c, unsigned pct) { if (c > 0 && c < 14) InterlockedExchange(&chance[c], static_cast<LONG>(pct > 100 ? 100 : pct / 5 * 5)); }
LONG frail = 200, thick = 50, jam = 25;
volatile LONG storyNow = 0;   // buffs::campaigndeaths::Tick: a story level runs (not the main menu)
// the state: [c] curse c's share now, [14] the curse of this turn, [15] the turn's number (the picks' seed)
LONG chosen[16]{};            // the host's or solo machine's own, kept while a load runs
volatile LONG share[16]{};    // what acts here (chosen, or the host's); all 0 outside a story level
SRWLOCK lock = SRWLOCK_INIT;
unsigned times[14]{};
DWORD switchAt = 0, receivedAt = 0;
LONG fromHost[16]{};
LONG shownTurn = 0;
// 0.1.3.388: the curse the last turn drew, whether its CampaignChance let it come or not. The next
// turn draws another one; chosen[14] is 0 after a turn whose chance said no, so it could not say.
int lastDrawn = 0;
uint32_t rng = 0;
volatile LONG turns = 0, packets = 0;
bool Fits(int c) {
    using namespace survival_curses;
    return c == kFrail || c == kThickSkin || c == kDrought || c == kPoverty || c == kStasisJam || c == kPhantom || c == kMiasma || c == kRegeneration;
}
bool Active() { return InterlockedCompareExchange(&share[14], 0, 0) > 0; }
LONG Seed() { return Active() ? InterlockedCompareExchange(&share[15], 0, 0) : 0; }
void ReadSettings(const std::string& file) {
    const char* f = file.c_str();
    auto num = [&](const char* key, int def, int lo, int hi) {
        const int v = static_cast<int>(GetPrivateProfileIntA("Curses", key, def, f));
        return static_cast<unsigned>(v < lo ? lo : v > hi ? hi : v);
    };
    enabled = num("Campaign", 1, 0, 1) != 0;
    curseAnnouncements = num("Announcements", 0, 0, 1) != 0;   // 0.1.3.464: Survival's and the campaign's curse boxes
    minutes = num("CampaignMinutes", 5, 1, 120);
    percent = num("CampaignPercent", 25, 1, 100);
    permanent = num("CampaignPermanent", 0, 0, 1) != 0;
    permFrom = num("PermanentFromLevel", 5, 2, 100);
    permStart = num("PermanentStartPercent", 5, 1, 100);
    permStep = num("PermanentStepPercent", 5, 0, 100);
    permCap = num("PermanentCapPercent", 50, 1, 100);
    for (int c = 1; c < 14; ++c) weights[c] = Fits(c) ? num(kKeys[c], c == survival_curses::kMiasma ? 0 : 1, 0, 100) : 0;
    for (int c = 1; c < 14; ++c) {
        char key[40];
        std::snprintf(key, sizeof(key), "CampaignChance%s", kKeys[c]);
        SetChance(c, Fits(c) ? num(key, 100, 0, 100) : 100);
    }
    frail = static_cast<LONG>(num("FrailDamage", 200, 100, 1000));
    thick = static_cast<LONG>(num("ThickSkinDamage", 50, 5, 100));
    jam = static_cast<LONG>(num("StasisJamPercent", 25, 0, 100));
    curselevel::cfg.levels = num("Levels", 1, 0, 1) != 0;   // 0.1.3.272: the GAMEPLAY tab's levels
    curselevel::cfg.levelBase = num("LevelBasePercent", 15, 1, 100);
    curselevel::cfg.levelStep = num("LevelStepPercent", 5, 0, 100);
    curselevel::cfg.permanentFrom = permFrom;
    curselevel::cfg.permanentStart = permStart;
    curselevel::cfg.permanentStep = permStep;
    curselevel::cfg.permanentCap = permCap;
    static bool logged = false;
    if (!logged) {
        logged = true;
        gate::Event("campaign curse: %s, a new one every %u min on %u%% of the enemies, permanent %s, curse boxes %s", enabled ? "on" : "off ([Curses] Campaign=0)", minutes, percent,
                    permanent ? "on (CampaignPermanent=1)" : "off", curseAnnouncements ? "on ([Curses] Announcements=1)" : "off ([Curses] Announcements=0)");
    }
}
// From the receive thread on a partner: the host's state.
void OnPacket(const char* text, size_t size) {
    if (size < sizeof(fromHost)) return;
    AcquireSRWLockExclusive(&lock);
    std::memcpy(fromHost, text, sizeof(fromHost));
    receivedAt = GetTickCount() | 1;
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&packets);
}
// For cursepick::HostTick: the state to send (false: no story level runs here).
bool StateToSend(LONG* out) {
    if (!enabled || !InterlockedCompareExchange(&storyNow, 0, 0)) return false;
    for (int i = 0; i < 16; ++i) out[i] = InterlockedCompareExchange(&share[i], 0, 0);
    return true;
}
void Publish(const LONG* s) { for (int i = 0; i < 16; ++i) InterlockedExchange(&share[i], s[i]); }
void Card(const LONG* s) {
    const int c = static_cast<int>(s[14]);
    if (!survival_curses::Valid(c)) return;
    if (!curseAnnouncements) {   // 0.1.3.464: no card ([Curses] Announcements=0); the curse itself is on
        if (InterlockedIncrement(&cursesUnannounced) <= 20)
            gate::Event("campaign curse: turn %ld: %s on %ld%% of the enemies, no card ([Curses] Announcements=0)", s[15], survival_curses::Name(c), s[c]);
        return;
    }
    char title[64], perm[200] = "";
    std::snprintf(title, sizeof(title), "%s %ld%%", survival_curses::Name(c), s[c]);
    buffs::QueueBox(title, survival_curses::Line(c), "CURSE", 4000);
    size_t used = 0;
    for (int i = 1; i < 14 && used < sizeof(perm); ++i)
        if (i != c && s[i] > 0) used += static_cast<size_t>(std::snprintf(perm + used, sizeof(perm) - used, "%s%s %ld%%", used ? ", " : "", survival_curses::Name(i), s[i]));
    if (perm[0]) buffs::QueueBox("PERMANENT CURSES", "THEY STAY ON", perm, 4000);
    const int list[1] = {c};
    buffs::curseicons::ShowOnCard(list, 1, 4300);
    gate::Event("campaign curse: turn %ld: %s on %ld%% of the enemies (%s)%s%s", s[15], survival_curses::Name(c), s[c], survival_curses::Line(c), perm[0] ? "; permanent: " : "", perm);
}
// Game thread, from escalation::Tick (every 500 ms).
void Tick(DWORD now) {
    static const LONG kNone[16]{};
    const bool story = enabled && InterlockedCompareExchange(&storyNow, 0, 0) != 0;
    if (!story) { Publish(kNone); return; }
    if (network && !IsHost()) {   // a partner: the host's, while it keeps coming
        LONG s[16]{};
        AcquireSRWLockShared(&lock);
        const bool fresh = receivedAt && now - receivedAt < 5000;
        if (fresh) std::memcpy(s, fromHost, sizeof(s));
        ReleaseSRWLockShared(&lock);
        Publish(s);
        if (fresh && s[15] && s[15] != shownTurn) { shownTurn = s[15]; Card(s); }
        return;
    }
    if (!switchAt || now - switchAt >= minutes * 60000u) {
        switchAt = now | 1;
        if (!rng) rng = (GetTickCount() * 2654435761u) | 1;
        // another curse than the last one drawn, if another one has a weight; 0.1.3.387: a curse
        // whose campaign chance is 0 is left out; 0.1.3.388: "the last one" is the last one drawn,
        // also when its campaign chance said no (survival_curses::DrawAvoiding)
        unsigned w[14]{};
        unsigned total = 0;
        for (int c = 1; c < 14; ++c) { w[c] = ChanceOf(c) ? weights[c] : 0u; total += w[c]; }
        int pick = 0;
        if (total) {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            pick = survival_curses::DrawAvoiding(w, lastDrawn, rng);
            if (pick) lastDrawn = pick;
        }
        bool missed = false;
        if (pick) {   // 0.1.3.387: then its campaign chance
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            if (rng % 100u >= ChanceOf(pick)) {
                missed = true;
                gate::Event("campaign curse: turn %ld: %s drawn, its CampaignChance %u%% said no: no curse this turn", chosen[15] + 1,
                            survival_curses::Name(pick), ChanceOf(pick));
                LONG s[16]{};
                for (int c = 1; c < 14; ++c)
                    if (permanent && times[c] >= permFrom) s[c] = static_cast<LONG>(std::min(permCap, permStart + permStep * (times[c] - permFrom)));
                s[15] = chosen[15] + 1;
                std::memcpy(chosen, s, sizeof(chosen));
                pick = 0;
            }
        }
        if (pick) {
            ++times[pick];
            LONG s[16]{};
            for (int c = 1; c < 14; ++c)
                if (permanent && times[c] >= permFrom) s[c] = static_cast<LONG>(std::min(permCap, permStart + permStep * (times[c] - permFrom)));
            s[pick] = std::max<LONG>(s[pick], static_cast<LONG>(percent));
            s[14] = pick;
            s[15] = chosen[15] + 1;
            std::memcpy(chosen, s, sizeof(chosen));
            InterlockedIncrement(&turns);
        } else if (!total && !missed) {
            static bool told = false;
            if (!told) { told = true; gate::Event("campaign curse: no curse that fits the campaign has a weight in [Curses] (or every one's CampaignChance is 0): none"); }
        }
    }
    Publish(chosen);
    if (chosen[15] && chosen[15] != shownTurn) { shownTurn = chosen[15]; Card(chosen); }
}
}  // namespace campaigncurse
LONG Share(int c) { return c > 0 && c < 14 ? InterlockedCompareExchange(&curseShare[c], 0, 0) : 0; }
bool Picked(uint32_t entity, int c) {
    const LONG pct = Share(c);
    if (!entity || pct <= 0) return false;
    // 0.192: a partner takes the host's picks (cursepick), while it has a fresh list of them
    if (network && !IsHost()) {
        const int host = cursepick::ClientPicked(entity, c);
        if (host >= 0) return host != 0;
    }
    const LONG turn = campaigncurse::Seed();   // 0.1.3.271: the campaign curse's turn (no wave there)
    const unsigned seed = turn > 0 ? 0x40000000u + static_cast<unsigned>(turn) : static_cast<unsigned>(InterlockedCompareExchange(&wave, 0, 0));
    return survival_curses::Picked(entity, c, seed, static_cast<unsigned>(pct));
}
// An enemy from a damage's attacker SafePtr (+0x80; the entity or its +0x10).
uint32_t AttackerEnemy(const void* damage) {
    uint32_t attacker = 0;
    if (!damage || !Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &attacker, 4) || attacker < 0x10010) return 0;
    for (const uint32_t who : {attacker - 0x10, attacker}) {
        uint32_t v = 0;
        if (Read(who, &v, 4) && bot_sense::KindOf(v) != coop_bot::EnemyKind::Unknown) return who;
    }
    return 0;
}
volatile LONG curseHitsFrail = 0, curseHitsThick = 0, curseStasisCut = 0, curseNotices = 0;
LONG curseShown = 0, curseShownWave = 0;
DWORD lookedAt = 0, polledAt = 0;
volatile LONG wave = 0, level = 0, botDamagePercent = 100, pricePercent = 100, bossResistPercent = 0, enhancedPercent = 0;
volatile LONG botHitsScaled = 0, bossStasisCut = 0, changes = 0;
constexpr uint32_t kHunterVtableRva = 0x176EAD8, kBruteVtableRva = 0x176D428;

void Tick(DWORD now) {
    if (now - polledAt < 500) return;
    polledAt = now;
    if (!escalationFn && now - lookedAt > 5000) {
        lookedAt = now;
        if (const HMODULE observer = ds2coop::PartnerModule("DS2RandomizerObserver.asi")) {
            escalationFn = reinterpret_cast<EscalationFn>(GetProcAddress(observer, "DS2Survival_EscalationFor"));
            curseFn = reinterpret_cast<EscalationFn>(GetProcAddress(observer, "DS2Survival_CurseFor"));
            curseSharesFn = reinterpret_cast<EscalationFn>(GetProcAddress(observer, "DS2Survival_CursePercents"));
            pauseFn = reinterpret_cast<PauseFn>(GetProcAddress(observer, "DS2Survival_PauseSeconds"));
            enemiesFn = reinterpret_cast<PauseFn>(GetProcAddress(observer, "DS2Survival_WaveEnemies"));
            armFn = reinterpret_cast<ArmFn>(GetProcAddress(observer, "DS2Survival_ArmLeftMs"));
            breakFn = reinterpret_cast<ArmFn>(GetProcAddress(observer, "DS2Survival_BreakLeftMs"));
            if (escalationFn) gate::Event("escalation: the air timer's break countdown %s", breakFn ? "from the director's clock (stands while paused)" : "by the wall clock (DS2Survival_BreakLeftMs missing)");
        }
    }
    const LONG w = mpmap::visit.phase == coop_mpmap::Phase::Arrived || arena::RunningNow() ? InterlockedCompareExchange(&survmusic::wave, 0, 0) : 0;
    int out[5] = {0, 100, 100, 0, 0};
    if (escalationFn && w > 0) escalationFn(static_cast<int>(w), out, 5);
    // both stored every poll: a short-circuit left the wave a poll behind a level change
    const bool levelChanged = InterlockedExchange(&level, out[0]) != out[0];
    const bool waveChanged = InterlockedExchange(&wave, w) != w;
    if (levelChanged || waveChanged) {
        if (InterlockedIncrement(&changes) <= 60 && out[0])
            gate::Event("escalation wave %ld level %d: bot damage %d%% prices %d%% boss stasis resist %d%% enhanced %d%%", w, out[0], out[1], out[2], out[3], out[4]);
    }
    InterlockedExchange(&botDamagePercent, out[1]);
    InterlockedExchange(&pricePercent, out[2]);
    InterlockedExchange(&bossResistPercent, out[3]);
    InterlockedExchange(&enhancedPercent, out[4]);
    // the curse: while a survival wave runs
    int c[5] = {0, 100, 100, 100, 100};
    const bool waveRuns = InterlockedCompareExchange(&survmusic::state, 0, 0) == 2;
    if (curseFn && w > 0 && waveRuns) curseFn(static_cast<int>(w), c, 5);
    if (!survival_curses::Valid(c[0])) c[0] = 0;
    int shares[20]{};   // [16..19]: the wave's own curses (0.193: several)
    if (curseSharesFn && w > 0 && waveRuns) curseSharesFn(static_cast<int>(w), shares, 20);
    else if (!curseSharesFn && survival_curses::Valid(c[0])) shares[c[0]] = 100;   // an older director: the whole wave
    // 0.1.3.271: outside a survival wave, in a story level: the campaign curse
    campaigncurse::Tick(now);
    curselevel::Tick(now);
    const bool inWave = w > 0 && waveRuns, story = InterlockedCompareExchange(&campaigncurse::storyNow, 0, 0) != 0;
    if (!inWave && campaigncurse::Active()) {
        for (int i = 0; i < 14; ++i) shares[i] = static_cast<int>(InterlockedCompareExchange(&campaigncurse::share[i], 0, 0));
        shares[14] = shares[15] = 0;
    }
    // 0.1.3.272: the GAMEPLAY tab's levels, in a survival wave and in a story level
    if (inWave || story)
        for (int k = 1; k < 14; ++k)
            if (curselevel::Get(k)) shares[k] = static_cast<int>(curselevel::Percent(k));
    if (!inWave && story) {   // the strengths (the director names them only in a wave)
        c[1] = static_cast<int>(campaigncurse::frail);
        c[2] = static_cast<int>(campaigncurse::thick);
        c[4] = static_cast<int>(campaigncurse::jam);
    }
    for (int i = 0; i < 16; ++i) InterlockedExchange(&curseShare[i], shares[i]);
    // the strengths always (0.191): who they act on is the pick
    InterlockedExchange(&frailPercent, c[1] > 0 ? c[1] : 100);
    InterlockedExchange(&thickSkinPercent, c[2] > 0 ? c[2] : 100);
    InterlockedExchange(&povertyPercent, c[3] > 0 ? c[3] : 100);
    InterlockedExchange(&stasisJamPercent, c[4] > 0 ? c[4] : 100);
    InterlockedExchange(&curse, c[0]);
    // the round: its start (with its curse) and its end, each on a card
    const LONG st = InterlockedCompareExchange(&survmusic::state, 0, 0);
    if (st != roundState || (st == 2 && w != roundWave)) {
        const LONG was = roundState, wasWave = roundWave;
        roundState = st;
        roundWave = w;
        const DWORD at = GetTickCount();
        if (st == 2 && w > 0) {
            buffs::KillWaveStart(w);
            buffs::RoundStartHands();   // a gun in his hands for the wave
            char title[64], body[64];
            const int enemies = enemiesFn ? enemiesFn(static_cast<int>(w)) : 0;
            char count[24] = "";
            if (enemies > 0) std::snprintf(count, sizeof(count), "%d ENEMIES", enemies);
            else std::snprintf(count, sizeof(count), "%s", "THEY ARE COMING");
            buffs::QueueClear();   // 0.1.3.232: a wave's boxes replace any still waiting
            if (c[0] && !curseAnnouncements) {
                // 0.1.3.464 ([Curses] Announcements=0): the wave's box alone, as for a wave with no curse
                std::snprintf(title, sizeof(title), "WAVE %ld", w);
                buffs::QueueBox(title, count, "", 4000);
                InterlockedIncrement(&cursesUnannounced);
                gate::Event("curse: wave %ld is cursed: %s level %d, %d%% of the enemies, no box ([Curses] Announcements=0)", w, survival_curses::Name(c[0]), shares[14], shares[c[0]]);
            } else if (c[0]) {
                // 0.1.3.232 (the user): the wave's box, then a box of its own for each of its curses, one
                // after the other: its name, level and share, and what it does
                std::snprintf(title, sizeof(title), "WAVE %ld", w);
                int own = 0;
                int list[4]{};
                for (int i = 16; i < 20; ++i)
                    if (survival_curses::Valid(shares[i])) list[own++] = shares[i];
                if (!own) list[own++] = c[0];
                std::snprintf(body, sizeof(body), "%s - %d CURSE%s", count, own, own > 1 ? "S" : "");
                buffs::QueueBox(title, body, "", 3000);
                DWORD total = 3300;
                char names[160] = "";
                size_t used = 0;
                for (int i = 0; i < own; ++i) {
                    const int k = list[i];
                    // the game's box shows two short lines (title, body): the name with its level and
                    // share on top, what it does below
                    char ct[64];
                    if (shares[14] > 0 && own == 1)
                        std::snprintf(ct, sizeof(ct), "%s LV%d %d%%%s", survival_curses::Name(k), shares[14], shares[k], shares[14] >= 5 ? " FOR GOOD" : "");
                    else std::snprintf(ct, sizeof(ct), "%s %d%%", survival_curses::Name(k), shares[k]);
                    char cf[24];
                    std::snprintf(cf, sizeof(cf), "CURSE %d OF %d", i + 1, own);
                    buffs::QueueBox(ct, survival_curses::Line(k), cf, 4000);
                    total += 4300;
                    if (used < sizeof(names)) used += static_cast<size_t>(std::snprintf(names + used, sizeof(names) - used, "%s%s %d%%", used ? ", " : "", survival_curses::Name(k), shares[k]));
                }
                buffs::curseicons::ShowOnCard(list, own, total);   // 0.200: their icons under the boxes
                gate::Event("curse: wave %ld has %d curse(s), a box each: %s", w, own, names);
                InterlockedIncrement(&curseNotices);
                gate::Event("curse: wave %ld is cursed: %s level %d, %d%% of the enemies (%s)", w, survival_curses::Name(c[0]), shares[14], shares[c[0]], survival_curses::Line(c[0]));
                curseShown = c[0];
                curseShownWave = w;
            } else {
                std::snprintf(title, sizeof(title), "WAVE %ld", w);
                buffs::QueueBox(title, count, "", 4000);
            }
            if (shares[15] > 0) {
                char perm[200] = "";
                size_t used = 0;
                for (int i = 1; i < 14 && used < sizeof(perm); ++i)
                    if (shares[i] > 0 && i != c[0]) used += static_cast<size_t>(std::snprintf(perm + used, sizeof(perm) - used, "%s%s %d%%", used ? ", " : "", survival_curses::Name(i), shares[i]));
                gate::Event("curse: wave %ld permanent curses: %s", w, perm[0] ? perm : "(only the wave's own)");
                if (perm[0] && curseAnnouncements) buffs::QueueBox("PERMANENT CURSES", "THEY GO ON EVERY WAVE", perm, 4000);   // 0.1.3.232: after the wave's own
            }
            InterlockedIncrement(&roundCards);
            breakStartedAt = 0;
        } else if (st == 1 && was != 1) {
            armSeenAt = at;   // a run arms: the first wave's countdown (NextWaveLeftMs)
        } else if (st == 3 && was == 2) {
            const int pause = pauseFn && w > 0 ? pauseFn(static_cast<int>(w)) : 0;
            breakStartedAt = at;
            breakMs = pause > 0 ? static_cast<DWORD>(pause) * 1000u : 0;
            // the power-ups run on through the break (26.11.); the air meter counts the break down meanwhile
            char kills[160];
            buffs::KillWaveEnd(w, kills, sizeof(kills));   // the log and DS2KillStats.txt
            buffs::WaveStatsEnd(w);                          // the box: one stat of the wave, in 1.5 s
            InterlockedIncrement(&roundCards);
            gate::Event("round: wave %ld cleared, a break of %d s (the power-ups run on)", w, pause);
        } else if (st == 4 && was != 4) {
            buffs::EndRound(at);
            breakStartedAt = 0;
            char title[64], kills[160];
            const LONG reached = w > wasWave ? w : wasWave;
            buffs::KillRunEnd(reached, kills, sizeof(kills));
            std::snprintf(title, sizeof(title), "RUN OVER  -  WAVE %ld", reached);
            // the box holds two short lines: the kill count there, the whole breakdown on the card
            char total[48] = "";
            std::snprintf(total, sizeof(total), "%s", kills);
            if (char* colon = std::strchr(total, ':')) *colon = 0;
            for (char* q = total; *q; ++q) if (*q >= 'a' && *q <= 'z') *q = static_cast<char>(*q - 32);
            buffs::ShowBox(title, total, kills, 8000);
        }
    }
    if (!c[0]) { curseShown = 0; curseShownWave = 0; }
}
// From the health hooks' outer call: Frail (this Isaac takes more), Thick Skin (a player's hit on
// anything else does less).
float CurseHitFactor(const void* damage, uint32_t component) {
    // 0.191: Frail: a hit on this Isaac from an enemy of Frail's share; Thick Skin: a player's hit on
    // an enemy of Thick Skin's share
    if (!damage || (Share(survival_curses::kFrail) <= 0 && Share(survival_curses::kThickSkin) <= 0)) return 1.0f;
    uint32_t owner = 0, vtable = 0, attacker = 0;
    if (!Read(component + hits::kComponentOwner, &owner, 4) || !owner) return 1.0f;
    if (owner == LocalCampaignPlayer()) {
        const uint32_t enemy = AttackerEnemy(damage);
        if (!enemy || !Picked(enemy, survival_curses::kFrail)) return 1.0f;
        InterlockedIncrement(&curseHitsFrail);
        return static_cast<float>(InterlockedCompareExchange(&frailPercent, 0, 0)) / 100.0f;
    }
    if (Read(owner, &vtable, 4) && vtable == base + placement::kPlayerPrimaryVtableRva) return 1.0f;
    if (!Picked(owner, survival_curses::kThickSkin)) return 1.0f;
    Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &attacker, 4);
    bool byPlayer = false;
    for (const uint32_t who : {attacker, attacker - 0x10}) {
        uint32_t v = 0;
        if (attacker >= 0x10010 && Read(who, &v, 4) && v == base + placement::kPlayerPrimaryVtableRva) byPlayer = true;
    }
    if (!byPlayer) return 1.0f;
    InterlockedIncrement(&curseHitsThick);
    return static_cast<float>(InterlockedCompareExchange(&thickSkinPercent, 0, 0)) / 100.0f;
}

bool PovertyRefuses(uint32_t npc) {
    if (!npc || !Picked(npc, survival_curses::kPoverty)) return false;
    if (InterlockedIncrement(&curseLootRefused) <= 20) gate::Event("curse: POVERTY: enemy %08X leaves no loot", npc);
    return true;
}
// From the health hooks' outer call: below 1 for a bot's hit on anything that is not a Player.
float BotHitFactor(const void* damage, uint32_t component) {
    const LONG percent = InterlockedCompareExchange(&botDamagePercent, 0, 0);
    if (percent >= 100 || !damage || !bot::BotBehind(damage)) return 1.0f;
    uint32_t owner = 0, vtable = 0;
    if (!Read(component + hits::kComponentOwner, &owner, 4) || !owner || !Read(owner, &vtable, 4) || vtable == base + placement::kPlayerPrimaryVtableRva) return 1.0f;
    InterlockedIncrement(&botHitsScaled);
    return static_cast<float>(percent < 0 ? 0 : percent) / 100.0f;
}
// From the stasis hook: what is left of a stasis on this entity.
float BossStasisFactor(uint32_t entity);   // below
float StasisFactor(uint32_t entity) {
    // [Curses] Stasis Jam: on every enemy (a player keeps his stasis as it was)
    const LONG jam = InterlockedCompareExchange(&stasisJamPercent, 0, 0);
    float jamFactor = 1.0f;
    if (jam != 100 && entity && Picked(entity, survival_curses::kStasisJam)) {   // 0.191: its share
        uint32_t v = 0;
        if (Read(entity, &v, 4) && v != base + placement::kPlayerPrimaryVtableRva) {
            jamFactor = static_cast<float>(jam < 0 ? 0 : jam) / 100.0f;
            InterlockedIncrement(&curseStasisCut);
        }
    }
    return jamFactor * BossStasisFactor(entity);
}
float BossStasisFactor(uint32_t entity) {
    const LONG resist = InterlockedCompareExchange(&bossResistPercent, 0, 0);
    uint32_t vtable = 0;
    if (resist <= 0 || !entity || !Read(entity, &vtable, 4) || (vtable != base + kHunterVtableRva && vtable != base + kBruteVtableRva)) return 1.0f;
    if (InterlockedIncrement(&bossStasisCut) <= 30) gate::Event("escalation: stasis on the boss %08X cut by %ld%%", entity, resist);
    return 1.0f - static_cast<float>(resist > 100 ? 100 : resist) / 100.0f;
}
// 0.1.3.230: the human players in the game, this one included (a partner counts while its state
// came in the last 2 s; bots are no peers); the store's price by how many play ([Shop] PricePercent1..4)
unsigned HumansNow() {
    if (!network) return 1;
    const DWORD now = GetTickCount();
    unsigned n = 1;
    for (unsigned i = 0; i < coop_peers::kMaxPeers; ++i)
        if (peerTable.peers[i].used && peerTable.peers[i].token && peerRuntime[i].lastState && now - peerRuntime[i].lastState <= 2000) ++n;
    return n;
}
unsigned PricePercent() {
    const LONG percent = InterlockedCompareExchange(&pricePercent, 0, 0);
    const unsigned base_ = percent > 0 ? static_cast<unsigned>(percent) : 100u;   // 0.191: Poverty is per enemy now (drops::OnDropItem)
    const unsigned humans = HumansNow(), players = coop_shop::PlayersPricePercent(humans, shop::playersPrice);
    static unsigned lastHumans = 0;
    if (humans != lastHumans) {
        lastHumans = humans;
        gate::Event("store prices: %u player(s): %u%% of the price (escalation %u%%)", humans, players, base_);
    }
    return (base_ * players + 50) / 100;
}

// The bot hit scaling needs the health hooks and the boss resistance the stasis
// hook; both come with other modules, and are laid here when those are off.
void Install(FILE* log) {
    const bool health = hits::InstallHealthHooks(log, "the bots' damage escalation is off");
    bool stasis = static_cast<bool>(bot::stasisEntityHook);
    if (!stasis) {
        static const unsigned char kStasisEntity[] = {0x53, 0x8B, 0xD9, 0xF3, 0x0F, 0x10, 0x43, 0x58, 0x0F, 0x2F, 0x44, 0x24, 0x0C, 0x56, 0x76, 0x06};
        stasis = hook_site::Install(log, "escalation StasisManager::StasisEntityInternal", base + bot::kStasisInternalRva, kStasisEntity, sizeof(kStasisEntity),
                                    reinterpret_cast<void*>(bot::OnStasisEntity), bot::stasisEntityHook);
    }
    std::fprintf(log, "escalation health_hooks=%d stasis_hook=%d (factors from DS2Survival_EscalationFor, wave from survmusic)\n", health ? 1 : 0, stasis ? 1 : 0);
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = level * 7 + botHitsScaled + bossStasisCut * 3 + curse * 1000 + curseHitsFrail / 10 + curseHitsThick / 10 + curseStasisCut * 11 + curseNotices * 13;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "escalation wave=%ld level=%ld bot_damage=%ld%% prices=%ld%% boss_stasis_resist=%ld%% enhanced=%ld%% bot_hits_scaled=%ld boss_stasis_cut=%ld fn=%d\n",
                 InterlockedCompareExchange(&wave, 0, 0), InterlockedCompareExchange(&level, 0, 0), InterlockedCompareExchange(&botDamagePercent, 0, 0),
                 InterlockedCompareExchange(&pricePercent, 0, 0), InterlockedCompareExchange(&bossResistPercent, 0, 0),
                 InterlockedCompareExchange(&enhancedPercent, 0, 0), InterlockedCompareExchange(&botHitsScaled, 0, 0),
                 InterlockedCompareExchange(&bossStasisCut, 0, 0), escalationFn ? 1 : 0);
    std::fprintf(log, "curse now=%s frail=%ld%% thick_skin=%ld%% poverty=%ld%% stasis_jam=%ld%% | hits frail=%ld thick=%ld stasis_cut=%ld notices=%ld fn=%d\n",
                 survival_curses::Valid(curse) ? survival_curses::Name(curse) : "none", frailPercent, thickSkinPercent, povertyPercent, stasisJamPercent, curseHitsFrail,
                 curseHitsThick, curseStasisCut, curseNotices, curseFn ? 1 : 0);
}
}  // namespace escalation
