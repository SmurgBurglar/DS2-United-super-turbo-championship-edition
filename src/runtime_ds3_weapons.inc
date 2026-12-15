// Dead Space 2 United by Richard Hafer.
// Full proxy GUIDs distinguish the two brushed variants from standard guns
// using the same classes. The native inventory handles saves and remote models.
namespace specials {
constexpr uint32_t proxyIds[3][4] = {
    {}, {0x38CB674C,0x111C7694,0x54524542,0x314D4152},
    {0x38CB674C,0xC36C1B39,0x54524542,0x314D4152}
};
int Variant(uint32_t gun) {
    uint32_t id[4]{}, vt = 0;
    if (!gun || !Read(gun,&vt,4) || vt == base + bot::kGunProxyVtableRva ||
        !Read(gun + bot::kGunProxyGuid,id,16)) return 0;
    for (int i=1; i<=2; ++i) if (!std::memcmp(id,proxyIds[i],16)) return i;
    return 0;
}
int Equipped(uint32_t player) {
    uint32_t ref = 0;
    if (!player || !Read(player+bot::kActiveItem,&ref,4) || ref<0x10010) return 0;
    return Variant(ref-0x10);
}
bool Owns(uint32_t player,int slot) {
    uint32_t entries=0,size=0;
    const uint32_t inv=player+bot::kWeaponInventory;
    if (!player || !Read(inv+bot::kInventoryEntries,&entries,4) || !entries ||
        !Read(inv+bot::kInventorySize,&size,4)) return false;
    for (uint32_t i=0;i<size && i<8;++i) {
        uint32_t ref=0;
        if (Read(entries+i*bot::kInventoryEntry+4,&ref,4) && ref>=0x10010 && Variant(ref-0x10)==slot) return true;
    }
    return false;
}
struct Wire {
    uint32_t magic, sequence, slot, actor;
    V3 direction;
    uint32_t count;
    V3 points[5];
};
static_assert(sizeof(Wire)==92);
constexpr uint32_t requestMagic=0x32573344, resultMagic=0x52573344;
struct Inbox {
    Wire packet{};
    uint32_t token=0;
    DWORD at=0;
    bool waiting=false;
};
Inbox inbox[16]{};
SRWLOCK netLock=SRWLOCK_INIT;
coop_ds3::State timers[16]{};
uint32_t shotSerial=0;
constexpr bool kNativeBolas=true;   // 0.1.3.440: the Bolas Gun fires the Line Gun mine (runtime_ds3_weapons_pad.inc)
volatile LONG padShots=0;   // trigger presses from the input filter (runtime_ds3_weapons_pad.inc)
bool Receive(const void* bytes, int size, uint32_t machine, uint32_t token, bool fromHost, DWORD now) {
    if (!available || size!=sizeof(Wire)) return false;
    Wire p{};
    std::memcpy(&p,bytes,sizeof(p));
    if (!p.slot || p.slot>2 || p.actor>=16 || !token) return false;
    if (IsHost()) {
        if (p.magic!=requestMagic || !machine || p.actor!=machine || p.count ||
            !coop_turret::Finite(p.direction) || std::fabs(Length(p.direction)-1)>0.001f) return false;
    } else {
        if (!fromHost || p.magic!=resultMagic || p.count>5) return false;
        for (unsigned i=0;i<p.count;++i)
            if (!coop_turret::Finite(p.points[i]) || Length(p.points[i])>200000) return false;
    }
    AcquireSRWLockExclusive(&netLock);
    Inbox& q=inbox[p.actor];
    if (q.token!=token || now-q.at>15000 || static_cast<int32_t>(p.sequence-q.packet.sequence)>0)
        q={p,token,now,true};
    ReleaseSRWLockExclusive(&netLock);
    return true;
}
bool Take(unsigned i,Wire& p) {
    AcquireSRWLockExclusive(&netLock);
    Inbox& q=inbox[i];
    const bool have=q.waiting && GetTickCount()-q.at<500;
    if (have) p=q.packet;
    q.waiting=false;
    ReleaseSRWLockExclusive(&netLock);
    return have;
}
void Confirm(uint32_t actor,int slot,const View& result) {
    Wire p{resultMagic,++shotSerial,uint32_t(slot),actor,{},uint32_t(result.count),{}};
    std::memcpy(p.points,result.points,sizeof(p.points));
    SendToPeers(&p,sizeof(p));
}
}
// Dead Space 2 United by Richard Hafer.
// Independent special slot. Only the simulation host applies enemy effects.
namespace specials {
bool failed = false;
bool Ready() { return !failed && turret::damageReady && turret::losReady; }
bot_sense::Snapshot snapshot;
View view;
bool Target(uint32_t player, V3 origin, const coop_marks::Camera& cam, int hop,
            const uint32_t* previous, uint32_t& entity, V3& at) {
    float best = 1e6f;
    for (int i = 0; i < snapshot.enemyCount && i < coop_bot::kMaxEnemies; ++i) {
        const auto& e = snapshot.enemies[i];
        const uint32_t id = snapshot.enemyEntity[i];
        if (!id || id == player || e.objective || e.regenerating || !(e.health > 0)) continue;
        bool seen = false;
        for (int j = 0; j < hop; ++j) if (previous[j] == id) seen = true;
        if (seen) continue;
        const V3 p{e.pos.x, e.pos.y + std::min(1.0f, bot_sense::KindAimHeight(e.kind)), e.pos.z};
        if (!coop_turret::Finite(p)) continue;
        float score = coop_turret::Distance(origin,p);
        if (hop) {
            if (score > 5.5f) continue;
        } else {
            const float pos[] = {p.x,p.y,p.z};
            float x,y,z;
            coop_marks::ToView(cam,pos,x,y,z);
            score = coop_ds3::Score(x,y,z);
        }
        if (score < 0 || score >= best || IsPlayerOrNecroEntity(id) || IsBotEntity(id) || guidfix::IsGhostEntity(id)) continue;
        if (!turret::Clear(origin,p,hop ? previous[hop-1] : player,id)) continue;
        best = score;
        entity = id;
        at = p;
    }
    return entity != 0;
}
// One surface rebound when the first pass finds no enemy. CastingTest returns
// a normal, so reconstruct the point from its fraction and start just clear.
bool Rebound(uint32_t player, V3& origin, coop_marks::Camera& cam) {
    const V3 dir{cam.axis[2][0],cam.axis[2][1],cam.axis[2][2]};
    V3 normal;
    float fraction = 1;
    uint32_t obstacle = 0;
    if (!turret::Cast(origin, Add(origin,Scale(dir,30)), player, fraction, obstacle, &normal) ||
        !(fraction > 0.02f && fraction < 0.999f) || (obstacle && (IsPlayerOrNecroEntity(obstacle) || IsBotEntity(obstacle)))) return false;
    const float length = Length(normal);
    if (!(length > 0.8f && length < 1.2f)) return false;
    normal = Scale(normal,1/length);
    origin = Add(origin,Scale(dir,30*fraction-0.05f));
    cam.pos[0]=origin.x; cam.pos[1]=origin.y; cam.pos[2]=origin.z;
    for (auto& axis : cam.axis) {
        const V3 v{axis[0],axis[1],axis[2]};
        const V3 reflected = Sub(v,Scale(normal,2*Dot(v,normal)));
        axis[0]=reflected.x; axis[1]=reflected.y; axis[2]=reflected.z;
    }
    return true;
}
LONG shotLines=0;
void Resolve(uint32_t player, uint32_t now, int weapon, coop_marks::Camera camera, View& trace) {
    trace={};
    trace.slot=weapon;
    V3 feet;
    if (!turret::Pos(player,feet)) return;
    V3 origin{feet.x,feet.y+1.25f,feet.z};
    bot_sense::Scan(snapshot,0,turret::ToVec3(origin),turret::ToVec3(feet));
    uint32_t hit[4]{};
    trace.count = 0;
    trace.flash = GetTickCount();
    for (int i = 0; i < (weapon == 1 ? 1 : 4); ++i) {
        V3 at;
        if (!Target(player,origin,camera,i,hit,hit[i],at)) {
            if (i || weapon != 2 || !Rebound(player,origin,camera)) break;
            trace.points[trace.count++] = origin;
            if (!Target(player,origin,camera,0,hit,hit[0],at)) break;
        }
        if (weapon == 2 && gadgets::stasisReady) {
            uint32_t manager = 0;
            if (Read(base+gadgets::kStasisManagerRva,&manager,4) && manager) {
                gadgets::StasisFn fn{static_cast<uint32_t>(base+gadgets::kStasisFnVtableRva),
                    static_cast<uint8_t>(gadgets::Multiplayer()),{},85.0f,2.0f,player};
                gadgets::Slow(hit[i],fn,now);
            }
        }
        alignas(16) float from[4] = {origin.x,origin.y,origin.z,1}, to[4] = {at.x,at.y,at.z,1};
        if (turret::SendHitRaw(hit[i],player,coop_ds3::Damage(weapon,i),-1,to,from)) {
            failed = true;
            gate::Event("DS3 special weapon hit failed, disabling special slot");
            break;
        }
        if (!i) turret::ShotEffects(coop_turret::Part{at,10,-1,true}, hit[i], origin);
        trace.points[trace.count++] = at;
        origin = at;
    }
    // 0.1.3.439 (the user: it does not seem to fire): a shot with no enemy in reach still shows,
    // at the first surface along the aim (40 m at most).
    const V3 start{feet.x,feet.y+1.25f,feet.z};
    if (!trace.count) {
        const V3 dir{camera.axis[2][0],camera.axis[2][1],camera.axis[2][2]};
        float fraction = 1;
        uint32_t obstacle = 0;
        V3 normal{};
        const V3 end = Add(start,Scale(dir,40));
        if (!turret::Cast(start,end,player,fraction,obstacle,&normal) || !(fraction > 0 && fraction <= 1)) fraction = 1;
        const V3 at = Add(start,Scale(dir,40*fraction));
        turret::ShotEffects(coop_turret::Part{at,10,-1,true}, 0, start);
        trace.points[trace.count++] = at;
    }
    if (InterlockedIncrement(&shotLines) <= 20)
        gate::Event("DS3 shot: %s from %.1f %.1f %.1f, %d point(s), first %.1f %.1f %.1f, enemy %08X", weapon == 2 ? "Bolas Gun" : "Devil Horns",
                    start.x, start.y, start.z, trace.count, trace.points[0].x, trace.points[0].y, trace.points[0].z, hit[0]);
}

// Requests only carry the aim. Resolve from the matching ghost, with host
// collision, inventory, stasis, damage, target selection and per-peer cooldown.
void Remote(uint32_t now,bool active) {
    for (unsigned i=0;i<16;++i) {
        Wire p{};
        if (!Take(i,p) || !active) continue;
        if (!IsHost()) {
            if (i==machineIndex && p.slot==uint32_t(state.slot)) {
                view.flash=GetTickCount();
                view.count=int(p.count);
                std::memcpy(view.points,p.points,sizeof(view.points));
            } else if (p.count) {
                const auto ghost=GhostForMachine(i);
                V3 from;
                if (ghost && turret::Pos(ghost,from) && Distance(from,p.points[0])<50) {
                    from.y+=1.25f;
                    turret::ShotEffects(coop_turret::Part{p.points[0],10,-1,true},0,from);
                }
            }
            continue;
        }
        const auto ghost=GhostForMachine(i);
        if (p.slot!=2 || !ghost || nameplate::Dead(ghost) || Equipped(ghost)!=int(p.slot)) continue;   // 0.1.3.439: the Bolas Gun only
        auto& timer=timers[i];
        timer.slot=int(p.slot);
        V3 origin;
        if (!turret::Pos(ghost,origin) || !timer.Fire(now)) continue;
        coop_marks::Camera c{};
        const V3 f=p.direction;
        const V3 up=std::fabs(f.y)<0.99f ? V3{0,1,0} : V3{1,0,0};
        const V3 side=Cross(up,f);
        const V3 left=Scale(side,1.0f/Length(side)), vertical=Cross(f,left);
        origin.y+=1.25f;
        static_assert(sizeof(V3)==12);
        std::memcpy(c.pos,&origin,12);
        std::memcpy(c.axis[0],&left,12);
        std::memcpy(c.axis[1],&vertical,12);
        std::memcpy(c.axis[2],&f,12);
        View result{};
        Resolve(ghost,now,int(p.slot),c,result);
        Confirm(i,int(p.slot),result);
    }
}
void Tick(uint32_t player, uint32_t sim, bool play, bool world) {
    static coop_shop::Edge fire;
    static uint32_t oldSim=0,owner=0;
    const bool advanced=sim && sim!=oldSim;
    oldSim=sim;
    const bool key=fire.Pressed((GetAsyncKeyState('K') & 0x8000)!=0);
    const bool trigger=(InterlockedExchange(&padShots,0)!=0) || key;
    if (!inLevel || (player && player!=owner)) {
        state={};
        view={};
        owner=player;
    }
    const bool active=world && Ready() && turret::WorldReady() && !turret::CutsceneNow();
    Remote(sim,active);
    if (!active || !play || !player || nameplate::Dead(player)) {
        InterlockedExchange(&visible,0);
        return;
    }
    state.slot=Equipped(player);
    if (state.slot==1) state.slot=0;   // 0.1.3.439: the Devil Horns fire as the Hand Cannon (the game's own shot)
    if (state.slot==2 && kNativeBolas) state.slot=0;   // 0.1.3.440: the Bolas Gun fires the Line Gun mine (runtime_ds3_weapons_pad.inc)
    if (view.slot!=state.slot) view.count=0;
    view.slot=state.slot;
    coop_marks::Camera camera{};
    if (state.slot && trigger && advanced && overlay::CameraNow(camera,0,0) && state.Fire(sim)) {
        if (IsHost()) {
            Resolve(player,sim,state.slot,camera,view);
            if (network) Confirm(machineIndex,state.slot,view);
        } else {
            const float* f=camera.axis[2];
            Wire p{requestMagic,++shotSerial,uint32_t(state.slot),machineIndex,{f[0],f[1],f[2]},0,{}};
            SendToPeers(&p,sizeof(p));
        }
    }
    view.ready=1.0f-float(state.Remaining(sim))/float(state.Period());
    AcquireSRWLockExclusive(&viewLock);
    shared=view;
    ReleaseSRWLockExclusive(&viewLock);
    InterlockedExchange(&visible,state.slot);
}
}
