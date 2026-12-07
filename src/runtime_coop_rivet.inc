// Dead Space 2 United by Richard Hafer.
namespace rivet {
// 0.1.3.332: the Rivet Gun stasis on hit is gone; the bench Special gives full-auto only.

// Full-auto trigger (0.1.3.329; the Rivet Special since 0.1.3.331): hold the Rivet Gun's trigger and we blank his own pad's fire bit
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
    // 0.1.3.331: full-auto is the Rivet Gun bench Special. Single-player story needs that
    // cell filled; elsewhere the INI alone drives it. TEST forces it.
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
