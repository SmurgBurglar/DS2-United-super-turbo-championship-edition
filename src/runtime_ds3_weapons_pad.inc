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
// 0.1.3.448 (the user: the trigger lost its bouncing bolas once the mine became DS3's sticking
// one): nothing is remapped. The stream now gives the Line Gun's own primary projectile the bounce
// bolas and the mine (alt fire) DS3's ground bolas, so each button fires its own, as in DS3.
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
    if (kNativeBolas) return;   // 0.1.3.448: trigger and alt fire are the game's own (the stream's two bolas)
    if (blank) out = static_cast<uint16_t>(out & ~bot::kFire);
    if (blankAlt) out = static_cast<uint16_t>(out & ~bot::kAltFire);
    if (out != b && WriteBytes(slot + 0x10, &out, 2)) InterlockedIncrement(&padBlanked);
}

// 0.1.3.451 (the user: "no devil horns reload animation"): the Devil Horns is the Hand Cannon, whose
// shots cost nothing and whose ammo type is none, so the game never reloads it, although its hands
// are the Rivet Gun's (PlayerAnimType RivetGun) and its own bank has the open_reload motion. The
// game's test for a manual reload (0x0088C380, cdecl(player)) wants the button, a clip that is not
// full and spare ammo. With the Devil Horns in this machine's Isaac's hands the button is enough.
// The end of the reload (0x0088C500) then adds min(clip space, ammo) = 0 rounds.
constexpr uint32_t kManualReloadRva = 0x48C380, kReloadLatchRva = 0x1C87338, kInputRva = 0x1C1C0AC, kReloadAction = 0x83EEAB39;
constexpr uint32_t kPlayerInput = 0x3C0, kGunReloadRate = 0x3F0;
safetyhook::InlineHook reloadHook;
LONG reloadLines = 0;
__declspec(noinline) bool ReloadPressed(uint32_t player) {
    __try {
        const uint32_t owner = player + kPlayerInput, input = *reinterpret_cast<uint32_t*>(base + kInputRva);
        if (!input) return false;
        const uint32_t id = reinterpret_cast<uint32_t(__thiscall*)(uint32_t)>((*reinterpret_cast<uint32_t**>(owner))[2])(owner);
        return reinterpret_cast<bool(__thiscall*)(uint32_t, uint32_t, uint32_t)>((*reinterpret_cast<uint32_t**>(input))[5])(input, id, kReloadAction);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// 0.1.3.453 (the user: no "reload animation or sfx"): the Hand Cannon's hands reload as the Rivet
// Gun's, with no sound event in them, and its fingers hardly move. The stream now carries DS3's
// reload: the gun's motion, the hands' (pc_1h_engine_fingergun_reload, in a player bank) and its
// sound, which the hands' motion plays. PlayReloadAnim (0x00874470) starts the motion whose id is
// at player+0x464, set when the gun was taken out, so the id is changed there, when the game knows
// the motion (Animated::IsValidStateId) and the field holds the Rivet Gun's.
// 0.1.3.455 (the user: "the devil had no reload still"): the game knew the motion but refused to play it
// (0x013AD730: the state's child node must lie above its root), and the reload ended a frame later. The
// stream's bank is written in that order now (tools/ds2_bnk.py); nothing changes here.
constexpr uint32_t kReloadMotion = 0x464, kRivetReload = 0x3BC21D00, kDs3Reload = 0xC50A2322, kValidStateRva = 0x34D500;
__declspec(noinline) bool KnowsMotion(uint32_t player, uint32_t id) {
    static const unsigned char kSite[] = {0x8B, 0x89, 0x94, 0x01, 0x00, 0x00, 0x32, 0xC0};   // mov ecx,[ecx+194h] / xor al,al
    unsigned char now[sizeof(kSite)]{};
    if (!Read(base + kValidStateRva, now, sizeof(now)) || std::memcmp(now, kSite, sizeof(kSite))) return false;
    __try {
        return reinterpret_cast<bool(__thiscall*)(uint32_t, uint32_t)>(base + kValidStateRva)(player, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void UseDs3Reload(uint32_t player) {
    uint32_t id = 0;
    if (!Read(player + kReloadMotion, &id, 4) || id == kDs3Reload) return;
    const bool known = KnowsMotion(player, kDs3Reload), ours = id == kRivetReload;
    const bool set = known && ours && WriteBytes(player + kReloadMotion, &kDs3Reload, 4);
    static LONG lines = 0;
    if (++lines <= 10)
        gate::Event("DS3 special weapon: the Devil Horns' hands reload with %s (was %08X, DS3's motion %s)",
                    set ? "DS3's motion" : "the game's", id, known ? "loaded" : "NOT loaded");
}
bool __cdecl OnManualReload(uint32_t player) {
    if (reloadHook.ccall<bool>(player)) return true;
    uint32_t flags = 0, latch = 0, ref = 0;
    if (!player || player != LocalCampaignPlayer() || Equipped(player) != 1) return false;
    if (!Read(player + 0x298, &flags, 4) || (flags & 0x10) || !Read(base + kReloadLatchRva, &latch, 4) || (latch & 1)) return false;   // the game's own two refusals
    float rate = 0.0f;   // the motion's speed: without one it would never end
    if (!Read(player + bot::kActiveItem, &ref, 4) || ref <= 0x10010 || !Read(ref - 0x10 + kGunReloadRate, &rate, 4) ||
        !(rate >= 0.2f && rate <= 10.0f) || !ReloadPressed(player)) return false;
    UseDs3Reload(player);
    if (++reloadLines <= 10) gate::Event("DS3 special weapon: the Devil Horns reload (speed %.2f)", rate);
    return true;
}
void InstallReload(FILE* log) {
    // push ebx / push edi / mov edi,[esp+0Ch] / mov ecx,[edi+0CECh] / xor al,al / xor edx,edx
    static const unsigned char kSite[] = {0x53, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x8B, 0x8F, 0xEC, 0x0C, 0x00, 0x00, 0x32, 0xC0, 0x33, 0xD2};
    hook_site::Install(log, "DS3 Devil Horns reload", base + kManualReloadRva, kSite, sizeof(kSite), reinterpret_cast<void*>(OnManualReload), reloadHook);
}
// 0.1.3.456 (the user: "the bola fires from the left of the gun"): a Line Gun fires its line of
// projectiles with 0x00DDB0A0 (thiscall(gun, count, width, ...)): the first leaves half the gun's width
// to the left of the middle, the others in even steps to its right. The Bolas Gun fires one, so it
// always left from the left end. One projectile of the Bolas Gun gets a line without width.
constexpr uint32_t kFireLineRva = 0x9DB0A0;
safetyhook::InlineHook fireLineHook;
void __fastcall OnFireLine(uint32_t gun, void*, uint32_t count, float width, uint32_t across, uint32_t marked, uint32_t super) {
    if ((count & 0xFF) == 1 && Variant(gun) == 2) {
        static LONG lines = 0;
        if (++lines <= 3) gate::Event("DS3 special weapon: the Bolas Gun fires from the middle (the Line Gun's width was %.2f)", width);
        width = 0.0f;
    }
    fireLineHook.thiscall<void>(gun, count, width, across, marked, super);
}
void InstallFireLine(FILE* log) {
    // push ebp / mov ebp,esp / and esp,-10h / sub esp,64h / push ebx / mov bl,[ebp+8] / push esi
    static const unsigned char kSite[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x64, 0x53, 0x8A, 0x5D, 0x08, 0x56};
    hook_site::Install(log, "DS3 Bolas Gun fire line", base + kFireLineRva, kSite, sizeof(kSite), reinterpret_cast<void*>(OnFireLine), fireLineHook);
}
}  // namespace specials
