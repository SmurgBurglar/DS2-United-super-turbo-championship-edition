<p align="center">
  <img src="assets/United_Logo.png" alt="Dead Space 2 United" width="70%">
</p>

> **Version 0.1 is a highly experimental release.** A lot of this has only been
> tested by a handful of people. Expect crashes and bugs, back up your saves,
> and send the logs when something breaks. The settings window and the main
> menu say so too.

# Dead Space 2 United

### DS2PCVR compatibility

United detects [DS2PCVR](https://github.com/chortdev/DeadSpace2VR) in the game folder.
Its native VR settings menu takes priority: United's title/map pictures, native
mode row and recoloured menu archives are bypassed for that launch. Saved United
settings are kept. Use both the updated `DS2United.asi` and United's updated
`dinput8.dll`; the latter disables the MarkerPatch options documented as conflicting
with VR. Keep DS2PCVR's `d3d9.dll` alongside it. These changes address known menu
and configuration conflicts; gameplay compatibility has not yet been verified
in a headset. This does not extend United's executable support beyond its tested
Steam build.

A mod for the PC port of Dead Space 2 that brings co-op to the story and adds
everything around it: survival game modes on the multiplayer maps and in
campaign arenas, companion bots, necromorph players invading the story, and the
enemy randomizer with more enemies per spawn. Every part works solo too, and
every part can be switched off on its own.
> **Story Co-op is still pretty broken. Expect lots of bugs.**

Nothing in the game's files is changed. The plugin runs on its own edition of
the [Marker Patch](https://github.com/Wemino/MarkerPatch), which loads it and
keeps the Marker Patch fixes that work with the mod, and everything happens in
memory while you play.

Before November 2026 this was the Co-op Mod (DS2Coop) and, earlier still, the
Dead Space 2 Randomizer.

<p align="center">
  <img src="assets/screenshots/title_screen.webp" alt="The title screen with the United logo" width="90%">
</p>
<p align="center">
  <img src="assets/screenshots/story_menu.webp" alt="The story menu with new game+ and join co-op" width="45%">
  <img src="assets/screenshots/suit_select.webp" alt="Suit select with every campaign suit and the profile level" width="45%">
</p>

## What it does

Everything except Invasion can be played solo and offline, and nearly every
part can be switched off or tuned in the settings window.

### Bots

Up to three AI companions who follow you and can do almost anything a player
can: shoot with every weapon, stomp, punch, use kinesis and stasis, loot, heal
and shop. They react to what happens around them, and each one can have its own
personality: name, favourite weapons and suits, aim, courage, pace and a bit of
trolling. Orders sit on the numpad (follow or hold, go there, attack target,
hold fire, attack or cover formation).

With `[Bot] Mortal=1` the bots can die. A dead bot is back at the end of the
survival wave, at the next checkpoint in the story, or after `MortalRespawnMs` in
the modes without waves; a checkpoint restart or a new level brings it back too.

A partner or bot standing between your camera and Isaac fades out on your screen
(`[Coop] FadeBlockingPlayers`).

### Story mode

- **Co-op** for up to four players through the whole campaign, over LAN or a
  virtual network such as Tailscale, ZeroTier or Radmin. The host leads levels,
  checkpoints and enemies; doors, lifts and scenes wait for everybody.
> **Story Co-op is still pretty broken. Expect lots of bugs.**
- **Invasion** (experimental, off by default): a friend can join as a necromorph
  instead of a human and hunt the others during their playthrough.
- **Enemy randomizer**: every enemy spawn can become a different enemy, through
  the vent and at the spot the level authored, with the room's scripting still
  working. Seeded, so a seed always gives the same run. Enemies a story scene
  uses, or that the level kills by script, are left alone.
- **More enemies**: two, three or four where the level placed one, set per enemy
  type, with a hard cap and a budget. Off by default.
- **Severed enemies** from the DLC: twitchers and the Severed pregnant can show
  up in the campaign.
- **Pregnant broods**: a Pregnant's swarmers can come out as Lurkers, crawlers or
  a pack instead (`[DS2Randomizer] PregnantBroodChance`, 25 % by default).
- **Schematic and workbench shuffle**, scaled ammo and credit pickups.
- **Player stats** (off by default): your guns' magazine size, damage, reload and fire
  rate, and your suit's most health, stasis and air, in percent; per gun if you like.
  In co-op the host's settings apply to everyone, and joining players are told.

### Game modes

The multiplayer menu is replaced by game modes. They run on all seven
multiplayer maps (including the two Outbreak maps) and on nine arenas cut from
the campaign, which are small because the story levels are linear.

The Outbreak maps (Concourse and Academy) are optional. They need
`DS2DAT12.DAT` in the game folder, which comes with Mark's
[Dead Space 2 Multiplayer](https://www.nexusmods.com/deadspace2/mods/181).
Without it they are simply not in the map list. In co-op the map picker refuses
them while any player lacks the file.

- **Survival**: endless waves that get harder, a boss wave at 10, until the team
  runs out of lives.
- **Mercenaries**: as many kills as possible against the clock. Kills and time
  capsules around the map add seconds, lives are endless, the terminal is closed.
- **Objective**: the multiplayer maps' own objectives as PvE against hordes and
  a clock.
- **Hold the Zone**: capture one zone after another while necromorphs try to
  stop you.
- **Supply terminal** (V): suits, weapons, upgrades and gadgets for your
  credits, between waves or at any time if you allow it.
- **Gadgets**: a turret, a stasis mine and a heal field.
- **Power-ups** as in CoD zombies (`[Buffs]` in `DS2Survival.ini`): kills sometimes
  leave a glowing person-tall beacon; walk into it for Max Ammo, a Nuke, Double
  Points or Invulnerability for the whole team, or the Hand Cannon for yourself.
- **Progression** like the original multiplayer: XP for nearly everything that
  matters, unlocking suits and weapons as you play.
- **Dementia**, an optional survival mutator with a sanity meter and
  hallucinations.

### Dead Space 3 weapons (optional pack)

Two weapons from Dead Space 3 as real guns, in the place of two Dead Space 2
variants. They sit in a normal weapon slot and are saved with the game; the normal
Plasma Cutter, Line Gun and Hand Cannon stay as they are.

- **The Devil Horns** (in place of the Brushed Aluminum Plasma Cutter): Dead Space
  3's Hand Cannon, with its model, damage, "pew pew" alt fire and its reload with
  sound. Shots use no ammo.
- **Bolas Gun** (in place of the Brushed Aluminum Line Gun): the trigger throws a
  bolas that bounces and goes off on an enemy. Alt fire throws one that sticks,
  spins, hurts enemies near it and goes off after 3 seconds. It uses Line Gun ammo.

Get them for free at the end of the supply terminal's weapons list, or from the last
two rows of the debug menu's WEAPONS tab. A Brushed Aluminum Plasma Cutter or Line Gun
you already own turns into the Dead Space 3 gun too.

The plugin only holds the code for them. The guns themselves are game data, so they are
not in this repository or the release: they come in a separate pack with an installer
(`install_ds3_weapons.py`, with `--undo` to put the game's files back) that needs
Python 3 and 0.1.3.456 or newer. Without the pack nothing changes.

Not in yet: the Bolas Gun's own Dead Space 3 sounds and trail. Co-op with the two guns
has not been tested; every PC needs the pack.

### Customisation

- Colours for the RIG, inventory, HUD, stasis, kinesis, visor and the menus.
- `DS2UnitedConfig.exe`: every setting with an explanation, the recommended
  value and a warning when a combination does nothing or is risky.
- Enemy speed: every kind of enemy faster or slower, set for the story and for each game
  mode on its own. Scripted scenes, grabs, spawns and vents keep the game's timing.
- **F1** in the game shows every key of the mod.

<p align="center">
  <img src="assets/screenshots/configurator.webp" alt="DS2UnitedConfig.exe, the settings window, on its Bots page" width="80%">
</p>

Every hook checks a byte signature before it is placed, and the log says which
ones went in. An unsupported build of the game is left alone.

### Settings during play

Use **Options → Visuals** for the frame-rate cap and **Options → Controls** for
Quick Turn and button prompts. You can also save those settings in
`DS2UnitedConfig.exe` while the game runs. File changes are picked up on the
next periodic check.

The configurator and INI files also support live changes to weapon and suit
stats, the Survival HUD, markers and radar, voice playback when a pack is
running, Ubermorph regrowth, and Pregnant brood tuning. In co-op, the host
sets gameplay rules and shares Player Stats with partners. Brood changes
start with the next burst and regrowth changes apply on the next regrowth check.

Survival wave rules reload between runs or at level transitions. Buff and
poison tuning reloads at the main menu or while loading. Independent FPS
requires a restart to apply its Direct3D presentation settings. Changes to
startup features such as co-op activation, director activation, randomizer
seed and streaming overrides also require a restart.

## Install

**[Download the latest release](https://github.com/RichardHafer/DS2-United/releases/latest)**

The release brings everything, including its own edition of the
[Marker Patch](https://github.com/Wemino/MarkerPatch) as `dinput8.dll`. It
replaces an official Marker Patch, reads the same `MarkerPatch.ini` and keeps
its fixes and options, except six that work on the same game functions as the
mod; [third_party/MarkerPatch-United](third_party/MarkerPatch-United/README.md)
lists them and why. With the official Marker Patch loaded instead, the mod
stays off and says so.

Close the game and extract the archive into the Dead Space 2 folder, next to
`deadspace2.exe`:

```text
Dead Space 2/
|-- dinput8.dll                 (United's edition of the Marker Patch)
|-- DS2UnitedConfig.exe         (the settings window)
|-- plugins/
|   |-- DS2United.asi
|   `-- DS2United.ini
`-- randomizer/                 (enemy pool and the mod's own game data)
```

Updating from the Co-op Mod: delete `plugins\DS2Coop.asi` (or
`HaferSprawl.asi`). Your settings carry over: the settings window copies a
`DS2Coop.ini` to `DS2United.ini` the first time it opens, and the plugin
reads the old file until then. If the old plugin is still there, the new one
stays idle and says so in `plugins\DS2United.log`. An old INI keeps its own
key choices, so the terminal stays on B there until you change it.

Settings live in `plugins\DS2United.ini`. The easy way to change them is
`DS2UnitedConfig.exe`: every option with an explanation, the recommended
value, and a warning when a combination does nothing or is risky. It only
rewrites the values you changed and keeps a backup of the file.

Loading screens are a little longer than usual. The plugin keeps every enemy
template resident so any enemy can appear anywhere, and it holds the loading
screen until that pool is ready. That is on purpose.

The plugin writes `plugins\DS2United.log`, `DS2Randomizer.log` and
`DS2Bots.log` while the game runs. If something goes wrong, send those with
where you were. Co-op needs the same build of the plugin on every PC.

---

## How the bigger pieces work

Not required reading. This is here so the next person does not have to redo
the research. The comments in the source carry the evidence: addresses,
dumps, and the runs that proved or disproved an idea.

### Replacing an enemy

Every authored spawn goes through one engine function, `FuncSpawn::HandleEvents`.
It looks the spawn packet up by the target's GUID and hands it to the entity
factory. A hook between those two steps swaps the packet for one from a pool
of every enemy record in the game, so the factory builds the replacement
exactly the way it builds the original: same transform, same group, same
stream ownership.

The pool is a stream of the plugin's own, built offline from the game's
archives with every enemy record, its drop lists, dismemberment props and the
character packages they need. It is loaded once and stays resident, which is
why any enemy can appear in any chapter and why the loading screen waits for
it.

Vent spawns are the hard case. A vent arrival is a contract between the spawn
point and the spawning component of the enemy: which vent, which animation,
which spawn-done message. A replacement gets the source's spawning header
bound to its own component, so a Puker climbs out of the Leaper's ceiling vent
with the Leaper's arrival rules. Pairs that cannot be bound are refused rather
than guessed.

### Keeping the scripting alive

A scripted room does not count corpses. It counts death messages, and every
authored enemy carries the name of the message its room waits for. A
replacement carries its donor's name instead, from another chapter, which the
engine's message table does not even know. So the source's message is written
into the replacement's health component after creation, with the reference the
engine would have taken. When that write is impossible, the watchdog registers
the actor and says the message itself the first time the actor's state machine
shows the dead table.

The watchdog also tracks every replacement from creation. One that outlives
its leash is reported with its position; one that never became an NPC, or is
still running a vent state machine after the whole leash, has its death
message said for it; and with `WatchdogKill` on, the rest are killed through
the engine's own `SetHealth(0)`, on the game thread, with vtable and GUID
re-checked first.

One field is deliberately left alone: `MSG_AWARE`. It is the only one of the
four an actor listens for rather than sends, and rewriting it after creation
left listener nodes registered under the donor's hash with nobody behind them.
That was a dispatch crash six level segments later.

### More enemies

A repeat is produced exactly the way the engine produces its own queued retry:
a message carrying the spawner's trigger id, dispatched through the spawner's
own `HandleEvents`. The spawner's count is parked far below its authored
maximum for the duration and put back afterwards, and the per-spawn completion
message is hidden so level logic does not count the copies.

Vent copies are spaced two seconds apart, because a vent carries one enemy at
a time. That collided with retirement: a spawner whose authored maximum is one
is retired by the arrival's own `SpawnDone` and deleted, and two seconds later
there was nothing left to drive. So a hook just before `SpawnDone` parks the
count first, and the last copy lets the spawner retire the retail way.

A room that counts kills counts one per authored spawn: the first death of a
repeated group passes, the copies' deaths are swallowed at the dispatch.

The hard limit is not the multiplier. NavPower, the pathfinding library, gets
one fixed 576 KiB pool from the game, and past roughly 160 navigating enemies
it stops the process with "System ran out of available heap memory". The
plugin hands it a larger pool at creation (`NavPowerPoolKiB`).

### Extra spawns

A spawner is driven once more with the donor forced in the selection hook, and
the actor is moved to the spot the readout printed, the way `FuncSpawn` itself
moves a spawn onto its location entity. A spawner whose authored target is a
prop works too; the packet is swapped like any other. Area rules (`near:20`)
need no spawner at all: they fire on proximity and borrow whichever live
spawner still resolves its own target, preferring ones that spawn props.

### Zone switches at high frame rates

The pool depends on the stock character packages, and the level's stream sets
list the same packages. Whoever loads one first owns it. Above about 95 FPS the
level usually wins, because the pool request waits for a stream update. At the
next area switch the set wants to unload a package the pool still holds, the
package stays at status 3, and the set calls unload again every tick and loads
nothing new: an elevator that never arrives. The heal sits on that status test
and shows the set a package that only the pool still holds as unloaded. The
record stays loaded under the pool's reference, which is the state a capped
game ends up in anyway.

### Loot

Every pickup decides its amount once, in its constructor. A hook right after
that scales the instance, so the shared attribute block is never touched and
nothing is scaled twice. Credit chips are different: their worth is a span in
the shared block, drawn when the chip is picked up, so for those the span is
scaled once per block.

### Workbench shuffle

The game does not store an upgrade node's type on the node. Every consumer
turns the node's name hash into a type through one pure function, and one
inline hook on that function moves what a node awards while the grid, the
connections and the save data stay as authored. The amounts have to follow:
a Capacity cell that now awards Reload would otherwise hand you its 25 rounds
as 25 seconds. The trees are read once at install and every cell is rewritten
with the amount the tree authored for its new stat.

---

## Online games (experimental)

The **in-game server browser** opens with the key left of 1 (`[Browser] Key`, `` ` `` on US
keyboards). SERVERS lists the public games of an online directory and joins one from the main
menu (asking for the password when it has one), JOIN CODE joins with a friend's invite code, and
HOST publishes your game while you host; the game sends the heartbeats itself. The directory's
address is `[Browser] MasterUrl` (default `https://ds2-master.duckdns.org`, the DS2 United directory; `http://127.0.0.1:8787` for one on the same PC) or
the last row of the HOST tab.

The directory itself, a desktop (Tkinter) browser and a command-line helper are in
`tools/master_server/`: `run_master_server.cmd` for this PC only, `run_master_server_lan.cmd` for
your LAN or VPN. See its README for the security model and public deployment (HTTPS reverse
proxy). It lists games and checks passwords; it relays no traffic. While a game is published:

- **Join tickets** (`[Browser] RequireTicket=1`): the directory hands each joiner whose password
  or invite code checks out a short-lived ticket signed for that game and that joiner's address,
  and the host's game lets in only joiners with a good ticket. Typing a published host's address
  past the directory is refused.
- **Version check**: the directory refuses a join between two different DS2 United builds (and
  says which build the host runs), and the host's lobby refuses it too.
- **Same network**: a player behind the host's own router is given the host's LAN address (home
  routers rarely loop traffic to their own public address back inside), so browser joins work at
  home too.
- **Router ports** (`[Browser] OpenRouterPorts=1`): the host's game asks the router by UPnP to
  forward the three UDP ports, and takes the forwards down when it stops publishing. Routers with
  UPnP off, or behind CGNAT, still need the ports forwarded by hand (or a VPN overlay).

Joining connects your game to the host's PC and shares your IP address with it: only join hosts
you trust.

## Code layout

| Area | Start here |
| --- | --- |
| Co-op startup and runtime | [coop_plugin.cpp](src/coop_plugin.cpp) loads the co-op half. [runtime_coop.inc](src/runtime_coop.inc) contains the main update loop. [runtime_coop_startup.inc](src/runtime_coop_startup.inc) installs the feature modules, and [runtime_coop_diagnostics.inc](src/runtime_coop_diagnostics.inc) writes the counters and diagnostics. |
| Randomizer startup and runtime | [observer.cpp](src/observer.cpp) loads the randomizer half. Its feature modules are the other `src/runtime_*.inc` files. |
| Native settings and player controls | [settings](src/settings) holds the [native menu hooks](src/settings/native_menu.inc), [option definitions and INI bindings](src/settings/options.inc), [scrolling logic](src/settings/viewport.h), and [Quick Turn input](src/settings/player_controls.inc). |
| Survival, bots, and RIG store | [runtime_survival.inc](src/runtime_survival.inc) runs waves. [runtime_coop_buffs.inc](src/runtime_coop_buffs.inc), [runtime_coop_bot.inc](src/runtime_coop_bot.inc), and [runtime_coop_shop.inc](src/runtime_coop_shop.inc) handle effects, bots, and the store. |
| Windows configurator | [tools/RandomizerConfig](tools/RandomizerConfig) contains the C# UI. [Schema.cs](tools/RandomizerConfig/Schema.cs) defines its options. |
| Verification and packaging | [tests](tests) contains unit tests, [scripts](scripts) contains their build commands, and [tools](tools) contains asset builders and release utilities. |

To add an option to Visuals or Controls, define the label, value, and INI binding in
[options.inc](src/settings/options.inc), then register the row in `kVisualsOptions` or
`kControlsOptions`. The menu allocates entries from those lists. The installer runs
[build_settings_menus.py](tools/build_settings_menus.py) against the local game
archives to add native value slots to both screens. The viewport scrolls if those
movies are unavailable or the list grows beyond the visible slots. Run
`scripts\build_native_settings_tests.cmd` after changing the layout or row mapping.

## Building

Visual Studio 2022 with the x86 toolchain and Python 3. `build_ds2coop.cmd`
builds `build\DS2United.asi`; `scripts\build_tests.cmd` and the other
`scripts\build_*_tests.cmd` build the unit tests. `tools\vcvars32.cmd` finds whichever edition is installed. safetyhook
needs `std::expected`, hence `/std:c++latest`.

`update_ds2united.ps1` does it all for your own game in one go: it builds the plugin, the settings
window, the merged `DS2United.ini` and (the first time, or with `-Full`) the Marker Patch edition,
places that build in a new release folder under `C:\claude\releases`, installs it into the game
folder (the replaced files backed up under `DS2United_backup\`), copies the same files to the Steam
Deck over SSH, and finishes by saying which version each device updated from. It finds the game in
the usual Steam, EA app and Origin folders or asks once (kept in `install_path.txt`). Your
`plugins\DS2United.ini` is updated, not replaced (`tools\update_united_ini.py`): the settings you
changed stay, new settings arrive with their defaults, and a default the new version changed reaches
the settings you had left alone (each install's defaults are kept as `DS2United_backup\defaults.ini`
to tell them apart). `-KeepIni` leaves the file untouched, `-FreshIni` replaces it with the new
defaults.

The same script takes a new version as a zip: name `DS2-United-main*.zip`, or let it find the newest
one in this folder, its parent, the game folder or Downloads — and it only unpacks one over the
source folder when that zip is newer than what you have building here, so an old download cannot undo
your work (`build\`, `.git\` and `install_path.txt` stay as they are). The Deck step uses OpenSSH key
authentication as user `deck`; the address comes from `-DeckHost` or from `deck_host.local` next to
the script. If the Deck cannot be reached, that step is skipped with a line saying why and the PC
install still stands. `-SkipDeck` skips it on purpose; `-ReportOnly` builds nothing and only reports
what both devices run now.

`build_configurator.cmd` builds `DS2UnitedConfig.exe` with the C# compiler
that ships with Windows (.NET Framework 4), no SDK needed.
`build\DS2UnitedConfig.exe --selftest <copy of an INI>` edits that copy
through the same save path as the window and checks byte by byte that only the
edited values changed. Run it on a copy, never on the game's INI.

The `src/generated_*.h` tables are built from the extracted game data under
`analysis/`, which is not part of the repository; the headers are committed,
so the plugin builds without it. The enemy pool and the other game-derived
streams ship with the release, not with the code.

The Python tools that read and write the game's archives and streams, and what they need, are
described in [docs/TOOLS_SETUP.md](docs/TOOLS_SETUP.md).

Addresses are specific to the Steam build. Signatures are matched at runtime,
so an unsupported build fails safely and reports what it could not find.

## Credits

Made by Richard Hafer.

- The [Dead Space Modding](https://discord.com/invite/sWMRkYJ5JV) community for research, tests and feedback
- [safetyhook](https://github.com/cursey/safetyhook) and [Zydis](https://github.com/zyantific/zydis) for hooking
- Wemino's [Marker Patch](https://github.com/Wemino/MarkerPatch), which the release ships in its own edition (GPL-2.0, source and patch in `third_party/MarkerPatch-United`)
- Mark de Rune's [Dead Space 2 Multiplayer](https://www.nexusmods.com/deadspace2/mods/181) for the Outbreak maps, the game mode row's menu screen and the work on bringing console data to the PC build
- The power-up drops' Marker: the "Dead Space Marker" model from
  [Thingiverse thing:3497406](https://www.thingiverse.com/thing:3497406), licensed
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); reduced to about 6,000 triangles,
  rescaled and recoloured per power-up (`tools/build_marker_mesh.py`, `src/generated_marker_mesh.h`)
- Everyone who played test runs and sent logs

## Licence

Copyright (c) 2026 Richard Hafer. GNU General Public License version 2, see
`LICENSE`, the same licence as the Marker Patch, whose edition in
`third_party/MarkerPatch-United` and the `dinput8.dll` built from it ship with
the mod. Versions before 0.1.2 were published under the MIT licence.
Not affiliated with EA or Visceral Games.
