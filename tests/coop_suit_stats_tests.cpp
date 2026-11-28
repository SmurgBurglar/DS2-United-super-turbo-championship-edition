// Dead Space 2 United by Richard Hafer.
// The DLC suits with the Engineering Suit's armour and inventory: src/coop_suit_stats.h.
#include "../src/coop_suit_stats.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace coop_suit_stats;

int main() {
    // the Engineering Suit is no DLC suit; every DLC suit is found, each once
    assert(IsEngineering(kEngineering.w) && DlcIndex(kEngineering.w) < 0);
    for (int i = 0; i < kDlcCount; ++i) {
        assert(DlcIndex(kDlc[i].guid.w) == i && !IsEngineering(kDlc[i].guid.w));
        for (int j = i + 1; j < kDlcCount; ++j) assert(std::memcmp(kDlc[i].guid.w, kDlc[j].guid.w, 16) != 0);
    }
    assert(kDlcCount == 14);
    // the campaign suits stay as they are
    const uint32_t patient[4] = {0x30C9FF4E, 0x44D00498, 0x54544950, 0x32303153}, elite[4] = {0x38CB37E4, 0xC671D1BE, 0x54524542, 0x314D4152},
                   advanced[4] = {0x39CAC0A5, 0x686ED487, 0x4E415548, 0x38343147};
    assert(DlcIndex(patient) < 0 && DlcIndex(elite) < 0 && DlcIndex(advanced) < 0 && DlcIndex(nullptr) < 0);
    // sensible values only
    assert(Valid(Stats{15, 0.85f}) && Valid(Stats{25, 0.6f}));
    assert(!Valid(Stats{0, 0.85f}) && !Valid(Stats{99, 0.85f}) && !Valid(Stats{15, 0.0f}) && !Valid(Stats{15, 2.0f}) && !Valid(Stats{15, std::nanf("")}));
    assert(Equal(Stats{15, 0.85f}, Stats{15, 0.85f}) && !Equal(Stats{15, 0.85f}, Stats{16, 0.85f}) && !Equal(Stats{15, 0.85f}, Stats{15, 0.8f}));
    assert(ArmourPercent(0.85f) == 15 && ArmourPercent(1.0f) == 0 && ArmourPercent(0.65f) == 35);
    std::printf("suit stats tests passed\n");
    return 0;
}
