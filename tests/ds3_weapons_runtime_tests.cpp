// Dead Space 2 United by Richard Hafer.
// Exercise the real special-weapon runtime against a deterministic offline level:
// the pack loader, the brushed-variant inventory checks, target resolution and
// the host's validation of co-op requests.
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <iterator>
#include "../src/coop_turret.h"
#include "../src/coop_shop.h"
#include "../src/coop_marks.h"
using namespace coop_turret;
#include "../src/runtime_ds3_weapons_view.inc"
namespace coop_bot { constexpr int kMaxEnemies = 8; }
namespace bot {
constexpr uint32_t kActiveItem = 0xCEC, kWeaponInventory = 0xC04, kInventoryEntries = 4, kInventorySize = 8,
                   kInventoryEntry = 0xC, kGunProxyGuid = 0x404, kGunProxyVtableRva = 0x1751E20;
}
namespace bot_sense {
struct Enemy { V3 pos; float health; int kind; bool objective, regenerating; };
struct Snapshot { int enemyCount; Enemy enemies[8]; uint32_t enemyEntity[8]; };
float KindAimHeight(int) { return 1; }
void Scan(Snapshot&,int,V3,V3) {}
}
namespace turret {
bool damageReady=true, losReady=true;
bool Pos(uint32_t,V3& out) { out={0,0,0}; return true; }
V3 ToVec3(V3 v) { return v; }
bool Clear(V3,V3,uint32_t,uint32_t id) { return id!=7; }
bool Cast(V3,V3,uint32_t,float& f,uint32_t&,V3* normal) { *normal={0,0,-1}; f=0.5f; return true; }
bool WorldReady() { return true; }
bool CutsceneNow() { return false; }
int hits=0, slot=0;
int SendHitRaw(uint32_t id,uint32_t,float damage,int,float*,float*) {
    assert(id==uint32_t(2+hits));
    assert(damage==coop_ds3::Damage(slot,hits));
    ++hits;
    return 0;
}
void ShotEffects(coop_turret::Part,uint32_t,V3) {}
}
namespace overlay {
bool CameraNow(coop_marks::Camera& c,int,int) {
    c={};
    for(int i=0;i<3;++i)c.axis[i][i]=1;
    c.pos[1]=1;
    return true;
}
}
namespace gadgets {
bool stasisReady=true;
constexpr uint32_t kStasisManagerRva=0,kStasisFnVtableRva=0;
struct StasisFn { uint32_t vt; uint8_t mp,pad[3]; float strength,duration; uint32_t owner; };
bool Multiplayer(){return false;}
int slowed=0;
void Slow(uint32_t,const StasisFn&,uint32_t){++slowed;}
}
namespace nameplate { bool Dead(uint32_t){return false;} }
namespace guidfix { bool IsGhostEntity(uint32_t){return false;} }
namespace gate { void Event(const char*,...){} }
bool inLevel=true, network=false, host=true;
uint32_t base=0;
unsigned machineIndex=0;
bool IsHost(){return host;}
bool IsPlayerOrNecroEntity(uint32_t id){return id==8;}
bool IsBotEntity(uint32_t id){return id==9;}
// Fake process memory, one dword per address; unknown addresses read as 1.
std::map<uint32_t,uint32_t> memory;
bool Read(uint32_t at,void* out,int size){
    auto* d=static_cast<uint32_t*>(out);
    for(int i=0;i<size/4;++i){
        auto it=memory.find(at+4*i);
        d[i]=it==memory.end() ? 1 : it->second;
    }
    return true;
}
int sent=0;
unsigned char lastSent[128];
int SendToPeers(const void* p,int n){ ++sent; std::memcpy(lastSent,p,n); return n; }
uint32_t ghostEntity=0;
uint32_t GhostForMachine(uint32_t){ return ghostEntity; }
#include "../src/runtime_ds3_weapons.inc"

using namespace specials;
void Shoot(uint32_t now,int weapon){
    turret::slot=weapon;
    coop_marks::Camera c{};
    overlay::CameraNow(c,0,0);
    Resolve(1,now,weapon,c,view);
}
// A gun object at `gun` with the given proxy GUID, in inventory slot `i` of player 0x1000.
void Carry(uint32_t gun,const uint32_t* id,unsigned i,bool active){
    memory[gun]=0x1234;   // any vtable but the placeholder's
    for(int k=0;k<4;++k) memory[gun+bot::kGunProxyGuid+4*k]=id[k];
    const uint32_t inv=0x1000+bot::kWeaponInventory;
    memory[inv+bot::kInventoryEntries]=0x9000;
    memory[inv+bot::kInventorySize]=std::max<uint32_t>(memory[inv+bot::kInventorySize],i+1);
    memory[0x9000+i*bot::kInventoryEntry+4]=gun+0x10;
    if(active) memory[0x1000+bot::kActiveItem]=gun+0x10;
}
int main(int argc,char** argv){
    if(argc==2) {
        Load(argv[1],stdout);
        assert(available && models[1].count==308 && models[2].count==2730);
    }
    FILE* bad=nullptr;
    assert(!tmpfile_s(&bad));
    std::fputs("D3W1",bad);
    std::rewind(bad);
    assert(!ReadPack(bad));
    std::fclose(bad);

    // Inventory: only the full brushed GUIDs count, placeholders never do.
    const uint32_t other[4]={0x38CB674C,0x12345678,0x54524542,0x314D4152};
    Carry(0x20000,other,0,false);
    assert(!Owns(0x1000,1) && !Owns(0x1000,2) && !Equipped(0x1000));
    Carry(0x30000,proxyIds[2],1,true);
    assert(Owns(0x1000,2) && !Owns(0x1000,1) && Equipped(0x1000)==2);
    memory[0x30000]=base+bot::kGunProxyVtableRva;
    assert(!Owns(0x1000,2) && !Equipped(0x1000));
    memory[0x30000]=0x1234;

    // Targets: the Devil Horns hits one, the Bolas chains four with stasis.
    snapshot.enemyCount=8;
    for(int i=0;i<8;++i){
        snapshot.enemyEntity[i]=i+2;
        snapshot.enemies[i]={{0,0,i<5?float(3+2*i):1.0f},100,0,i==4,false};
    }
    Shoot(1,1);
    assert(turret::hits==1 && gadgets::slowed==0);
    turret::hits=0;
    Shoot(1,2);
    assert(turret::hits==4 && gadgets::slowed==4 && view.count==4);
    turret::hits=0;
    snapshot.enemyCount=1;
    snapshot.enemies[0].pos.z=-3;
    Shoot(1,2);   // behind: rebounds once off the wall, then hits
    assert(turret::hits==1 && view.count==2);
    snapshot.enemies[0].regenerating=true;
    turret::hits=0;
    Shoot(1,2);
    assert(turret::hits==0);
    snapshot.enemies[0].regenerating=false;
    snapshot.enemies[0].pos.z=3;

    // Host validation of co-op requests.
    available=true;
    const DWORD now=GetTickCount();
    Wire req{requestMagic,1,2,3,{0,0,1},0,{}};
    assert(!Receive(&req,sizeof(req)-4,3,77,false,now));           // wrong size
    assert(!Receive(&req,sizeof(req),4,77,false,now));             // actor is not the sender
    assert(!Receive(&req,sizeof(req),3,0,false,now));              // no session token
    Wire skewed=req; skewed.direction={0,0,2};
    assert(!Receive(&skewed,sizeof(skewed),3,77,false,now));       // not a unit aim
    Wire claimed=req; claimed.count=1;
    assert(!Receive(&claimed,sizeof(claimed),3,77,false,now));     // a client may not name targets
    Wire slot3=req; slot3.slot=3;
    assert(!Receive(&slot3,sizeof(slot3),3,77,false,now));
    Wire result=req; result.magic=resultMagic;
    assert(!Receive(&result,sizeof(result),3,77,false,now));       // results only come from the host

    // The host resolves the request only while that player holds the gun.
    ghostEntity=0x1000;
    turret::slot=2;
    turret::hits=0;
    assert(Receive(&req,sizeof(req),3,77,false,now));
    Remote(5000,true);
    assert(turret::hits==1 && sent==1);
    Wire reply{};
    std::memcpy(&reply,lastSent,sizeof(reply));
    assert(reply.magic==resultMagic && reply.actor==3 && reply.slot==2 && reply.count==1);
    // Cooldown is the host's: a second request at once does nothing.
    req.sequence=2;
    assert(Receive(&req,sizeof(req),3,77,false,now));
    Remote(5001,true);
    assert(turret::hits==1 && sent==1);
    // The wrong gun equipped: refused.
    req.sequence=3; req.slot=1;
    assert(Receive(&req,sizeof(req),3,77,false,now));
    Remote(9000,true);
    assert(turret::hits==1 && sent==1);
    // 0.1.3.439: the Devil Horns fire as the game's Hand Cannon; a DS3 request for it is ignored
    // even while that player holds it.
    turret::slot=1;
    req.sequence=4; req.slot=1;
    assert(Receive(&req,sizeof(req),3,77,false,now));
    Remote(20000,true);
    assert(turret::hits==1 && sent==1);
    turret::slot=2;

    // A client accepts results only from the host endpoint.
    host=false;
    assert(!Receive(&reply,sizeof(reply),0,77,false,now));
    reply.sequence=100;
    assert(Receive(&reply,sizeof(reply),0,77,true,now));
    Wire distant=reply; distant.sequence=101; distant.points[0]={1e9f,0,0};
    assert(!Receive(&distant,sizeof(distant),0,77,true,now));
    std::puts("ds3 weapons runtime: ok");
}
