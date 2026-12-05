// Retail UpgradeTree: append before the engine builds directional navigation.
// The engine owns the allocation, fill state, node cost, reset and serialization.
namespace rigSpecial {
constexpr uint32_t damage = 0x6577d6ef, hp = 0x00681a08, special = 0xe72d58f9;
struct Cell {
    uint32_t key, x, y, links[4], navigation[4], fill;
    float amount;
    uint32_t start, owner, name;
};
static_assert(sizeof(Cell) == 64);
safetyhook::InlineHook navigation;
volatile LONG rigKey = 0, owned = 0;

void Extend(uint32_t tree) {
    uint32_t count, key, ptr[18];
    if (!Read(tree + 0x170, &count, 4) || count != 18 ||
        !Read(tree, &key, 4) || !key || !Read(tree + 4, ptr, sizeof(ptr))) return;
    Cell c[18];
    int parent = -1;
    bool rig = false;
    int xmin=99, xmax=0, ymin=99, ymax=0;
    for (int i=0; i<18; ++i) {
        if (!Read(ptr[i], &c[i], sizeof(Cell)) || c[i].key == special ||
            c[i].x > 30 || c[i].y > 30) return;
        if (c[i].key == hp) rig = true;
        if (c[i].key == damage) parent = i;
        xmin=(std::min)(xmin,int(c[i].x)); xmax=(std::max)(xmax,int(c[i].x));
        ymin=(std::min)(ymin,int(c[i].y)); ymax=(std::max)(ymax,int(c[i].y));
    }
    if (!rig || parent < 0 || NetRole()!=0 || play::VersusMode() || play::SurvivalMode()) return;
    const auto& p = c[parent];
    // Learn both edge slots from actual reciprocal links. Stay inside the
    // authored rectangle so the new cell cannot extend past the bench panel.
    for (const auto& a : c) for (const auto& b : c) {
        int dx=int(b.x)-int(a.x), dy=int(b.y)-int(a.y);
        if (abs(dx)+abs(dy)!=1) continue;
        int x=int(p.x)+dx, y=int(p.y)+dy;
        if (x<xmin || x>xmax || y<ymin || y>ymax) continue;
        bool empty=true;
        for (const auto& other:c) if (int(other.x)==x && int(other.y)==y) empty=false;
        if (!empty) continue;
        int out=-1, back=-1;
        for (int j=0;j<4;++j) {
            if (a.links[j]==b.key && !p.links[j]) out=j;
            if (b.links[j]==a.key) back=j;
        }
        if (out<0 || back<0) continue;
        using Add = Cell*(__thiscall*)(uint32_t,const char*,uint32_t);
        auto node = reinterpret_cast<Add>(base+0x776ed0)(tree,"Special",p.owner);
        if (!node || node->key!=special || node->x!=0xbad || node->y!=0xbad) return;
        node->x=x; node->y=y;
        node->amount=1.0f;
        node->links[back]=damage;
        reinterpret_cast<Cell*>(ptr[parent])->links[out]=special;
        InterlockedExchange(&rigKey,static_cast<LONG>(key));
        gate::Event("RIG special: Super Kinesis linked to final Damage at %d,%d",x,y);
        return;
    }
    gate::Event("RIG special: no free adjacent cell at final Damage (%u,%u)",p.x,p.y);
}
void __fastcall Build(uint32_t tree, void*) {
    Extend(tree);
    navigation.thiscall<void>(tree);
}
void Install(FILE* log) {
    constexpr unsigned char add[]={0x53,0x55,0x56,0x57,0x8b,0x7c,0x24,0x14,0x57,0x8b,0xf1};
    constexpr unsigned char nav[]={0x83,0xec,0x18,0x53,0x8b,0xd9,0x8b,0x83,0x70,1,0,0};
    unsigned char bytes[sizeof(add)];
    if (Read(base+0x776ed0,bytes,sizeof(bytes)) && !memcmp(add,bytes,sizeof(add)))
        hook_site::Install(log,"RIG special bench navigation",base+0x777210,nav,sizeof(nav),
                           reinterpret_cast<void*>(Build),navigation);
}
void Tick(DWORD now) {
    static DWORD checked=0;
    static uint32_t shown=0;
    if (!rigKey || !inLevel || NetRole()!=0 || !play::StoryCoop() || !LocalCampaignPlayer()) {
        InterlockedExchange(&owned,0);
        shown=0;
        return;
    }
    if (now-checked<200) return;
    checked=now;
    const uint32_t tree=bot::TreeFor(static_cast<uint32_t>(rigKey));
    uint32_t count=0, node=0;
    Cell cell{};
    const bool valid=tree && Read(tree+0x170,&count,4) && count==19 &&
        Read(tree+4+18*4,&node,4) && Read(node,&cell,sizeof(cell)) && cell.key==special;
    const bool bought=valid && cell.fill==1;
    const bool changed=InterlockedExchange(&owned,bought)!=int(bought);
    if (valid && (changed || shown!=tree)) {
        gate::Event("RIG special: Super Kinesis %s",bought?"active":"unfilled");
        overlay::ShowCornerNotice("RIG SPECIAL",bought?"Super Kinesis active":
            "Super Kinesis: fill SP after lower-right Damage",survival_buffs::Color(survival_buffs::kSuperKinesis),5500);
    }
    shown=valid?tree:0;
}
}
