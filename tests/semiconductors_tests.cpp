// Dead Space 2 United by Richard Hafer.
// Semiconductors (src/semiconductors.h): the drop roll, the disclosed rarity
// weights, the payout clamp, the per-machine payout memory and the GUID text.
#include "../src/semiconductors.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace coop_semis;

int main() {
    Settings s;

    // --- the chance: 50 of every 10000 drops = 0.5% ---
    assert(s.basis == kDefaultBasis);
    assert(WinsBasis(0, 50) && WinsBasis(49, 50));
    assert(!WinsBasis(50, 50) && !WinsBasis(9999, 50));
    assert(!WinsBasis(0, 0));                 // a basis of 0 never drops one
    assert(WinsBasis(9999, 10000));           // 100.00% drops one every time
    assert(WinsBasis(12345678u, 50) == WinsBasis(12345678u % 10000u, 50));   // only the last two digits count

    // --- the weights as disclosed: 60 Bronze, 27 Gold, 10 Ruby, 3 Diamond ---
    assert(s.weight[kBronze] == 60 && s.weight[kGold] == 27 && s.weight[kRuby] == 10 && s.weight[kDiamond] == 3);
    assert(s.credits[kBronze] == 1000 && s.credits[kGold] == 3000 && s.credits[kRuby] == 10000 && s.credits[kDiamond] == 25000);
    for (int i = 0; i < kTiers; ++i) assert(std::strcmp(TierName(i), "?") != 0);
    assert(std::strcmp(TierName(kBronze), "Bronze") == 0 && std::strcmp(TierName(kDiamond), "Diamond") == 0);
    assert(std::strcmp(TierName(-1), "?") == 0 && std::strcmp(TierName(kTiers), "?") == 0);

    // A tier GUID has to be set for the tier to be drawn at all (nothing can be
    // spawned without an item to spawn), so the defaults carry one per tier.
    const uint32_t kDefault[kTiers][4] = {
        {0x30C8A723u, 0xCBB05BE2u, 0x4E484F4Au, 0x324E4F53u},   // JOHNSON2
        {0x38CB55F4u, 0xB26387F0u, 0x54524542u, 0x314D4152u},   // BERTRAM1
        {0x39CB3FC5u, 0x12698DA2u, 0x4B4C4157u, 0x32345245u},   // WALKER42
        {0x39CB5543u, 0x82088C85u, 0x4E415548u, 0x38343147u},   // HUANG148
    };
    for (int i = 0; i < kTiers; ++i)
        for (int w = 0; w < 4; ++w) s.guid[i][w] = kDefault[i][w];
    for (int i = 0; i < kTiers; ++i) assert(Spawns(s, i));
    assert(!Spawns(s, -1) && !Spawns(s, kTiers));

    // --- which tier, out of the weights (sum 100) ---
    assert(TierFor(0, s) == kBronze);
    assert(TierFor(59, s) == kBronze);
    assert(TierFor(60, s) == kGold);
    assert(TierFor(86, s) == kGold);
    assert(TierFor(87, s) == kRuby);
    assert(TierFor(96, s) == kRuby);
    assert(TierFor(97, s) == kDiamond);
    assert(TierFor(99, s) == kDiamond);
    assert(TierFor(100, s) == kBronze && TierFor(199, s) == kDiamond);   // the sum is the denominator
    // a tier with no GUID leaves the roll; the weights of the rest are the denominator
    Settings half = s;
    half.guid[kDiamond][0] = 0;
    assert(!Spawns(half, kDiamond));
    assert(TierFor(0, half) == kBronze && TierFor(96, half) == kRuby && TierFor(97, half) == kBronze);   // 60+27+10 = 97
    Settings none = s;
    for (int i = 0; i < kTiers; ++i) none.weight[i] = 0;
    assert(TierFor(7, none) == -1);
    Settings noguid = s;
    for (int i = 0; i < kTiers; ++i) noguid.guid[i][0] = 0;
    assert(TierFor(7, noguid) == -1);

    // --- one drop: the two coins are separate ---
    assert(Roll(0, 0, s) == kBronze);          // wins, bronze
    assert(Roll(50, 0, s) == -1);              // does not win: no tier at all
    assert(Roll(49, 99, s) == kDiamond);       // wins, diamond
    assert(Roll(9999, 99, s) == -1);

    // over 400000 drops: about 0.5% win, and the mix of the winners is the published one
    uint64_t rng = 0x1234567890ABCDEFull;
    unsigned drops = 0, winners = 0, tier[kTiers]{};
    for (unsigned i = 0; i < 400000u; ++i) {
        const int t = Roll(static_cast<uint32_t>(NextRandom(rng)), static_cast<uint32_t>(NextRandom(rng)), s);
        ++drops;
        if (t >= 0) { ++winners; ++tier[t]; }
    }
    const double percent = 100.0 * winners / drops;
    std::printf("semiconductor roll: %u of %u drops = %.2f%% (want 0.50)\n", winners, drops, percent);
    assert(percent > 0.40 && percent < 0.60);
    for (int i = 0; i < kTiers; ++i) {
        const double share = 100.0 * tier[i] / (winners ? winners : 1);
        std::printf("  %-7s %u of %u = %.2f%% (want %d)\n", TierName(i), tier[i], winners, share, s.weight[i]);
        assert(std::fabs(share - s.weight[i]) < 1.5);
    }

    // --- the wallet: a payout lands on its ceiling ---
    assert(CreditsAfter(500, 1000) == 1500);
    assert(CreditsAfter(99999999, 25000) == kMaxCredits);
    assert(CreditsAfter(99990000, 25000) == kMaxCredits);
    assert(CreditsAfter(0, 0) == 0);
    assert(CreditsAfter(-1, 1000) == -1);   // no credits to write to: nothing invented
    char credits[24];
    FormatCredits(1000, credits, sizeof(credits)); assert(std::strcmp(credits, "1,000") == 0);
    FormatCredits(25000, credits, sizeof(credits)); assert(std::strcmp(credits, "25,000") == 0);
    FormatCredits(999, credits, sizeof(credits)); assert(std::strcmp(credits, "999") == 0);
    FormatCredits(99999999, credits, sizeof(credits)); assert(std::strcmp(credits, "99,999,999") == 0);

    // --- one payout per drop id, per machine ---
    Paid paid;
    assert(paid.Claim(17));
    assert(!paid.Claim(17));              // the side channel's three sends, the second tick: paid once
    assert(paid.Seen(17) && !paid.Seen(18));
    assert(!paid.Claim(0));               // 0 is not an id
    assert(paid.Claim(18) && paid.Claim(19));
    paid.Reset();
    assert(!paid.Seen(17) && paid.Claim(17));
    Paid busy;
    for (unsigned id = 1; id <= kPaidMemory; ++id) assert(busy.Claim(id));
    for (unsigned id = 1; id <= kPaidMemory; ++id) assert(!busy.Claim(id));
    assert(!busy.Claim(1));               // every slot is taken: a repeat is refused

    // --- the side-channel wire ---
    static_assert(sizeof(Wire) == 36, "wire size checked here too");
    Wire w;
    w.dropId = 41; w.tier = kRuby; w.pos[0] = 12.5f; w.pos[1] = -3.0f; w.pos[2] = 88.25f;
    for (int i = 0; i < 4; ++i) w.guid[i] = kDefault[kRuby][i];
    assert(ValidWire(w));
    assert(!ValidWire(Wire{}));                                  // nothing said
    Wire bad = w; bad.tier = kTiers; assert(!ValidWire(bad));
    bad = w; bad.tier = -1; assert(!ValidWire(bad));
    bad = w; bad.dropId = 0; assert(!ValidWire(bad));
    bad = w; bad.guid[2] = 0; assert(!ValidWire(bad));
    bad = w; bad.pos[1] = std::nanf("") * 0.0f; assert(!ValidWire(bad));   // a NaN is not a place
    bad = w; bad.pos[0] = 1e12f; assert(!ValidWire(bad));

    // --- the item's own name in the log, and the INI's GUID text ---
    char tag[24], guid[64];
    GuidTag(kDefault[kBronze], tag, sizeof(tag)); assert(std::strcmp(tag, "JOHNSON2") == 0);
    GuidTag(kDefault[kGold], tag, sizeof(tag)); assert(std::strcmp(tag, "BERTRAM1") == 0);
    GuidTag(kDefault[kRuby], tag, sizeof(tag)); assert(std::strcmp(tag, "WALKER42") == 0);
    GuidTag(kDefault[kDiamond], tag, sizeof(tag)); assert(std::strcmp(tag, "HUANG148") == 0);
    GuidTag(kDefault[kBronze], tag, 5); assert(std::strlen(tag) == 4);   // fits the buffer it is given
    FormatGuid(kDefault[kGold], guid, sizeof(guid));
    assert(std::strcmp(guid, "38CB55F4-B26387F0-54524542-314D4152") == 0);
    uint32_t back[4]{};
    assert(ParseGuid(guid, back));
    for (int i = 0; i < 4; ++i) assert(back[i] == kDefault[kGold][i]);
    assert(ParseGuid("38cb55f4b26387f054524542 314d4152", back) && back[1] == 0xB26387F0u);   // no dashes, lower case
    assert(!ParseGuid("38CB55F4-B26387F0-54524542", back));        // three words: no item
    assert(!ParseGuid("38CB55F4-B26387F0-54524542-314D415", back));   // a short last word
    assert(!ParseGuid("38CB55F4-B26387F0-54524542-314D41521", back)); // a long one
    assert(!ParseGuid("38CB55F4-B26387F0-54524542-Z14D4152", back));  // not hex
    assert(!ParseGuid("", back) && !ParseGuid(nullptr, back));

    // --- a position is only believed when it could be real ---
    const float far[3] = {40.0f, 2.0f, 9.0f};
    const float same[3] = {40.0f, 2.1f, 9.0f};
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    const float wild[3] = {1e9f, 2.0f, 9.0f};
    const float nan[3] = {std::numeric_limits<float>::quiet_NaN(), 2.0f, 9.0f};
    assert(FinitePos(far) && FinitePos(same) && !FinitePos(wild) && !FinitePos(nan));
    assert(NearPoint(same, far, 30.0f));        // it is still where we put it down
    assert(!NearPoint(origin, far, 30.0f));     // so a read of (0, 0, 0) is not believed
    assert(NearPoint(far, far, 30.0f));         // the same place is within reach
    Wire posWire;
    posWire.dropId = 1; posWire.tier = kGold;
    for (int i = 0; i < 4; ++i) posWire.guid[i] = 0x1234u + i;
    posWire.pos[0] = 40.0f; posWire.pos[1] = 2.0f; posWire.pos[2] = 9.0f;
    assert(ValidWire(posWire));
    posWire.pos[1] = wild[0];
    assert(!ValidWire(posWire));                // a wild position never travels to the partner
    posWire.pos[1] = nan[0];
    assert(!ValidWire(posWire));                // nor a NaN

    // --- the INI's numbers, kept usable ---
    Settings loose;
    loose.basis = -5; loose.weight[kGold] = 99999999; loose.credits[kRuby] = -100;
    loose.credits[kDiamond] = 500000000; loose.radiusCm = 0; loose.expireSeconds = 0;
    ClampSettings(loose);
    assert(loose.basis == 0 && loose.weight[kGold] == kMaxWeight && loose.credits[kRuby] == 0);
    assert(loose.credits[kDiamond] == kMaxCredits && loose.radiusCm == 10 && loose.expireSeconds == 5);
    Settings tight = s;
    ClampSettings(tight);   // the defaults are already inside every bound
    for (int i = 0; i < kTiers; ++i) assert(tight.weight[i] == s.weight[i] && tight.credits[i] == s.credits[i]);
    assert(tight.radiusCm == kDefaultRadiusCm && tight.expireSeconds == kDefaultExpireSeconds);

    std::printf("semiconductor tests ok\n");
    return 0;
}
