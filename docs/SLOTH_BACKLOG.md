# Sloth backlog: triage of the 17 requests (session of 2026-12-08)

Worktree: `C:\claude\DS2-United-main-browser\sloth\DS2-United`, branch `sloth-work` at
`b839172` (0.1.3.338). NOTE: the worktree lives in the subfolder `DS2-United` because
`sloth\unsloth-tmp` is locked by the running unsloth process; `git worktree add ../sloth`
failed with "already exists".

Status key: DONE = changed in this session / EXISTS = already in the mod / PLAN = concrete
approach found, needs implementation / BLOCKED = needs an asset or a machine capability.

Toolchain UPDATE (0.1.3.344 session): `g++-mingw-w64-i686` is now installed in WSL
(GCC 13-win32, matches the project baseline), so C++ can be type-checked here again.
The old blocker (portable GCC 16.2 at `C:\claude\mingw32\mingw32` mis-parsing `<atomic>`
even on the clean tree) no longer applies.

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
STATUS: DONE (0.1.3.339, 9b57bfd). Each machine tracks when it first saw a beacon drop;
in the last seconds ([Buffs] BeaconFlashSeconds, default 5) the drawn beacon's colour and
the Marker's glow + alpha pulse at ~3 Hz. Wire untouched, so old partners degrade fine.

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
STATUS: BANK BUILT, BINDING PENDING. (0.1.3.344: the enemy catalog tooling the binding
step needs is fixed and regenerated - tools/build_enemy_catalog.py now matches
pipe-joined class aliases, and tools/llvm_bases_dictionary.py builds the
name-hash/inheritance dictionary from the llvm-pdbutil TPI dump without admin DIA COM
registration. analysis/catalog now holds 6 TSVs + JSON: 1097 enemy targets over 33
classes, 2123 funcspawn targets.) The DS3 clips (zombie_charge_loop 56 f, zombie_charge_attack
59 f, from DS3 zombie_attack.bnk + ds3_zombieb.rcb) are staged in variants/anims/scenes/
zombie_attack/ and the bone sets match the DS2 rig 51/51. build_anim_banks.py now builds
ds2coop_zombie_attack.bnk (266132 bytes): the retail bank comes out of zomb_cct/slasher.str in
DS2DAT9 (the BNK asset is embedded per character stream; there is no standalone bank in any
DAT), both charge actions are replaced at priority 1 over the retail base, and a scene folder
can now name its own rig via rig.json (the slasher bank masks 0x57ED80F9, which lives in
zombieb.rcb, not player.rcb). REMAINING: embed the bank through the pool (variant_pack.py
build) and bind it to a slasher variant - blocked on this machine because variants/packs and
the full enemy catalog (analysis/catalog/entities.jsonl) are not here; the installed pool in
<game>\randomizer\ (05.12.) predates this work. Needs the machine/folder that holds the
twitcher/severed pack inputs, or a legacy ds2_variants.json migration with the skin files.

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
STATUS: DONE (0.1.3.343, 608cd55; build fix 0.1.3.345, 67d0468). namespace access in
src/runtime_coop_debugmenu.inc: an ALL row plus one row per partner sits on top of every tab
(host only, hidden in solo); Space toggles, the grants go out over the side channel as an
80-byte 'DGRT' packet about once a second and when the partner list changes (runtime_coop.inc
receive loop, debugmenu::access::OnBytes); each client's Allowed() gates opening the menu and
the menu closes itself when the grant is taken away. New partners start denied; denying one
partner while ALL is on turns ALL off and grants everyone except that one.

## 14. TEST tab: enable the RIG store in campaign
STATUS: DONE (0.1.3.339, a153e12). TEST-tab row forces the shop open on campaign maps
(storeCampaignForce); the INI [Store] Campaign default is untouched. Two build fixes
followed (00e92dc, cf2531d = 0.1.3.340/341).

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

## 18. Line Gun bench Special: the mines pull enemies toward them (new task, session of 2026-12-09)
STATUS: DONE (0.1.3.347). PullTick in src/runtime_coop_linegun.inc: while the bench Special is
filled (rigSpecial::lineOwned, or the TEST tab's force), every living enemy within
LineGunPullRadius metres of a placed mine takes a kinesis-marked hit every LineGunPullMs
aimed at that mine - the same machinery as Repellant (repel::Strike: hitmsg's DamageData
template, superk::CallHit/JointOf, inflictor 0x40000) with the direction (+0x70) reversed toward
the mine and the push (+0x7C) at LineGunPullForce, so the game's own knockback drags the enemy
to the mine. Amount is LineGunPullDamage (default 0: drags without cutting). Per-enemy throttle
(32 slots), ghost copies and phantoms skipped, the dead left alone. INI: [Loadout] LineGunPull /
LineGunPullRadius (6) / LineGunPullForce (12) / LineGunPullMs (400) / LineGunPullDamage (0).
Not yet seen in game: whether a 0-amount hit still carries its push is the first thing the log
("linegun: pull:") will say next session; refused/fault counts are in the same line.
UPDATE (0.1.3.349): the log answered it - it does not. The user's first game run (2026-12-09):
one hit "taken" with no drag, the rest "refused" by the game's gate, and the user: the pull
"never did". PullTick now moves the bodies itself (bot::MoveEntity, the way Repellant's throw does
in the same version): a 20 Hz scan drags every living enemy in reach toward its nearest mine at
LineGunPullForce/4 m/s, stopping 0.45 m short; the kinesis-marked hit keeps its pullMs throttle as
the reaction/cut bonus. STATUS: DONE (0.1.3.349).

## 19. Repellant's push was never finished (the user, 2026-12-09)
STATUS: DONE (0.1.3.349). The killing hit's direction (+0x70) and push (+0x7C) never moved a body -
the game's knockback is not part of the CallHit path (the mine pull's log said the same). repel now
launches every killed body itself: LaunchThrow registers it at the kill (the done path and the quiet
health-set path) with a speed of 1 + RepellantForce x 0.15 m/s away from Isaac and a little up;
ThrowTick (every frame, even after the buff ends) integrates the arc under gravity and writes the
position with bot::MoveEntity until the body is back at its launch height, 2.5 s pass or the entity
goes. 32 slots, the oldest recycled. The Ubermorph is still only torn at (it regrows).

---

## 20. The modded detonator's alt-fire mine stopped arming with its animation (the user, 2026-12-09)
STATUS: DONE (0.1.3.353). A proximity mine was armed shut - the hooked frame step wrote state 1
directly (kMineRequestedState/kMineCurrentState) and called CallArm instead of running the game's
own step, so no opening move or armed loop played, and the user asked to undo that and keep the
mine's laser off. OnMineStep/CallArm and the stepHook are removed, so each remembered mine now runs
the game's native frame step: it plays its opening move (spec+0x128) and armed loop (spec+0x12C) and
arms itself (flag bit 0 + sensor). The laser stays off - the laser-layout hook still skips the
laser layout and the beam-effects hook still forces the beams off for proximity mines, and the
touch/body/trigger (arm hold) hooks are untouched, so players stay safe. STATUS: DONE (0.1.3.353).

## 21. 0.1.3.352's Line Gun mine pull broke the build (the user, 2026-12-09)
STATUS: DONE (0.1.3.354). f7e3241 introduced RefreshMines - collect the placed mines whenever the
lasers OR the pull are active, so a laser-off (LineGunMineLasers=0) gun still drags - at line 210,
but 'pull' was still defined ~308 with the kinesis globals, so RefreshMines used it before its
declaration: a hard compile error (C2065 'pull' undeclared) on every build since 0.1.3.352, which is
why the last install stayed on 0.1.3.351. Fix: an extern bool pull; forward declaration up front; the
real definition stays at ~308. Line Gun mine pull and Repellant's repel behave exactly as before - this
only makes 0.1.3.352's change compile again.

## 22. Line Gun: the firing animation plays but no projectile is fired (base-game bug; the user, 2026-12-12)
STATUS: CURED mod-side in 0.1.3.396, the held-fire-through-reload case in 0.1.3.397; the game's own
bugs stay. Confirmed from the 12.12 session logs (they rotate on every start; the line numbers below
are as of 13.12): the hard evidence is the session of 21:53-22:56 (now prev2.log) lines 87029-87219,
the 22:41:23 press with the clip at 6/7, NO reload near it and a fresh tap while aiming. The 21:47:06
"jam?" (session of 21:40-21:47, now prev3.log, lines 15233-15496) is NOT evidence: that press fell
inside the automatic reload and the pad trace shows fire released before the clip refilled, and the
user's mechanic - held fire during a reload fires when the reload finishes - means no shot was owed
there; 0.1.3.397 stops counting such presses. In the 22:41 capture the
item state machine enters the firing state (state 7, the animation runs 766 ms) but Gun::Shoot
(0xDC7D30) is never called: no blade, clip untouched. The pad traces show the fire input reaching
the game untouched (0500 = aim+fire) and the aim machine polled every frame, so it is not the
input; every Gun::Shoot that ran in any session produced a blade and spent ammo (zero "shoot: no
blade" lines), so it is not the projectile code either - the decision branch inside the Line Gun's
item state machine skips the shot while still playing its animation. The user edited a Line Gun ini
setting a minute before the 22:41 jam and confirmed it unrelated. Cure (0.1.3.396): at
LineGunJamFixMs ([Loadout], default 2500 = the old verdict moment, 0 = diagnostics only) after a
press with clip > 0 and no Gun::Shoot, the mod calls Gun::Shoot itself. Every such call is logged
("jam fix: ... the mod called Gun::Shoot itself") and the shot then runs through the game's own
hook, so it gets its usual "shoot:" line as well. A lower window risks double-firing: a legitimate
slow refire once came 1.3-2 s after the press (most likely exactly this reload-completion shot).

0.1.3.397 enforces the user's mechanic: a press that fell inside an automatic reload (clip 0 at the
press) no longer counts toward the verdict or the 0.1.3.396 fix; when the clip is back with fire
still held and no Gun::Shoot within 150 ms of the refill, the mod fires the shot itself ("jam fix:
fire was held through the auto-reload..."); a release before the refill cancels the pending press,
and a new press takes over any pending one and records the clip at the press.

## 23. The weapon fires when not aimed (the user, 2026-12-13)
STATUS: the mod's own fix shots cured in 0.1.3.398; a possible game-side out-of-aim fire is now
logged, not yet cured. The user: fire the weapon, pull the trigger after that, release the aim
button - and the weapon fires when not aimed. Two sources fit: (1) the 0.1.3.396/397 jam fix fired
the owed shot at the window moment whatever the pad did after the press, so a swallowed press whose
aim was let go in the meantime still produced a shot ~2.5 s later, out of aim; (2) the base game may
fire a queued shot after the aim release (never captured on log). 0.1.3.398: every fix shot is gated
on the aim button still being held - a release cancels the pending press and is logged ("jam fix:
the aim button was released before the owed shot - cancelled, no shot fired"), on both the
animation-bug path and the reload-completion path; and every Gun::Shoot the game itself runs while
the aim button is not held is now logged ("shoot: Gun::Shoot ran while the aim button was NOT
held"), so the next occurrence says which side fired. The mod's fix shots can never be confused
with the game's: they always carry their own "jam fix:" line. If the game's own out-of-aim shots
show up there, the next step would be refusing them in the Shoot hook - deliberately not done yet,
because refusing the game's shots risks swallowing legitimate ones.

---

### Suggested order of implementation (each = one version bump + typecheck + test + push)
1. #14 TEST-tab campaign store (small, reuses existing flag) - DONE a153e12 (0.1.3.339)
2. #4 buff marker flash (self-contained, visual) - DONE 9b57bfd (0.1.3.339)
3. #11 line-gun mine arm delay + damaging lasers (extends 0.1.3.329-332 work) - DONE 973ecbc (0.1.3.339) + 0.1.3.342
4. #13 debug-tab access grants (uses existing claim sync) - DONE 608cd55 (0.1.3.343) + 67d0468 (0.1.3.345)
5. #8 resolution row Q/R + LB/RB (extends settings work)
6. #16 locator reveals necros in MP
7. #12 twitchy glow -> stasis
8. #10 ripper floor blade
9. #9 grab QTE overhaul (needs disassembly of deadspace2.exe)
10. #5 berserk stagger immunity (needs probe to find the stagger site)
11. #2/#3/#6/#7/#15 asset pipeline work (needs user-supplied assets or DAT probing)
