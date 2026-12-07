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

// Full-auto trigger (0.1.3.329; with the Rivet Special since 0.1.3.331): hold the Rivet Gun's trigger and we blank his own pad's fire bit
// for one frame every [Loadout] RivetFullAutoMs; the device layer writes it back from live input
// next frame, which is a fresh press. Only ever clears the bit, so Super Kinesis' mask still wins.
constexpr uint32_t kRivetVtableRva = 0x1778A78;   // runtime_stats.inc: Rivet Gun gun class
volatile LONG force = 0;   // the TEST tab forces full-auto on even with [Loadout] RivetFullAuto off

void PadTick() {
    if (loadout::iniPath.empty()) return;
    static DWORD iniAt = 0, lastPulse = 0;
    static bool want = true;
    static unsigned delayMs = 120, logged = 0;
    const DWORD now = GetTickCount();
    if (!iniAt || static_cast<LONG>(now - iniAt) >= 5000) {   // re-read the settings every 5 s
        iniAt = now;
        want = GetPrivateProfileIntA("Loadout", "RivetFullAuto", 1, loadout::iniPath.c_str()) != 0;
        delayMs = unsigned(GetPrivateProfileIntA("Loadout", "RivetFullAutoMs", 120, loadout::iniPath.c_str()));
        if (delayMs < 60) delayMs = 60;
        if (delayMs > 400) delayMs = 400;
    }
    if (!(want || force) || !inLevel) return;
    // 0.1.3.331: full-auto is part of the Rivet Gun bench Special, the same cell as the stasis.
    // Single-player story needs that cell filled; elsewhere the INI alone drives it. TEST forces it.
    if (!force && NetRole() == 0 && play::StoryCoop() && !buffs::rigSpecial::rivetOwned) return;
    const uint32_t me = LocalCampaignPlayer();
    uint32_t activeRef = 0, vt = 0;
    if (!me || !Read(me + bot::kActiveItem, &activeRef, 4) || activeRef <= 0x10010) return;
    if (!Read(activeRef - 0x10, &vt, 4) || vt != base + kRivetVtableRva) return;
    if (tk::LocalHeldBody()) return;   // a grabbed pack is released by the fire trigger: leave it alone
    uint32_t controller = ~0u, dm = 0;
    if (!Read(me + 0x41C, &controller, 4) || controller >= 16 || !Read(base + bot::kDeviceManagerRva, &dm, 4) || !dm) return;
    const uint32_t slot = dm + bot::kPadBase + controller * bot::kPadSize;
    uint16_t b = 0;
    if (!Read(slot + 0x10, &b, 2) || !(b & bot::kFire)) return;   // not held (or Super Kinesis masked it)
    if (static_cast<LONG>(now - lastPulse) < int(delayMs)) return;
    const uint16_t off = b & ~bot::kFire;
    if (!WriteBytes(slot + 0x10, &off, 2)) return;
    lastPulse = now;
    if (logged < 3) { ++logged; gate::Event("rivet full auto: blanked the fire bit for a frame every %u ms", delayMs); }
}
}
