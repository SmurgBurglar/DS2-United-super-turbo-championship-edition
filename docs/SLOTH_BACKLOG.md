# Sloth backlog: triage of the 17 requests (session of 2026-12-08)

Worktree: `C:\claude\DS2-United-main-browser\sloth\DS2-United`, branch `sloth-work` at
`b839172` (0.1.3.338). NOTE: the worktree lives in the subfolder `DS2-United` because
`sloth\unsloth-tmp` is locked by the running unsloth process; `git worktree add ../sloth`
failed with "already exists".

Status key: DONE = changed in this session / EXISTS = already in the mod / PLAN = concrete
approach found, needs implementation / BLOCKED = needs an asset or a machine capability.

No C++ was changed or pushed this session: this PC has no type-check toolchain
(`i686-w64-mingw32-g++` is missing; a portable GCC 16.2 was installed at
`C:\claude\mingw32\mingw32` but it mis-parses `<atomic>` in this TU even on the clean
tree, while the project baseline is Linux GCC 13 - typecheck.sh). Pushing un-typechecked
C++ would violate the repo routine and the auto-update build. Fix: install
`g++-mingw-w64-i686` in WSL (needs the sudo password) or run typecheck in a Linux session.

---

## 1. Worktree in C:\claude\DS2-United-main-browser\sloth
STATUS: DONE (with a caveat). `git worktree add ../sloth -b sloth-work auto-update-local`
failed because `sloth\unsloth-tmp` exists and is locked by the running unsloth process,
so the worktree was created at `sloth\DS2-United` on branch `sloth-work` at b839172
(0.1.3.338). It is a full checkout, ready for work and pushes.

## 2. PS4 controller icons alongside the Xbox icons (.dat/.str)
STATUS: BLOCKED on art. The twitcher port (tools/build_variants.py) packages the game's
OWN retail assets - DS2 ships no PS4 icon art. The UI reads item icons through the item
data's VFX/effect GUIDs (docs/DS2_UI_NOTES.md: +0x23C InventoryUnhighlightedVFX etc.).
PLAN: user supplies PS4 button/icon PNGs -> convert to the game's texture format ->
build an override .str package the same way build_variants.py builds the twitcher package
(game-derived files stay out of the repo; packages ship as downloads). Alternative quick
path: re-tint the existing icons at runtime through the rigcolor upload hook (the curse
icon fallback pattern in runtime_coop_buffs.inc).

## 3. Custom font in-game (.dat/.str)
STATUS: PARTLY EXISTS + PLAN. The RIG-shop overlay already supports a custom font
(0.1.3.324-328: `[Store] Font=` + a .ttf/.otf installed by the script, GDI-drawn).
In-game (world/HUD) fonts are a different path: they are streamed from the DATs.
PLAN: locate the font stream GUIDs in the DAT (the unpacked @archive.xml files in the
session folder can be searched for font/ttf entries), then ship an override package or a
stream replacement; needs disassembly of the font loader to confirm how the game picks
the face. Investigation task, no repo change until the GUIDs are known.

## 4. Buff markers flash before disappearing
STATUS: PLAN (small-medium). Markers are the beacon code in src/runtime_coop_buffs.inc
(0.185: main-menu Marker; per-frame alpha/glow already written around line 5809; the
effect element's RGBA sits at +0x8C per the fxprobe notes). PLAN: in the marker tick,
when the buff has < ~3 s left, oscillate the element alpha (or +0x8C colour) each frame
instead of the current steady fade. Type-check + in-game test needed.

## 5. Stagger immunity while Berserk
STATUS: BLOCKED (needs the user's machine). The probe is wired (buffs::ProbeHit from
runtime_coop_hits.inc:722 dumps 0xC0 of DamageData for the first 12 hits on Isaac and 12
of his melee while Berserk runs). DS2_UI_NOTES.md:430 has the DamageData layout (+0x50
amount, +0x58 body part, +0x94 inflictor flags) and says stagger is data-driven
(playerPainStateTable / fullBodyPain / upperBodyPain, no single hit flag). NecroPlayer::
ShouldProcessDamage (0xC71A60) gates HandleDamage AND RespondToDamage together, so it
can't give stagger-only immunity. Next session: play with Berserk on, read
DS2United.log "stagger probe" dumps, find the pain field, gate it in the hits hook.

## 6. DS3 four-limb slasher rush animation
STATUS: PLAN (large, asset work). Tools exist: C:\claude\dsTools has "Dead Space 3"
extracts and .bms scripts. PLAN: extract the DS3 slasher rush anim bank, port it through
tools/build_anim_banks.py + a donor record like the twitcher port (build_variants.py
pattern: bank from the package file + donor), then bind it to a slasher variant.
Multi-session; needs the donor/record plumbing the twitcher port established.

## 7. Enhanced (original Dead Space 2008) slasher model
STATUS: BLOCKED on assets. dsTools has DS2/DS3 extracts but no Dead Space 1 model rips.
PLAN: same donor pipeline as #6 once DS1 mesh/anim assets are available (user must
supply or point at a DS1 extract).

## 8. Q / R and LB / RB move the resolution option by 8 entries
STATUS: PLAN (medium). Native settings work already exists: src/settings/
(native_menu.inc, display_mode_probe.inc, options.inc; 0.1.3.307-314 extended, scrolled
and read the native Visuals rows, resolution+refresh split probed). PLAN: in the Visual
settings menu's resolution row handler, map Q/R (keyboard) and LB/RB (gamepad) to
selected-index -= 8 / += 8 with clamp-or-wrap, reusing the row formatter/handler RVAs
the probe already logs.

## 9. Grab QTE: A/B/X/Y (pad) or W/A/S/D (keys), fail = 60% of max health, 2 fails = death
STATUS: PLAN (large). Native struggle QTE; related work: coop_grab_transition.h,
0.1.3.315 (native Kinesis grabs), 0.1.3.324 (grab transitions). PLAN: (a) find the QTE
input state machine by disassembly (ds2dis.py needs deadspace2.exe from the user's PC);
(b) replace the "mash use" check with the four button/key presses; (c) on fail apply
damage = 0.6 * player max health through the existing damage/hit path (two fails then
exceed max health => guaranteed fatal, as asked). Tunables go to [Buffs]/[Coop] INI.

## 10. Ripper alt-fire: vertical blade travelling across the floor
STATUS: PLAN (medium). The shared projectile path is documented in
src/runtime_detonator_mines.inc (Gun::Shoot 0x00DC7D30, Fire at vtable +0x2B0, projectile
delegates). PLAN: hook the Ripper's alt-fire to launch a blade projectile with a velocity
along the floor plane (vertical spin visual optional), damaging on overlap via the hit
protocol; tune in-game.

## 11. Line Gun mines: 10 s no-explode + damaging laser between mines
STATUS: DONE. (a) 0.1.3.339 (973ecbc): the game's mine trigger (0xDA2DD0) is hooked and a
born-table refuses the trigger for the first 10 s after a mine is placed. (b) 0.1.3.342:
runtime_coop_linegun.inc DamageTick tests every living enemy of a known kind against the
planned segments (point-to-segment distance) and applies hits::ApplyDamage once per enemy
per tick; ghost copies on non-owner machines are skipped via the reflectable-proxy check.
INI: [Loadout] LineGunLaserDamage (default 20, 0 = show only), LineGunLaserRadius (1 m),
LineGunLaserTickMs (500).

## 12. Twitchy curse: blue glow spot on the enemy; shooting it applies Stasis
STATUS: PLAN (medium-large). kTwitchy exists (src/survival_curses.h: speed bursts).
Effect spawning + per-effect colour is documented (fxprobe: world spawn 0x006A04A0,
element RGBA at +0x8C - the same mechanism colours the limb glow). PLAN: while a necro
is Twitchy, attach a small blue glow effect to it; on a player hit landing on/near that
effect's position, apply Stasis (existing stasis code) to the necro. Needs an effect
GUID pick and a hit-position check; probe session recommended.

## 13. Debug tabs: host grants access per player (+ "all")
STATUS: PLAN (medium). Panel-claim sync between peers already exists
(src/coop_panel_claims.h: Claim with sender/serial/token). Tabs live in
src/runtime_coop_debugmenu.inc (kTabCount, TabName, TEST tab rows since 0.177/0.1.3.330).
PLAN: a row at the top of every tab listing connected peers (and ALL); toggling writes a
per-peer grant replicated like the panel claims; tab actions check the grant for the
calling peer. The host is the only one who can toggle grants.

## 14. TEST tab: enable the RIG store in campaign
STATUS: PLAN (small). The INI already has `[Store] Campaign=0` ("1 = also in the
campaign, not only on a multiplayer map", DS2United.ini line ~1409). PLAN: add a TEST
tab row mirroring the rivet/lineLasers force rows (runtime_coop_debugmenu.inc lines
207-208 pattern) that flips the same runtime flag; INI stays the default.

## 15. Melee weapons via .dat/.str (investigation)
STATUS: INVESTIGATED -> mostly NO, reskins YES. The package/.str pipeline (build_variants.
py) adds/overrides records, textures, anim banks and donors - that is how the twitcher
look arrived. A NEW melee weapon also needs a weapon class + hit logic, which live in
deadspace2.exe, not in the DATs; the mod already grants melee-ish behaviour through
buffs (Berserk 8x melee) and Kinesis throws. Feasible within the pipeline: reskinning
existing weapons/kinesis objects, new anim banks/donors for them. A genuinely new melee
weapon = C++ hooks + assets, not a .dat/.str file.

## 16. Locator reveals necromorph locations in multiplayer
STATUS: PLAN (medium). "Locator" is the zone breadcrumb/locator line (runtime_coop.inc
zone::Tick "ring, locator line, the partners' copy"; locator-vs-bone filtering at
lines ~4801/4852). Necromorph positions are already tracked (bot sense:
src/coop_bot_sense.inc, generated_enemy_catalog.h). PLAN: in co-op, when the locator is
active, point it at the nearest live necromorph (per player) instead of / in addition to
the objective marker; needs the marker-move code path the debug menu already uses
("menu marker: spawned ... placed", runtime_coop_debugmenu.inc ~1334).

## 17. Catalogue every change made to the mod
STATUS: DONE. `docs/CHANGELOG_CATALOG.md` - all 182 commits from the first public
release to 0.1.3.338, oldest first, each line one change (the commit message is the
change description; versions are embedded in the messages).

---

### Suggested order of implementation (each = one version bump + typecheck + test + push)
1. #14 TEST-tab campaign store (small, reuses existing flag) - DONE a153e12 (0.1.3.339)
2. #4 buff marker flash (self-contained, visual) - DONE 9b57bfd (0.1.3.339)
3. #11 line-gun mine arm delay + damaging lasers (extends 0.1.3.329-332 work) - DONE 973ecbc (0.1.3.339) + 0.1.3.342
4. #13 debug-tab access grants (uses existing claim sync)
5. #8 resolution row Q/R + LB/RB (extends settings work)
6. #16 locator reveals necros in MP
7. #12 twitchy glow -> stasis
8. #10 ripper floor blade
9. #9 grab QTE overhaul (needs disassembly of deadspace2.exe)
10. #5 berserk stagger immunity (needs probe to find the stagger site)
11. #2/#3/#6/#7/#15 asset pipeline work (needs user-supplied assets or DAT probing)
