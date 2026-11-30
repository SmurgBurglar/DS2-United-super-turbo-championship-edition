// Dead Space 2 United by Richard Hafer.
#include "../src/infector_corpses.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace ds2;
    BodyTracker t;
    // a body that is found dead is a human one, and stays one
    assert(t.observe(0x100, false) == BodyKind::HumanCorpse);
    t.endScan();
    assert(t.observe(0x100, false) == BodyKind::HumanCorpse);
    t.endScan();
    // a Necromorph seen alive and then dead is a Necromorph corpse, scan after scan
    assert(t.observe(0x200, true) == BodyKind::Alive);
    t.endScan();
    assert(t.observe(0x200, false) == BodyKind::NecromorphCorpse);
    t.endScan();
    assert(t.observe(0x200, false) == BodyKind::NecromorphCorpse);
    t.observe(0x100, false);
    t.endScan();
    // freed: the address is forgotten, and a new NPC dead at the same address is a human body
    t.observe(0x100, false);   // 0x200 is not met this time
    t.endScan();
    assert(t.known() == 0);
    assert(t.observe(0x200, false) == BodyKind::HumanCorpse);
    t.endScan();
    // a restart forgets everything
    assert(t.observe(0x300, true) == BodyKind::Alive);
    t.endScan();
    t.reset();
    assert(t.known() == 0 && t.observe(0x300, false) == BodyKind::HumanCorpse);
    std::puts("Infector corpse tests passed.");
    return 0;
}
