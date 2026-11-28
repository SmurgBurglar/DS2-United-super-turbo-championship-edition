// Dead Space 2 United by Richard Hafer.
// Power-up drops ([Buffs] in DS2Survival.ini): src/survival_buffs.h and its settings.
#include <cassert>
#include <cstdio>
#include <string>
#include "../src/survival.h"

using namespace survival_buffs;

static void Names() {
    for (int b = kMaxAmmo; b < kBuffEnd; ++b) {
        assert(Valid(b) && std::string(Name(b)) != "?" && Line(b)[0] && (Color(b) >> 24) == 0xFF);
        assert(std::string(Name(b)).size() < 24);   // fits a mark's text
    }
    assert(!Valid(0) && !Valid(kBuffEnd) && !Valid(-1));
    assert(Timed(kDoublePoints) && Timed(kInvulnerable) && Timed(kBerserk) && Timed(kMaxAmmo) && Timed(kNuke));   // kMaxAmmo: Endless Mag now
    assert(Shields(kInvulnerable) && !Shields(kBerserk) && !Shields(kDoublePoints));
    assert(Personal(kHandCannon) && Personal(kBerserk) && !Personal(kInvulnerable));
    std::printf("names ok\n");
}

static void Drops() {
    Config c;
    assert(DropDue(c, 2.9f, 1000, 0, 0));
    assert(!DropDue(c, 3.0f, 1000, 0, 0));
    assert(!DropDue(c, 0.0f, 1000, 0, c.maxOnMap));                 // two standing already
    assert(!DropDue(c, 0.0f, 1000 + 19999, 1000, 0));              // cooldown
    assert(DropDue(c, 0.0f, 1000 + 20000, 1000, 0));
    assert(DropDue(c, 0.0f, 0xFFFFF000u + 20000u, 0xFFFFF000u, 0));  // across the wrap
    Config off = c;
    off.enabled = false;
    assert(!DropDue(off, 0.0f, 1000, 0, 0));
    off = c;
    off.dropPercent = 0.0f;
    assert(!DropDue(off, 0.0f, 1000, 0, 0));
    // weighted pick: 2 2 3 0 2 2 2 0 2 2 of 17 (Super Stasis in the Nuke's slot; Invulnerable off by default; the Power Node never)
    unsigned seen[kBuffEnd]{};
    for (unsigned r = 0; r < 17; ++r) ++seen[Pick(c, r)];
    assert(seen[kCloak] == 2 && Timed(kCloak) && Personal(kCloak));
    assert(seen[kChaos] == 2 && seen[kPowerNode] == 0 && Timed(kChaos) && !Personal(kChaos));   // everyone's
    assert(seen[kMaxAmmo] == 2 && seen[kNuke] == 2 && seen[kDoublePoints] == 3 && seen[kInvulnerable] == 0 && seen[kBerserk] == 2 && seen[kHandCannon] == 2 &&
           seen[kSuperKinesis] == 2);
    assert(Personal(kSuperKinesis) && Timed(kSuperKinesis) && !Shields(kSuperKinesis));
    // Versus: no Hand Cannon
    const unsigned noCannon = ((1u << kBuffCount) - 1u) & ~(1u << (kHandCannon - 1));
    for (unsigned r = 0; r < 1000; ++r) assert(Pick(c, r, noCannon) != kHandCannon);
    Config noBerserk = c;
    noBerserk.weights[kBerserk - 1] = 0;         // [Buffs] Berserk=0
    for (unsigned r = 0; r < 1000; ++r) assert(Pick(noBerserk, r) != kBerserk);
    // a mode without points: Double Points masked out
    const unsigned noPoints = 0x1Fu & ~(1u << (kDoublePoints - 1));
    for (unsigned r = 0; r < 100; ++r) assert(Pick(c, r, noPoints) != kDoublePoints && Pick(c, r, noPoints) != kNone);
    Config none = c;
    for (auto& w : none.weights) w = 0;
    assert(Pick(none, 5) == kNone);
    std::printf("drops ok\n");
}

static void Pickup() {
    Config c;
    Drop d;
    d.buff = kNuke;
    d.pos[0] = 10; d.pos[1] = 0; d.pos[2] = 10;
    d.bornAt = 1000;
    const float on[3] = {10.5f, 0.2f, 11.0f}, edge[3] = {11.55f, 0, 10}, off[3] = {11.7f, 0, 10}, above[3] = {10, 2.5f, 10};
    assert(Takes(c, d, on) && Takes(c, d, edge) && !Takes(c, d, off) && !Takes(c, d, above));
    assert(!Expired(c, d, 1000 + 29999) && Expired(c, d, 1000 + 30000));
    std::printf("pickup ok\n");
}

static void Timers() {
    Active a;
    assert(!a.On(kInvulnerable, 0));
    a.Start(kInvulnerable, 1000, 30000);
    assert(a.On(kInvulnerable, 30999) && !a.On(kInvulnerable, 31001) && a.LeftMs(kInvulnerable, 11000) == 20001);
    a.Start(kInvulnerable, 20000, 30000);                         // taken again: the time starts again
    assert(a.On(kInvulnerable, 49000));
    a.Start(kInvulnerable, 21000, 5000);                          // never shorter
    assert(a.On(kInvulnerable, 49000));
    assert(!a.On(kBerserk, 21000));
    a.Start(kBerserk, 0xFFFFF000u, 30000);                        // across the wrap
    assert(a.On(kBerserk, 0xFFFFF000u + 29000u) && !a.On(kBerserk, 0xFFFFF000u + 30002u));
    a.Start(99, 0, 1000);
    a.Clear();
    assert(!a.On(kInvulnerable, 21000) && !a.On(kBerserk, 0xFFFFF000u + 1u));
    // the rows on the screen: the timed buffs that run, longest left first, with their full length
    Active r;
    TimerRow rows[8];
    assert(Timers(r, 1000, rows, 8) == 0);
    r.Start(kDoublePoints, 1000, 20000);
    r.Start(kInvulnerable, 2000, 30000);
    r.Start(kPowerNode, 2000, 30000);                             // not timed: no row
    int n = Timers(r, 5000, rows, 8);
    assert(n == 2 && rows[0].buff == kInvulnerable && rows[0].leftMs == 27001 && rows[0].totalMs == 30000);
    assert(rows[1].buff == kDoublePoints && rows[1].leftMs == 16001 && rows[1].totalMs == 20000);
    assert(Timers(r, 5000, rows, 1) == 1 && rows[0].buff == kInvulnerable);   // the cap
    r.Start(kDoublePoints, 6000, 40000);                          // taken again: a new full bar
    n = Timers(r, 6000, rows, 8);
    // (an end time keeps its lowest bit set: read at the start, a run shows 1 ms over its length)
    assert(n == 2 && rows[0].buff == kDoublePoints && rows[0].totalMs - 40000 <= 1 && rows[0].leftMs <= rows[0].totalMs);
    r.Start(kDoublePoints, 7000, 1000);                           // shorter: the run and its bar stay
    assert(Timers(r, 7000, rows, 8) == 2 && rows[0].totalMs - 40000 <= 1);
    assert(Timers(r, 60000, rows, 8) == 0);                       // all over
    r.Start(kInvulnerable, 61000, 10000);                         // after it ran out: a fresh one
    assert(Timers(r, 62000, rows, 8) == 1 && rows[0].totalMs == 10000 && rows[0].leftMs == 9001);
    std::printf("timers ok\n");
}

static void Wires() {
    MarksWire w;
    w.count = 2;
    w.items[0] = {{1, 2, 3}, kNuke};
    w.items[1] = {{4, 5, 6}, kBerserk};
    assert(Valid(w) && sizeof(MarksWire) <= 140);
    MarksWire bad = w;
    bad.count = kMaxDrops + 1;
    assert(!Valid(bad));
    bad = w;
    bad.items[1].buff = kBuffEnd;   // past the last power-up
    assert(!Valid(bad));
    bad = w;
    bad.items[0].pos[1] = 0.0f / 0.0f;
    assert(!Valid(bad));
    ActivationWire a{kInvulnerable, 30000};
    assert(Valid(a) && !Valid(ActivationWire{0, 1}) && !Valid(ActivationWire{kNuke, -1}) && !Valid(ActivationWire{kNuke, 700000}));
    // a personal buff names its taker, a team buff never does
    assert(Valid(ActivationWire{kHandCannon, 30000, 0}) && Valid(ActivationWire{kHandCannon, 30000, 3}));
    assert(!Valid(ActivationWire{kHandCannon, 30000, -1}) && !Valid(ActivationWire{kHandCannon, 30000, 16}) && !Valid(ActivationWire{kNuke, 0, 2}));
    assert(Personal(kHandCannon) && !Personal(kMaxAmmo) && Timed(kHandCannon) && !Shields(kHandCannon));
    assert(Valid(ActivationWire{kBerserk, 30000, 1}) && !Valid(ActivationWire{kBerserk, 30000, -1}));
    assert(AppliesHere(kHandCannon, 2, 2) && !AppliesHere(kHandCannon, 2, 0) && AppliesHere(kNuke, -1, 0) && AppliesHere(kNuke, -1, 5));
    std::printf("wires ok\n");
}

static void Inputs() {
    unsigned char mouse[20] = {};
    mouse[12] = 0x80; mouse[13] = 0x80;          // both buttons down
    assert(MuteAimMouse(mouse, 16) && mouse[13] == 0 && mouse[12] == 0x80);   // the left (attack) button stays
    assert(!MuteAimMouse(mouse, 20));
    unsigned char keyboard[256] = {};
    keyboard[13] = 0x80;
    assert(!MuteAimMouse(keyboard, 256) && keyboard[13] == 0x80);             // a keyboard is not a mouse
    // DIDEVICEOBJECTDATA x3: right down, left down, right up
    uint32_t events[3][5] = {{13, 0x80, 0, 0, 0}, {12, 0x80, 0, 0, 0}, {13, 0, 0, 0, 0}};
    assert(MuteAimEvents(events, 20, 3) == 1 && events[0][1] == 0 && events[1][1] == 0x80 && events[2][1] == 0);
    unsigned char pad[16] = {};
    pad[6] = 255; pad[7] = 200;                  // left trigger (aim), right trigger (fire)
    assert(MuteAimPad(pad) && pad[6] == 0 && pad[7] == 200);
    std::printf("inputs ok\n");
}

static void Melee() {
    // a punch or stomp: the player's own body, no gun bit
    assert(MeleeHit(true, 0));
    assert(MeleeHit(true, 0x10));                 // a low bit that names no gun
    // a shot: a gun bit, whoever the attacker is (a hitscan gun names the player himself)
    for (uint32_t bit = 0x20; bit <= 0x8000; bit <<= 1) assert(!MeleeHit(true, bit) && !MeleeHit(false, bit));
    // a thrown object, a mine, a barrel, a bot: not a human's body
    assert(!MeleeHit(false, 0));
    assert(MeleeHit(true, 0x21) && !MeleeHit(false, 0x21) && !MeleeHit(true, 0x22));   // a swing with the cutter; its shot is not
    {
        uint32_t until = 31000, total = 30000;
        Extend(until, total, 10000, 2000);
        assert(until == 33000 && total == 32000);
        Extend(until, total, 40000, 2000);   // over: nothing
        assert(until == 33000);
    }
    MeleeKills k;
    k.Note(0x1000, 5000);
    assert(k.Was(0x1000, 5000) && k.Was(0x1000, 8000) && !k.Was(0x1000, 8001) && !k.Was(0x2000, 5000) && !k.Was(0, 5000));
    for (uint32_t e = 1; e <= MeleeKills::kSlots; ++e) k.Note(0x5000 + e, 6000);   // the ring wraps: the oldest goes
    assert(!k.Was(0x1000, 6000) && k.Was(0x5000 + MeleeKills::kSlots, 6000));
    k.Note(0x7000, 0);                                                         // tick count 0 still counts
    assert(k.Was(0x7000, 100));
    std::printf("melee ok\n");
}

static void Settings() {
    survival::Config c = survival::ParseConfig("[Survival]\nEnabled=1\n[Wave1]\nEnemies=Slasher*2\n");
    assert(c.buffs.enabled && c.buffs.dropPercent == 3.0f && c.buffs.cooldownMs == 20000 && c.buffs.maxOnMap == 2 && c.buffs.weights[kBerserk - 1] == 2 &&
           !c.buffs.meleeOnly && c.buffs.weights[kHandCannon - 1] == 2 && c.buffs.handCannonMs == 30000 && c.buffs.berserkMelee == 8.0f &&
           c.buffs.meleeDropBoost == 3.0f);
    c = survival::ParseConfig("[Survival]\nEnabled=1\n[Wave1]\nEnemies=Slasher*2\n[Buffs]\nBerserkMeleeDamage=6\nMeleeDropBoost=50\n");
    assert(c.buffs.berserkMelee == 6.0f && c.buffs.meleeDropBoost == 20.0f);
    c = survival::ParseConfig("[Survival]\nEnabled=1\n[Wave1]\nEnemies=Slasher*2\n[Buffs]\nHandCannon=9\nHandCannonSeconds=45\n");
    assert(c.buffs.weights[kHandCannon - 1] == 9 && c.buffs.handCannonMs == 45000);
    c = survival::ParseConfig("[Survival]\nEnabled=1\n[Wave1]\nEnemies=Slasher*2\n[Buffs]\nDropChance=12.5\nBerserk=7\nSuperStasis=0\nMaxOnMap=99\nVersus=1\nMeleeOnly=1\n");
    assert(c.buffs.meleeOnly && c.buffs.dropPercent == 12.5f && c.buffs.weights[kBerserk - 1] == 7 && c.buffs.weights[kNuke - 1] == 0 && c.buffs.maxOnMap == kMaxDrops && c.buffs.versus);
    c = survival::ParseConfig("[Survival]\nEnabled=1\n[Wave1]\nEnemies=Slasher*2\n[Buffs]\nEndlessMag=0\nSuperStasis=0\nDoublePoints=0\nInvulnerable=0\nBerserk=0\nHandCannon=0\nSuperKinesis=0\nChaos=0\nSeeNoEvil=0\nRepellant=0\n");
    assert(!c.buffs.enabled);
    std::printf("settings ok\n");
}

void PowerNodes() {
    using namespace survival_buffs;
    Config c;
    assert(Valid(kPowerNode) && Personal(kPowerNode) && !Timed(kPowerNode) && std::strcmp(Name(kPowerNode), "POWER NODE") == 0);
    assert(PowerNodeDue(c, 0.4f, 0) && !PowerNodeDue(c, 0.5f, 0) && !PowerNodeDue(c, 0.1f, c.maxOnMap));
    c.powerNodePercent = 0.0f;
    assert(!PowerNodeDue(c, 0.0f, 0));
    // never one of the random power-ups
    Config d;
    for (unsigned r = 0; r < 5000; ++r) assert(Pick(d, r * 7919u) != kPowerNode);
    ActivationWire w{kPowerNode, 0, 1};
    assert(Valid(w));
    w.target = -1;
    assert(!Valid(w));
}
int main() {
    Names();
    Drops();
    Pickup();
    Timers();
    Wires();
    Inputs();
    Melee();
    Settings();
    PowerNodes();
    std::printf("buff tests passed\n");
    return 0;
}
