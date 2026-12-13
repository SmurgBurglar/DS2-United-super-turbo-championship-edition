# DS2 United: notes for Claude sessions

Dead Space 2 United is a C++ mod DLL (32-bit, MSVC on the user's PC) for Dead Space 2 (Steam app 47780):
co-op, Survival waves with buffs/curses, a RIG store, bots, a debug menu, effect/colour tools. The
user plays and tests; they report results with logs, crash files and screenshots. They write short,
informal messages: act on them, don't make them repeat themselves.

## The routine after EVERY change (the user expects all of it, unasked)

1. **Bump the version**: the base mod's release, then this fork's build number (`0.1.3.227`: base 0.1.3, build 227). Each change raises the last number by one; merging a new base release replaces the first three. Both places must match:
   - `src/united_version.h` (`DS2UNITED_VERSION`)
   - `tools/RandomizerConfig/RandomizerConfig.cs` (`ReleaseVersion`)
2. **Type-check** both DLL halves: `tools/claude/typecheck.sh` (no output under the `==` lines = clean).
3. **Run the relevant tests** (see below) and the configurator compile if a .cs file changed.
4. **Commit and push to the `auto-update` branch** of this fork. The user's PC installs that branch
   automatically (see "Automatic updates"), so a push IS the release. Commit message:
   `DS2 United 0.xxx: <what changed>`.
5. **Update the test checklist** artifact https://claude.ai/artifact/ArSKLYVVUV1rYnwYWwZnnP
   (read it first in a new session; publish with `url` set to that link). Its data is a `GROUPS`
   array of `[title, [[key, text], ...]]`: a "Still open" group at the top, then one group per
   version, newest first. Each entry says exactly what to do in game and what the log should show.
6. Tell the user briefly what changed, what to test, and that it installs itself within ~10 min of
   the game being closed. Say plainly what was only type-checked vs. seen working in game.

Never put game-derived files (.str packages, the exe, textures) in the repository: this branch is
public. Packages built by tools/ (e.g. `ds2coop_marker.str`, `ds2coop_curse_icons.str`) are sent to
the user as downloads. Never share the user's personal details with external services.

## Building and testing on Linux

- Type check: `tools/claude/typecheck.sh` (MinGW i686; `__try/__except` rewritten in a temp copy;
  `tools/claude/fakeinc` stands in for headers MinGW lacks).
- Unit tests (`tests/*.cpp`, header-only logic):
  `g++ -std=c++20 -O1 -w -D_stricmp=strcasecmp -D_strnicmp=strncasecmp -include strings.h -Isrc tests/X.cpp -o /tmp/t_X && /tmp/t_X`
  (coop_arena_tests also needs `-Dsscanf_s=sscanf`). Common suites: survival_tests,
  survival_buffs_tests, survival_curses_tests, coop_debug_tests, coop_shop_tests,
  coop_killstats_tests, coop_lobby_tests, coop_browser_tests, coop_browser_menu_tests, coop_voip_tests, coop_gadgets_tests,
  coop_arena_tests.
- Configurator: `mcs -nologo -target:exe -out:/tmp/cfg.exe -r:System.dll -r:System.Core.dll -r:System.Drawing.dll -r:System.Windows.Forms.dll tools/RandomizerConfig/*.cs`
- INI defaults that change are recorded in `tools/ini_default_history.txt`; new INI keys get a
  comment in the INI and an entry in the configurator's `Curated.cs`.
- Disassembly (only if the user supplies their deadspace2.exe): `tools/claude/ds2dis.py`.
- Gotcha: `near`/`far` are Windows macros; don't use them as names.

## Automatic updates (working since 0.207)

`tools/auto_update.ps1`, scheduled every 10 min by `tools/install_auto_update.cmd` (`off` removes
it). It checks the GitHub API for a new commit on `auto-update`, skips while deadspace2.exe runs,
downloads the commit's zip and runs `update_ds2united.ps1 "<zip>" -KeepZip -NoPause`. That script is
now the only update/install script (it replaced `install_ds2united.cmd`, `update_deck.cmd`/`.ps1`,
`install_ds2united_pc_and_deck.ps1`, `update_ds2united_nolaunch.cmd`; the `build_*.cmd` scripts are
unchanged): it builds, puts the build in `C:\claude\releases\DS2-United-<version>`, installs into the
game folder keeping the user's INI values, copies the same files to the Steam Deck over SSH (address
in `deck_host.local`; skipped with a line saying why when the Deck cannot be reached) and reports
which version each device updated from (each install records that in `<game>\DS2United_backup\installed_version.txt`,
with `plugins\DS2UnitedLastRun.txt` as the fallback). Log: `%LOCALAPPDATA%\DS2United\auto_update.log` ("installed <sha>").
Cloud sessions can't reach the user's PC folders (the PC does not offer them); this is the way in.

## Where things are

- `src/coop_plugin.cpp` + `src/observer.cpp`: the two DLL halves; most code is `src/runtime_*.inc`.
- `runtime_coop_buffs.inc`: buffs, Super Kinesis, crawler riders, `beacon` (Marker beacons),
  `fxtest` (debug effect test), `limbglow`, `curseicons`, `ghostair`, `tbox`.
- `runtime_coop_debugmenu.inc`: debug menu; TEST tab rows (0 scan, 1 Marker, 2/3 spawn all,
  4 effect test, 5 effect colour, 6 ghost air, 7 curse icons, 8 curse icons in RIG store,
  9 texture dump).
- `runtime_coop_fxcolor.inc`: effect colours at load (TFXSequencer::PatchInit hook), RGB cycle,
  and (0.210) the effect test's palette: every effect buffer's colour fields, found by GUID in the
  VFX manager table.
- `runtime_coop_rigcolor.inc`: texture upload hook (RIG/visor/blood colours, texture dump).
- `runtime_coop_shop.inc` / `runtime_coop_shopdb.inc`: the store, incl. on the RIG Database page.
- `runtime_survival.inc`, `survival.h`, `survival_curses.h`, `survival_rewards.h`: Survival
  director, waves, breaks, supplies, curses (levels, decade schedule, per-enemy picks synced from
  the host via `runtime_coop_cursepick.inc`), `runtime_coop_escalation.inc` (curse effects/card).
- INIs: `DS2United.ini`, `DS2Survival.ini` (+ others) at the root.

## Current behaviour the user asked for (don't regress)

- Survival break 40 s. Notice at 15 s if nobody has the RIG store open; break ends early after
  20 s once nobody had it open for 5 s straight. Since 0.211 an open store page counts as open
  until it closes (not just 2 s after the last button press).
- Supplies: waves not ending in 0/5 → supply pack (1 medium + 1 small med pack, 2 ammo for carried
  guns); waves ending in 5 → supply bundle; waves ending in 0 → supply drop + power node + large med pack.
- Curses: L1 15%, L2 20%, L3 25%, L4 30% of the wave's enemies; from the 5th occurrence permanent
  at 5%, +5% per further occurrence, cap 50%. Hunted adds an Ubermorph per level. Drought/Poverty
  per enemy. Same cursed enemies on every machine. Schedule: curses on waves 3, 6, 8, constant from
  10; two curses on 13, 16, 18, constant two from 20; and so on per decade.
- RgbCycle off by default.
- Effect test: at most 2 copies per actor (0.1.3.235). Since 0.1.3.236 no effect is blocked (the
  user re-enabled the ones that crashed); a session resumes at the effect that was on when the game
  went down, or after the one tried last.

## Open work (check the checklist's "Still open" group for the full list)

- **Curse icons don't render.** The package (`tools/build_curse_icon_package.py`, 13 icons +
  a control copy of the game's alert icon) loads, effects get slots, but nothing is visible via the
  UI spawn 0x794010, not even the control. 0.211 sets them in the RIG store at the icon's own spawn
  (row 1 keeps its real icon as a positive control); waiting for the user's result + DS2United.log
  + the `plugins\texdump` zip. Fallback idea: repaint an existing, visible icon texture via the
  rigcolor upload hook.
- 0.211 break fix: confirm; ask whether the break also ends with the RIG open on non-store pages
  (only the Database/store page is detectable so far).
- 0.210 effect test colours: confirm every effect recolours (log "colours in X: N field(s) written").
- Diegetic UI visible to other players (survey; partner air timer test).
- Others in the checklist: noclip, POP! rework, Puker cloud, Super Stasis store for co-op, suit
  texture, holograms, Kinesis mine, gadget menu, crash after quit, decompression animation, model
  status, Ishimura rooms.

## Lessons

- Don't guess at causes and ship "fixes" for them; find evidence (log lines, dumps, disassembly)
  first, and add log lines that will settle it on the next run.
- Write to game memory only where the current value looks like what you expect (unguarded tint
  writes crashed the game).
- The user's logs are the main data: keep log lines specific and greppable.
