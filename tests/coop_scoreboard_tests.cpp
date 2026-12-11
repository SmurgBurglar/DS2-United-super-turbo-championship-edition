// Dead Space 2 United by Richard Hafer.
// Tests for coop_scoreboard.h (the RIG mission page's scoreboard).
#include "coop_scoreboard.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    using namespace coop_scoreboard;
    coop_killstats::Tally t;
    for (int i = 0; i < 12; ++i) t.Add(0);   // Plasma Cutter
    for (int i = 0; i < 5; ++i) t.Add(coop_killstats::kMelee);
    for (int i = 0; i < 3; ++i) t.Add(coop_killstats::kKinesis);
    t.Chain(1); t.Chain(3);
    Packet p = Make(7, 1, "Isaac", t, 4, 6, 67, 42, 540.4f);
    CHECK(Valid(p));
    CHECK(p.total == 20 && p.gun[0] == 12 && p.melee == 5 && p.kinesis == 3 && p.chain == 2 && p.longestChain == 3);
    CHECK(p.wave == 4 && p.waveKills == 6);

    char row[48], detail[420];
    Row(p, row, sizeof(row));
    CHECK(std::strcmp(row, "Isaac  20") == 0);
    Detail(p, detail, sizeof(detail));
    std::printf("%s\n---\n", detail);
    CHECK(std::strstr(detail, "KILLS: 20  (WAVE 4: 6)") == detail);
    CHECK(std::strstr(detail, "\nPlasma Cutter 12, Melee 5, Kinesis 3\n"));
    CHECK(std::strstr(detail, "CHAIN KILLS: 2 (BEST 3)"));
    CHECK(std::strstr(detail, "ACCURACY: 63% (42 OF 67)"));
    CHECK(std::strstr(detail, "DAMAGE TAKEN: 540"));

    // no kills, no shots, no wave
    Packet z = Make(8, 1, "Ellie", coop_killstats::Tally{}, 0, 0, 0, 0, 0.0f);
    Detail(z, detail, sizeof(detail));
    CHECK(std::strstr(detail, "KILLS: 0\nCHAIN KILLS: 0 (BEST 0)\nACCURACY: -\nDAMAGE TAKEN: 0") == detail);
    // a small buffer is cut, not overrun
    char tiny[10];
    Detail(p, tiny, sizeof(tiny));
    CHECK(std::strlen(tiny) == 9);

    // more than five ways: the rest summed
    coop_killstats::Tally many;
    for (int g = 0; g < 8; ++g) for (int k = 0; k <= g; ++k) many.Add(g);
    Packet m = Make(9, 1, "Many", many, 0, 0, 0, 0, 0.0f);
    Detail(m, detail, sizeof(detail));
    CHECK(std::strstr(detail, ", more 6"));   // 3 + 2 + 1

    // validity
    Packet bad = p; bad.magic = 1; CHECK(!Valid(bad));
    bad = p; bad.token = 0; CHECK(!Valid(bad));
    bad = p; bad.name[0] = 0; CHECK(!Valid(bad));
    bad = p; bad.hits = bad.shots + 1; CHECK(!Valid(bad));
    bad = p; std::memset(bad.name, 'x', sizeof(bad.name)); CHECK(!Valid(bad));
    CHECK(!Valid(Make(1, 1, "x", t, 0, 0, 1, 5, 0.0f)) == false);   // hits clamped to shots

    // the board: newest by sequence, an old relay ignored, a restart taken
    Board b;
    Packet a1 = Make(11, 5, "A", t, 0, 0, 0, 0, 0.0f);
    CHECK(b.Put(a1, 100) && b.n == 1);
    Packet a0 = a1; a0.sequence = 4;
    CHECK(!b.Put(a0, 200));
    Packet a2 = a1; a2.sequence = 6; a2.total = 99;
    CHECK(b.Put(a2, 300) && b.n == 1 && b.e[0].p.total == 99);
    Packet restart = a1; restart.sequence = 1; restart.total = 0;
    b.e[0].p.sequence = 5000;
    CHECK(b.Put(restart, 400) && b.e[0].p.sequence == 1);
    for (uint32_t k = 0; k < 10; ++k) b.Put(Make(100 + k, 1, "B", t, 0, 0, 0, 0, 0.0f), 500 + k);
    CHECK(b.n == Board::kMax);
    b.Forget(109);
    CHECK(b.n == Board::kMax - 1);

    // order: most kills, then the local player, then the name
    Packet x = Make(1, 1, "Zed", t, 0, 0, 0, 0, 0.0f), y = Make(2, 1, "Amy", t, 0, 0, 0, 0, 0.0f);
    CHECK(Before(x, true, y, false));
    CHECK(Before(y, false, x, false));
    y.total = 30;
    CHECK(Before(y, false, x, true));

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("coop_scoreboard_tests: all passed\n");
    return 0;
}
