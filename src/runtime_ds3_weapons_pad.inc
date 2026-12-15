// Dead Space 2 United by Richard Hafer.
// The normal trigger fires the DS3 weapon (0.1.3.435). Input filter, game thread
// (runtime_coop_cutscene.inc calls ds3SpecialPad): while this machine's Isaac aims The
// Devil Horns or Bolas Gun, the fire bit on his own pad is blanked, so the donor Plasma
// Cutter / Line Gun never shoots or spends ammo, and each press is handed to Tick as a
// DS3 shot. The filter runs several times a frame and reads back its own write after the
// first, so the live buttons are read once per frame (coop::padFrame), like the Rivet Gun.
// 0.1.3.436: aimed alt fire too (the plasma head turn / line gun mine): blanked, and a
// press fires the DS3 shot. Alt fire without aim is the stomp and stays the game's.
// 0.1.3.439: only the Bolas Gun. The Devil Horns' stream now carries the Hand Cannon's gun
// definition (DS3-extracted/ds3_devil_hand.py), so the game fires it as a Hand Cannon.
// 0.1.3.440 (the user: the bolas "fires nothing", its hits inconsistent): the Bolas Gun's
// trigger, aimed, is pressed as aimed alt fire, the Line Gun's own mine: a real projectile that
// sticks and goes off, with its sound and effects, and synced in co-op like any shot. The DS3
// auto-aimed shot (Tick) is off.
// 0.1.3.441: that mine is the DS3 bolas now: its stream (DS3-extracted/ds3_bolas.py) gives it the
// values of DS3's firingmodule_tesla_bolas_bounce projectile (15 m/s, light gravity, spin, bounces,
// explodes on an enemy or the second bounce, 1 m splash).
namespace specials {
LONG padRemapped = 0;
volatile LONG padBlanked = 0;
void PadTick() {
    static LONG lastFrame = -1;
    static DWORD lastAt = 0;
    static bool prevFire = false, prevAlt = false, blank = false, blankAlt = false;
    const uint32_t me = LocalCampaignPlayer();
    uint32_t controller = ~0u, dm = 0;
    if (!available || !me || Equipped(me) != 2 || !Read(me + 0x41C, &controller, 4) || controller >= 16 ||
        !Read(base + bot::kDeviceManagerRva, &dm, 4) || !dm) {
        prevFire = prevAlt = blank = blankAlt = false;
        return;
    }
    const uint32_t slot = dm + bot::kPadBase + controller * bot::kPadSize;
    uint16_t b = 0;
    if (!Read(slot + 0x10, &b, 2)) return;
    const LONG frame = InterlockedCompareExchange(&padFrame, 0, 0);
    const DWORD now = GetTickCount();
    if (frame != lastFrame || now - lastAt >= 50) {   // the live buttons, once a frame
        lastFrame = frame;
        lastAt = now;
        const bool aim = (b & bot::kAim) != 0, fire = (b & bot::kFire) != 0, alt = (b & bot::kAltFire) != 0;
        if (!kNativeBolas && aim && ((fire && !prevFire) || (alt && !prevAlt))) InterlockedIncrement(&padShots);
        prevFire = fire;
        prevAlt = alt;
        blank = aim && fire;
        blankAlt = aim && alt;
    }
    uint16_t out = b;
    if (kNativeBolas) {   // the trigger, aimed: the mine (alt fire); alt fire stays alt fire
        if (blank) {
            out = static_cast<uint16_t>((out & ~bot::kFire) | bot::kAltFire);
            if (out != b && InterlockedIncrement(&padRemapped) == 1) gate::Event("DS3 weapons: Bolas Gun trigger pressed as the bolas (the mine with DS3 bolas values, aimed alt fire)");
        }
        if (out != b) WriteBytes(slot + 0x10, &out, 2);
        return;
    }
    if (blank) out = static_cast<uint16_t>(out & ~bot::kFire);
    if (blankAlt) out = static_cast<uint16_t>(out & ~bot::kAltFire);
    if (out != b && WriteBytes(slot + 0x10, &out, 2)) InterlockedIncrement(&padBlanked);
}
}  // namespace specials
