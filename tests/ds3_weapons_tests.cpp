// Dead Space 2 United by Richard Hafer.
#include "../src/coop_ds3_weapons.h"
#include <cassert>
int main() {
    coop_ds3::State s;
    assert(!s.Fire(1));
    s.Cycle();
    assert(s.slot==1 && s.Fire(10) && !s.Fire(249));
    s.Select(2);
    assert(s.Fire(15));
    s.Cycle();
    assert(!s.Fire(16));
    s.Select(1);
    assert(!s.Fire(200) && s.Fire(250));
    s.Select(2);
    assert(!s.Fire(1464) && s.Fire(1465));
    s.Select(2);
    assert(s.slot==0);
    s.Cycle();
    assert(s.Fire(0xfffffff0u) && !s.Fire(12) && s.Fire(224));
    assert(coop_ds3::Score(0,0,5)>=0 && coop_ds3::Score(0,0,-5)<0);
    assert(coop_ds3::Score(7,0,4)<0 && coop_ds3::Score(0,0,46)<0);
    assert(coop_ds3::Damage(1,0)>coop_ds3::Damage(2,0));
    assert(coop_ds3::Damage(2,3)==30);
}
