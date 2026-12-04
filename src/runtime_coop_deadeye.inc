// Dead Space 2 United by Richard Hafer.
namespace perks::deadeye {
coop_deadeye::Streak streak;
uint32_t trackedPlayer = 0, trackedGun = 0;
int clip = -1, inflictor = -1;
bool earlyLimb = false;

void Reset() {
    streak = {};
    trackedPlayer = trackedGun = 0;
    clip = inflictor = -1;
    earlyLimb = false;
}

void LogChange(unsigned before) {
    if (before != streak.consecutive)
        gate::Event("coop_perks Dead Eye streak=%u bonus=%u%%", streak.consecutive, streak.consecutive * 5);
}

bool Observe(DWORD now) {
    const uint32_t player = Owned(Kind::DeadEye) && InPlay() ? LocalCampaignPlayer() : 0;
    if (!player || !bot::Alive(player)) { Reset(); return false; }
    if (player != trackedPlayer) { Reset(); trackedPlayer = player; }
    uint32_t ref = 0, owner = 0, vtable = 0;
    int loaded = -1, gunType = -1;
    const uint32_t gun = Read(player + bot::kActiveItem, &ref, 4) && ref > 0x10010 ? ref - 0x10 : 0;
    if (gun && Read(gun, &vtable, 4) && Read(gun + bot::kGunOwner, &owner, 4) && owner == player + 0x10 &&
        Read(gun + bot::kGunClip, &loaded, 4) && loaded >= 0 && loaded <= 1000) {
        const int index = coop_shop::GunByVtableRva(vtable - static_cast<uint32_t>(base));
        if (index >= 0) gunType = coop_progress::GunByKey(coop_shop::kGuns[index].key);
    }
    // A lingering saw, fire or mine can deliver another hit after a later
    // trigger pull. There is no reliable shot identity for those effects.
    const bool direct = gunType >= 0 && gunType != 3 && gunType != 5 && gunType != 8;
    const unsigned before = streak.consecutive;
    streak.Expire(now);
    if (trackedGun != gun || inflictor != gunType || !direct) {
        streak.Close();
        if (!direct) streak = {};
        earlyLimb = false;
        trackedGun = gun;
        inflictor = gunType;
        clip = loaded;
    } else if (loaded != clip) {
        if (loaded < clip) {
            streak.Fired(now, static_cast<unsigned>(clip - loaded));
            if (earlyLimb) streak.LimbHit();
        }
        else streak.Close();
        earlyLimb = false;
        clip = loaded;
    }
    LogChange(before);
    return direct;
}

bool LiveLimb(uint32_t entity, uint32_t component, uint32_t bone) {
    uint32_t vtable = 0;
    if (!Read(component, &vtable, 4) || vtable != base + hits::kDismemberableVtableRva ||
        !Read(entity, &vtable, 4)) return false;
    uint32_t ragdollAt = 0, healthAt = 0;
    if (!bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    uint32_t maps = 0, count = 0;
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps ||
        !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || count > bot_sense::kMaxJoints) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t map = maps + i * bot_sense::kJointMapSize;
        uint32_t mappedBone = 0, zone = 0;
        if (!Read(map + bot_sense::kJointBone, &mappedBone, 4) || (mappedBone >> 2) != bone ||
            !Read(map + bot_sense::kJointZone, &zone, 4)) continue;
        float remaining = 0.0f;
        return zone > 0 && zone < bot_sense::kZoneTorso && zone != 6 &&
               Read(component + bot_sense::kZoneHealths + zone * sizeof(float), &remaining, sizeof(remaining)) &&
               std::isfinite(remaining) && remaining > 0.0f;
    }
    return false;
}

float ShotFactor(const void* damage, uint32_t component, bool& limb) {
    if (!Owned(Kind::DeadEye) || !damage) return 1.0f;
    const uint32_t shooter = bot::HumanBehind(damage);
    if (!shooter || shooter != LocalCampaignPlayer() || !Observe(GetTickCount())) return 1.0f;
    const uintptr_t data = reinterpret_cast<uintptr_t>(damage);
    uint32_t flags = 0, bone = 0, entity = 0;
    float amount = 0.0f, health = 0.0f;
    if ((!streak.open && clip <= 0) || !Read(data + 0x94, &flags, 4) || coop_killstats::Classify(flags, false) != inflictor ||
        !Read(data + 0x50, &amount, 4) || !std::isfinite(amount) || amount <= 0.0f ||
        !progress::VictimCounts(component, &entity) || !Read(component + hits::kHealthCurrent, &health, 4) || !(health > 0.0f))
        return 1.0f;
    limb = Read(data + 0x58, &bone, 4) && LiveLimb(entity, component, bone);
    // Some shots reach the damage gate before the magazine is updated.
    // Their limb result earns a stack only if a round is spent on this tick.
    return streak.open ? streak.Factor() : 1.0f + 0.05f * static_cast<float>(streak.consecutive);
}
void LimbHit() {
    if (!streak.open) { earlyLimb = true; return; }
    const unsigned before = streak.consecutive;
    streak.LimbHit();
    LogChange(before);
}
void Tick(DWORD now) {
    if (!Observe(now)) return;
    if (streak.hit) streak.Close();
    earlyLimb = false;
}
void MagazineDiscarded(uint32_t gun) {
    if (trackedGun == gun) {
        clip = 0;
        earlyLimb = false;
    }
}
}  // namespace perks::deadeye
