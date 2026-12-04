// Dead Space 2 United by Richard Hafer.
namespace progress { bool VictimCounts(uint32_t component, uint32_t* entity); }
namespace perks {
using coop_shop::Kind;
bool teamPlayer = false, butterFingers = false, deadEye = false, energyReady = false;
namespace deadeye { void Reset(); }
struct Sample {
    uint32_t player = 0;
    int med = 0, stasis = 0;
    float health = 0.0f, energy = 0.0f;
};
Sample previous{};
Pack pending{};
DWORD sentAt = 0;
unsigned sendsLeft = 0;
uint32_t sequence = 0;

bool Available(Kind kind) {
    if (play::VersusMode()) return false;
    if (kind == Kind::TeamPlayer) return energyReady;
    if (kind == Kind::DeadEye) return hits::damageHookHc && hits::damageHookDhc;
    return kind == Kind::ButterFingers && drops::dropHook && hits::damageHookHc && hits::damageHookDhc;
}
bool Owned(Kind kind) {
    if (kind == Kind::TeamPlayer) return teamPlayer;
    if (kind == Kind::ButterFingers) return butterFingers;
    return kind == Kind::DeadEye && deadEye;
}
void Grant(Kind kind) {
    if (kind == Kind::TeamPlayer) teamPlayer = true;
    if (kind == Kind::ButterFingers) butterFingers = true;
    if (kind == Kind::DeadEye) deadEye = true;
}
void Reset() {
    teamPlayer = butterFingers = deadEye = false;
    deadeye::Reset();
    previous = {};
    sendsLeft = 0;
}
bool InPlay() { return inLevel && levelSettled && !play::VersusMode(); }

bool ReadLivingHealth(uint32_t component, float& health, float& maximum) {
    unsigned char flags = 0;
    return component && Read(component + hits::kHealthCurrent, &health, 4) &&
           Read(component + hits::kHealthMax, &maximum, 4) &&
           Read(component + gadgets::kHealthFlags, &flags, 1) && !(flags & 2) &&
           std::isfinite(health) && std::isfinite(maximum) && health > 0.0f && maximum >= health && maximum <= 10000.0f;
}

Sample ReadPacks(uint32_t player) {
    Sample sample;
    if (!player) return sample;
    const uint32_t component = hits::FindHealthComponent(player);
    float maximum = 0.0f;
    if (!ReadLivingHealth(component, sample.health, maximum)) return {};
    sample.player = player;
    if (!bot::EnergyOf(component, sample.energy, maximum)) sample.energy = 0.0f;
    uint32_t items[256];
    const unsigned count = bot::ItemsOf(player, items, static_cast<unsigned>(std::size(items)));
    for (unsigned i = 0; i < count; ++i) {
        uint32_t attributes = 0, quantity = 0, guid[4]{};
        if (!Read(items[i] + bot::kItemAmount, &quantity, 4) || quantity >= 100 ||
            !Read(items[i] + bot::kGunAttributes, &attributes, 4) || !attributes ||
            !Read(attributes + bot::kItemSharedGuid, guid, sizeof(guid))) continue;
        if (std::memcmp(guid, coop_shop::kStasisPack, sizeof(guid)) == 0) sample.stasis += quantity;
        else if (std::memcmp(guid, coop_shop::kMedSmall, sizeof(guid)) == 0 ||
                 std::memcmp(guid, coop_shop::kMedMedium, sizeof(guid)) == 0 ||
                 std::memcmp(guid, coop_shop::kMedLarge, sizeof(guid)) == 0) sample.med += quantity;
    }
    return sample;
}

void Restore(uint32_t player, const Pack& packet) {
    if (!player) return;
    const uint32_t component = hits::FindHealthComponent(player);
    float health = 0.0f, maximum = 0.0f, energy = 0.0f, capacity = 0.0f;
    if (!ReadLivingHealth(component, health, maximum)) return;
    const float heal = std::min(packet.health, maximum - health);
    const float refill = energyReady && bot::EnergyOf(component, energy, capacity) ?
                         std::clamp(packet.stasis, 0.0f, std::max(0.0f, capacity - energy)) : 0.0f;
    const bool healed = heal > 0.0f && hits::CallSetHealth(component, health + heal);
    const bool refilled = refill > 0.0f && bot::AddEnergy(component, refill);
    if (healed || refilled)
        gate::Event("coop_perks Team Player received player=%08X health=%.2f stasis=%.2f", player, healed ? heal : 0.0f, refilled ? refill : 0.0f);
}

void RestoreBots(const Pack& packet) {
    for (const auto& unit : bot::units)
        if (unit.entity && IsBotEntity(unit.entity)) Restore(unit.entity, packet);
}

void OnPack(const Pack& packet) {
    const auto* peer = peerTable.FindByToken(packet.token);
    if (!peer) return;
    auto& state = peerRuntime[PeerSlot(peer)];
    if (state.packToken == packet.token && static_cast<int32_t>(packet.sequence - state.packSequence) <= 0) return;
    state.packToken = packet.token;
    state.packSequence = packet.sequence;
    if (!InPlay() || packet.map != loadsync::SceneMapHash()) return;
    Restore(LocalCampaignPlayer(), packet);
    if (IsHost()) RestoreBots(packet);
}

void Tick(DWORD now) {
    const uint32_t player = teamPlayer && InPlay() ? LocalCampaignPlayer() : 0;
    if (!player) {
        previous = {};
        sendsLeft = 0;
        return;
    }
    const Sample sample = ReadPacks(player);
    if (sample.player && previous.player == sample.player) {
        // Require both consumption and a matching resource gain. Dropping or selling
        // a pack, and recovery from a station or another perk, are insufficient alone.
        const float heal = sample.med < previous.med ? std::max(0.0f, sample.health - previous.health) * 0.5f : 0.0f;
        const float refill = sample.stasis < previous.stasis ? std::max(0.0f, sample.energy - previous.energy) * 0.5f : 0.0f;
        if (heal > 0.0f || refill > 0.0f) {
            if (!++sequence) ++sequence;
            pending = {kPackMagic, peerReadiness.token, sequence, loadsync::SceneMapHash(), heal, refill};
            sendsLeft = 6;
            sentAt = now - 80;
            if (!network || IsHost()) RestoreBots(pending);
            gate::Event("coop_perks Team Player shared health=%.2f stasis=%.2f seq=%u", heal, refill, sequence);
        }
    }
    previous = sample;
    if (sendsLeft && now - sentAt >= 80) {
        sentAt = now;
        --sendsLeft;
        if (pending.map && pending.map == loadsync::SceneMapHash()) SendToPeers(&pending, sizeof(pending));
    }
}

bool PartnerHasButterFingers(unsigned slot) {
    const auto& peer = peerTable.peers[slot];
    const auto& state = peerRuntime[slot];
    return peer.token && peer.token == state.stateToken && state.lastState &&
           GetTickCount() - state.lastState < 2000 && (state.flags & kStateFlagButterFingers);
}

void DropFromVictim(uint32_t component) {
    uint32_t victim = 0, proxy = 0;
    if (!progress::VictimCounts(component, &victim)) return;
    if (Read(victim + hits::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) &&
        proxy && !hits::Authoritative(proxy)) return;
    drops::DropOnPerkKill(victim);
}

void OnReportedKill(uint32_t token, uint32_t component) {
    if (!InPlay() || !IsHost()) return;
    const auto* peer = peerTable.FindByToken(token);
    if (peer && PartnerHasButterFingers(PeerSlot(peer))) DropFromVictim(component);
}

void OnKill(const void* damage, uint32_t component) {
    if (!InPlay() || (network && !IsHost())) return;
    const uint32_t attacker = hits::AttackerEntity(damage);
    if (!attacker) return;
    bool owned = attacker == LocalCampaignPlayer() && butterFingers;
    if (!owned && IsGhostPlayer(attacker)) {
        const uint32_t machine = MachineOf(attacker);
        for (unsigned i = 0; i < coop_peers::kMaxPeers; ++i) {
            if (peerTable.peers[i].machine == machine && PartnerHasButterFingers(i)) { owned = true; break; }
        }
    }
    if (owned) DropFromVictim(component);
}

void Install(FILE* log) {
    static const unsigned char signature[] = {0x8A, 0x81, 0xC4, 0x00, 0x00, 0x00, 0xA8, 0x02, 0x75, 0x36, 0x0F, 0x57, 0xC0, 0x0F, 0x2F, 0x81, 0xE8, 0x00, 0x00, 0x00};
    unsigned char current[sizeof(signature)]{};
    energyReady = Read(base + bot::kAddEnergyRva, current, sizeof(current)) &&
                  std::memcmp(signature, current, sizeof(current)) == 0;
    std::fprintf(log, "coop_perks Team Player ready=%d Butter Fingers ready=%d Dead Eye ready=%d\n",
                 Available(Kind::TeamPlayer), Available(Kind::ButterFingers), Available(Kind::DeadEye));
}
}  // namespace perks
