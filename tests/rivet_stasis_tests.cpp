// Dead Space 2 United by Richard Hafer.
#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include "../src/coop_killstats.h"

uint32_t flags=0x4000, shooter=1, victim=2;
float amount=1, health=5, speed=1, duration=0;
unsigned setting=400;
bool Read(uintptr_t p, void* out, size_t n) {
    if (p==0x1094) std::memcpy(out,&flags,n);
    else if(p==0x1050) std::memcpy(out,&amount,n);
    else if(p==42) std::memcpy(out,&health,n);
    else return false;
    return true;
}
uint32_t LocalCampaignPlayer(){return 1;}
unsigned GetPrivateProfileIntA(const char*,const char*,int,const char*){return setting;}
namespace loadout { std::string iniPath="test"; }
namespace hits { constexpr int kHealthCurrent=0; void SendKongStasis(uint32_t,float,float){} }
namespace progress { bool VictimCounts(uint32_t,uint32_t* e){*e=victim; return victim==2;} }
namespace gadgets { float TimeMultiplier(uint32_t){return speed;} }
namespace escalation { float StasisFactor(uint32_t){return 1;} }
namespace gate { void Event(const char*,...){} }
int netRole=0;
int NetRole(){return netRole;}
namespace play { bool StoryCoop(){return true;} }
namespace buffs { namespace rigSpecial { volatile long rivetOwned=0; } }
namespace bot {
uint32_t HumanBehind(const void*){return shooter;}
bool ApplyKongStasis(uint32_t e,float scale,float seconds){
    assert(e==2 && scale==0.5f); duration=seconds; return true;
}
}
#include "../src/runtime_coop_rivet.inc"
int main(){
    buffs::rigSpecial::rivetOwned=1;  // base cases assume the bench slot is filled
    auto hit=[](){
        duration=0;
        auto e=rivet::Target(reinterpret_cast<void*>(0x1000),42);
        if(e) rivet::Slow(e,42);
        return duration;
    };
    assert(std::abs(hit()-0.4f)<0.001f);
    for(auto f:{0x20,0x4001,0x44000,0x4020}) {flags=f; assert(!hit());}
    flags=0x4000;
    setting=0; assert(!hit()); setting=2001; assert(!hit());
    setting=1000; assert(hit()==1);
    speed=0.2f; assert(!hit()); speed=1;
    shooter=3; assert(!hit()); shooter=1;
    victim=1; assert(!hit()); victim=2;
    health=0; assert(!hit()); health=5;
    // Single-player story: the bench slot must be filled first.
    buffs::rigSpecial::rivetOwned=0; assert(!hit());
    buffs::rigSpecial::rivetOwned=1; assert(hit()==1);
    // Outside single-player story the INI alone drives it (0.1.3.317).
    buffs::rigSpecial::rivetOwned=0; netRole=1; assert(hit()==1); netRole=0;
}
