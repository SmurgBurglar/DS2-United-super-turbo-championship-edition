// Dead Space 2 United by Richard Hafer.
namespace rivet {
// Inspect the shot itself. The player may switch guns before impact.
uint32_t Target(const void* damage, uint32_t component) {
    const auto data = reinterpret_cast<uintptr_t>(damage);
    uint32_t flags = 0, enemy = 0;
    float amount = 0;
    if (!data || !Read(data + 0x94, &flags, 4) ||
        (flags & coop_killstats::kGunBits) != 0x4000 ||
        coop_killstats::Classify(flags, false) != 9 ||
        !Read(data + 0x50, &amount, 4) || !std::isfinite(amount) || amount <= 0 ||
        !progress::VictimCounts(component, &enemy)) return 0;
    const uint32_t player = bot::HumanBehind(damage);
    return player && player == LocalCampaignPlayer() ? enemy : 0;
}

void Slow(uint32_t enemy, uint32_t component) {
    uint32_t owner = 0;
    float health = 0;
    if (loadout::iniPath.empty() || !progress::VictimCounts(component, &owner) || owner != enemy ||
        !Read(component + hits::kHealthCurrent, &health, 4) || !(health > 0) ||
        gadgets::TimeMultiplier(enemy) < 0.99f) return;
    // Only read on eligible impacts. Never replace a stronger or ongoing slow.
    const unsigned ms = GetPrivateProfileIntA("Loadout", "RivetStasisMs", 400, loadout::iniPath.c_str());
    if (!ms || ms > 2000) return;
    // Single-player story: the RivetGun bench Special upgrade must be filled
    // first. Outside single-player story the INI alone drives it (0.1.3.317).
    if (NetRole() == 0 && play::StoryCoop() && !buffs::rigSpecial::rivetOwned) return;
    const float seconds = ms * 0.001f * escalation::StasisFactor(enemy);
    if (!(seconds > 0) || !std::isfinite(seconds)) return;
    const bool applied = bot::ApplyKongStasis(enemy, 0.5f, seconds);
    if (applied) hits::SendKongStasis(enemy, 0.5f, seconds);
    static unsigned lines = 0;
    if (lines < 20) {
        ++lines;
        gate::Event("rivet stasis: %08X %.3f s %s", enemy, seconds, applied ? "requested" : "manager unavailable");
    }
}
}
