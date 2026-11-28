# Dead Space 2 (PC) user interface: reverse-engineering notes

What is known about how Dead Space 2 draws and drives its user interface, gathered while
building DS2 United (the RIG store, the power-up timer, the hint cards). Written to be useful
beyond this mod. Each fact says where it was seen; "confirmed" means it was observed in a running
game (a log or a crash), "static" means read from the code only.

Addresses are virtual addresses in the retail Steam `deadspace2.exe` (image base `0x00400000`).
The mod's sources write RVAs (`VA - 0x400000`), e.g. `kSpawnRva = 0x794010` is VA `0x00B94010`.
`thiscall` = `ecx` is the object; `cdecl` = caller pops.

## 1. The two kinds of UI

Dead Space 2 has two separate UI systems, and most features only touch one:

| Kind | What | How it is drawn |
|---|---|---|
| **Flash (Scaleform) screens** | Front end, main menu, pause menu, settings, PC button prompts, popups | Flash movies identified by a 4-character screen id; the game calls ActionScript functions in them by name through one dispatcher (section 2) |
| **Diegetic 3D UI** | The RIG menu (inventory, map, Database/logs, objectives), the store, the bench, the air meter, pickup prompts | Effects ("VFX") spawned by GUID into the world and attached to Isaac or a menu frame, plus text objects (sections 3 to 6) |

In-level HUD and RIG work never went through the Flash dispatcher in any log: a survival session
(map `mp_bomb`) and a chapter 1 session (`ch01_hos`, several tutorials shown) logged only the
loading screen and the pause menu while in a level.

## 2. The Flash screen dispatcher: `0x005C9FC0`

Every call the game makes into a Flash screen's ActionScript by function name passes here.
Confirmed by a probe that hooked its first instruction and logged each name once
(`runtime_coop_buffs.inc`, `[Buffs] UiProbe=1`, log of 26.11.).

- Head: `sub esp,98h / cmp dword ptr [0202F7C8],0 / je ...`. The global at `0x0202F7C8` must be
  non-zero, or the call is skipped (the Flash player is up).
- `cdecl`. Arguments as seen at entry, where `[esp+4]` is the first:

  | Arg | Seen | Meaning (confidence) |
  |---|---|---|
  | 1 | `char*` | ActionScript function name (confirmed) |
  | 2 | 0, once a stack pointer | unknown; 0 on almost every call |
  | 3 | pointer to a 4-character id | the screen: `FE01`, `PC01`, `SP01`, `SP10`, `SP99`, `GPOP` (confirmed as text) |
  | 4 | 0 to 3 | argument count (confirmed against the calls below) |
  | 5... | pointers or values | the ActionScript arguments, as many as arg 4 says |

  The function checks arg 4 against `0..0x1F` (`cmp ebp,20h`, a fixed array of 32 arguments) and
  reports an error otherwise. With a non-zero arg 2 it first calls `0x005C7340`.

- Callers pass the string arguments as plain `char*`: `createPCHelpText("level1.menu.bottomBracket")`
  and `addBtnsToPCBtnsArray("back", "[PadRDRight] back")` were read as text.

### Screen ids seen

| Id | Seen with | Probably |
|---|---|---|
| `FE01` | `ShowPressStartButton`, `HidePressStartButton` | the title screen ("press start") |
| `PC01` | `ShowMenu`, `UpdateMenuItems`, `UpdateMenuItem`, `UpdateNonMenuItems`, `NewDLCAvailable`, `LoseFocus`, `setPCNavBtnState`, `removeAllPCHelpBtns`, `createPCBtnsArray`, `createPCHelpText` | the PC main menu |
| `SP01` | `addBtnsToPCBtnsArray("back", "[PadRDRight] back")` | a sub-screen with a back button (options) |
| `SP10` | `HideMenu` | the pause menu (closed on resume) |
| `SP99` | `ShowInfo`, `CloseScreen` | **the loading screen** (confirmed: `ShowInfo` as the loading screen's streams load, `CloseScreen` when the camera goes back to Isaac); `ShowInfo` fills its info panel |
| `GPOP` | `OnCloseScreen` | a game popup; closed after `_level2` was destroyed while a save loaded from the menu (the load confirmation?) |
| `_level2`, `_level3` | `ConstructAux`, `DestructAux` (the name passed as text in every argument) | Flash levels: extra movies loaded on top of the base movie |

### All screen ids (26.11.)

When a level loads, the game calls `removeAllPCHelpBtns` once on every screen it has, which lists
them all: `FE03` to `FE08`, `FE11`, `FE12`, `FE16` to `FE22`, `FE30`, `FE32`, `FE33` (front end),
`PC01`, `PC05` to `PC09`, `PC11` to `PC15` (PC menus), `SP01`, `SP02`, `SP04`, `SP07`, `SP10`,
`SP11`, `SP13`, `SP19`, `SP99` (single player: pause, options, loading), `MP00`, `MP02`, `MP06`,
`MP16`, `MP19` to `MP22` (multiplayer), `NU01` to `NU05`, `DM01`, `DM02`, `DM04`, `GSAV` (saving),
`GPOP` (game popups: the pause menu's "quit?" asks through it, `addBtnsToPCBtnsArray("back",
"[PadMenuB] no")`). `SP10` is the in-game pause menu (`ShowMenu`/`HideMenu` on pause/resume).

### Function names seen

`ShowPressStartButton`, `HidePressStartButton`, `ConstructAux`, `DestructAux`, `OpenScreen`,
`CloseScreen`, `OnCloseScreen`, `ShowMenu`, `HideMenu`, `ShowInfo`, `UpdateMenuItems`,
`UpdateMenuItem`, `UpdateNonMenuItems`, `NewDLCAvailable`, `LoseFocus`, `setPCNavBtnState`,
`removeAllPCHelpBtns`, `createPCBtnsArray`, `createPCHelpText`, `addBtnsToPCBtnsArray`.

`createPCHelpText` is the **PC button-prompt bar** (the key hints along the bottom of a menu),
not a tutorial box: its caller `0x0107C389` calls `removeAllPCHelpBtns`, `createPCBtnsArray`,
then `createPCHelpText` with the layout's bracket name. Its text variable `CurrHelpText` is
registered at `0x010B5447` (global `0x01F61B38`, next to `0x01F61A30` for the name before it).

### The tutorial box: a 3D text effect (found 26.11.)

The tutorial boxes are **not** Flash screens and do not use text objects: they are effects with
**text elements**, the same kind as door labels ("LOCKED", "UNLOCKED", "Save Station"), wall signs
("To Patient Rec Room"), the RIG's page names ("INVENTORY", "WEAPONS", "DATABASE") and the RIG's
button bar ("[Navigate]Navigate  [Activate]Select  [Exit_Rig]Exit"). Confirmed by the string probe
(section 7): chapter 1's tutorial texts ("Aim and press [Kinesis] to grab loose objects.", "Hold
with Kinesis, then press [Fire]", "Press [Run]", "Press and hold [Breadcrumbs]", "Hold [Aim_Mode]
to aim flashlight.") were all fetched from `0x006B8F7D`, the text element's lookup (section 7.1).
Bracketed names (`[Kinesis]`, `[Fire]`) are input actions, replaced by the bound key when drawn.

Elsewhere, a tutorial seen is filed as an entry of the RIG Database page's **TUTORIALS** chapter
(its titles: "RUN ISAAC", "RESTORE HEALTH", "OPEN / INTERACT", "LOCATOR", "STASIS",
"KINESIS GRAB", "STOMP", ...), and the loading screen's tips (`0x00A5AF77`) are a third set ("You
can replay logs and review tutorials on the Database Screen of Isaac's RIG.").

**One tutorial box = one effect with two text elements**, a title and a body (confirmed 26.11.,
`ui probe textfx`): "RUN" + "Hold [Run]", "OPEN / INTERACT" + "Press [Use]", "RESTORE HEALTH" +
"Press [Quick_Health]", "LOCATOR" + "Press and hold [Breadcrumbs]", "AIM" + "Hold [Aim_Mode] to aim
flashlight.", "KINESIS LAUNCH" + "Hold with Kinesis, then press [Fire]", "STOMP" + "Press [Stomp]
to loot corpses and ...", "MELEE" + "Press [Punch]", "SHOOT" + "Aim and press [Fire]",
"MANUAL RELOAD" + "Press [Reload]". Each tutorial is its own effect definition. Their common marks:

| | Tutorial box | Wall sign | Door / console label |
|---|---|---|---|
| colour (params `+0x04`, ARGB) | `FE78BFFE` (HUD blue) | `871BF74B` | `FE78BFFE` |
| flags (params `+0x2C`) | `00010209` | `02010208` | `00010A49`, `00000A09` |
| title / body size (params `+0x10`) | 2.8 to 4.0 / 3.0 to 4.0 | 4.4 / 4.0 | 2.5 to 4.0 |
| owner (effect `+0x70`) | **Isaac `+0x10`** | none | the console |
| effect `+0x80` | `00010004` or `00010005` | `00010003` | `001D00xx` |

The effect instance (vtable `0x01B14FC8`): `+0x04` its definition, `+0x08` an id, `+0x10` its
parameter block, `+0x30..+0x5C` its rotation, `+0x60` its world position, `+0x70` and `+0xB4` its
owner, `+0x80` flags. A text element: vtable `0x01B13FE8`, `+0x04` its effect, `+0x14` its
parameters (`+0x00` the default hash, `+0x04` colour, `+0x10` size, `+0x20`/`+0x24` offset,
`+0x2C` flags), `+0x18` the hash it shows.

**Showing a custom message in a real tutorial box** follows from this: spawn a tutorial box's
effect on Isaac and, while it is up, answer its title and body hashes in the localised lookup with
the text wanted (or give the effect the `0xF3C619FF` text variable). Still to find: the tutorial
effects' GUIDs and the code that spawns them (`CMD_TutorialMessageActivation`, `0x00DE2164` ...).
**The tutorial boxes are UI elements spawned with `0x00B94010` (section 3.1), parented to Isaac**
(confirmed 26.11.: each tutorial's text appeared right after one such spawn). GUIDs seen:

| Tutorial | Effect GUID |
|---|---|
| RUN | `2126A34C-2126A34C-2126A34C-26103FA5` |
| LOCATOR (with others around it) | `DB07CD57-...-92238239`, `C32F6E74-...-CB7440EC`, `59BB5579-...-9D0AA0BD` |
| AIM | `59BB5579-59BB5579-59BB5579-9D0AA0BD` |
| KINESIS LAUNCH | `D4551FE4-...-C80D7AEF`, `325CFB6A-...-301209B1` |
| SHOOT | `FF54D949-FF54D949-FF54D949-C7031E50` |

(A GUID's first three words repeat; the last one differs.) The likely shower is `0x00DD7E20`
(static): an entity whose data `+0x2F4` holds the effect GUID and `+0x310` its position, which gets
its parent from its owner's variable `0x383225A1` and spawns into its `+0x354` slot, one of the two
`0x00B94010` calls next to the `CMD_TutorialMessageActivation` classes. The probe logs every
element parented to Isaac with its caller (`ui probe isaac element`) to confirm it.

**Confirmed (26.11.): not `0x00DD7E20`.** Every tutorial box comes from `0x01089F92`, inside
`0x01089F10`, `thiscall(tutorial, slot*, &guid, parent, &offset)`, `ret 0x10`: it spawns only into
an empty slot, at the tutorial data's `+0x70` plus the offset (seen: (-0.8, 0.9, 1.3) from Isaac).
`0x01089FA0` releases a slot (`0x0069DF60`), `0x01089FF0` releases `+0x58` and `+0x5C`.

**The tutorial message** (its update `0x010CE790`, `thiscall(this, time, parent, &offset)`, a
state machine on `+0x64` with the time of the last step at `+0x68`; data at `+0x0C`):

| State | Waits for | Then |
|---|---|---|
| 0 | | remembers the time |
| 1 | data `+0x00` seconds | spawns data `+0x04` (the opening effect) into `+0x58` |
| 2 | data `+0x14` seconds | spawns data `+0x18` (**the box**, with its two texts) into `+0x5C` |
| 3 | the player: data `+0x28` an input action (data `+0x6C` flags: 1 pressed, 4 skip a check), or data `+0x68` seconds | |
| 4 | data `+0x2C` seconds | releases `+0x5C`, spawns data `+0x30` (the closing effect) into `+0x60`, plays the sound data `+0x4C` |
| 5, 6 | | over |

**DS2 United shows its messages in a real tutorial box** this way (`runtime_coop_buffs.inc`,
`tbox`, `[Buffs] TutorialBox`): the RUN tutorial's box effect is spawned with `0x00B94010` on
Isaac at (-0.8, 0.9, 1.3) into a slot of its own, and while it is up the localised lookup answers
its title hash `223ABCE2` and body hash `A9631CEE` with the mod's text; releasing the slot takes it
down. Where the effect is not loaded (the spawn leaves the slot empty) the overlay's card is used.

Other effects spawned on Isaac and their callers (26.11.): `0x00883AB8` the air meter,
`0x008AC172`, `0x010BDF50`/`0x010BE026` (the HUD message), `0x010AFA73`, `0x0089B9FB`,
`0x00E9F064` (the RIG's Database page), `0x00869651` (five at once: the RIG opening),
`0x010AB7B3`/`0x010AB5D1`, `0x010C37CA`.

## 3. Diegetic UI building blocks

### 3.1 Element spawn: `0x00B94010`

Spawns a 3D UI element (an effect by GUID) into a handle slot. Used by the RIG pages for rows,
icons and frames; head `push ebx / mov ebx,[esp+0Ch] / cmp dword ptr [ebx],0`.

`cdecl(parent, &guid16, slot*, &position16, releaseFirst, flagA, flagB)` (read from its code:
`[esp+8]` is tested as a 16-byte GUID, `[esp+4]` as the parent, `[esp+0xC]` is the slot): the
Database page passes its `+0x134` as the parent, the tutorial boxes pass Isaac (section 2). 127
call sites. With `releaseFirst` = 1 the slot's
old element is released first (`0x0069DF90`); if the slot is still in use it spawns nothing.
An all-zero GUID spawns nothing (the mod uses this to hide an icon).

### 3.2 Handle slots and release

An element knows the slot that holds it: **element `+8` points back to the slot**. Releasing
clears the slot through that back link.

| Function | Releases by | Effect |
|---|---|---|
| `0x0069DF90` (slot) -> `0x006D8020` (element) | clears flag `0x1`, sets `0x20000` on `+0xC` once, calls `0x006D7EB0` | stops it; the menu rows use this |
| `0x0069DF60` (slot) -> `0x006D8060` (element) | sets `0x200000` on `+0xC`, calls `0x006D74C0` | stops it; the air meter uses this |

Both then clear `*[element+8]` and `element+8`.

**An element nobody releases stays in the world** where it was last placed, after the menu or
HUD that made it is gone (confirmed: a store row stuck in the level). Causes found in this mod:
laying rows out again after the page closed; zeroing a slot instead of releasing it. Whether
a slot still holds a live element can be checked by `[element+8] == slot`.

### 3.3 Effects attached to an entity: `0x006A04A0`

Every effect spawn passes here (108 call sites). `cdecl(out*, &guid16, owner+0xD0, bone, 0,
owner, count, template)`: `out` receives the handle, `owner+0xD0` the owner's attach point,
`bone` `0xFFFF` for none. The AirMeter (`0x0088374A`) and the enemies' effects (stasis glow,
`CMD_SetStasisLargeVFX` / `CMD_SetStasisSmallVFX` per enemy class) spawn this way. Head:
`sub esp,10h / mov eax,[esp+28h] / mov ecx,[esp+30h]`.

### 3.4 Text objects

The 3D UI writes text through small reference-counted text objects.

- Vtable `0x01B15AD0`. Made by `0x006DD790(0x30, 0x10)` (allocate 0x30 bytes, align 16), then
  `+0x4` count = 0, `+0x20` = 0, `+0x10..+0x1C` colour RGBA as floats (1.0), `+0x24` 1.0.
- **`+0x24` is the text's scale** (confirmed: 0.6 made the air meter's text smaller; the box
  around it keeps its size). `+0x10..+0x1C` is its colour (the air meter's tint).
- Set the text: `0x006F4230`, `thiscall(text, const char*)`; copies the string.
- Reference count at `+4`; at 0 the owner calls `vtable+4` (destroy). Attached to an element
  by `0x0069ED80(element slot, text)`, then the count is raised.
- Every visible menu string (row names, tab names, the RIG title) passes `0x006F4230`; hooking
  it sees them all, except the RIG menu's "DATABASE" title, which is part of the page's 3D frame
  and is replaced in memory instead (`runtime_coop_shopdb.inc` DbTitleScanThread).

## 4. Item icons

Every inventory item's data holds the GUIDs of its UI effects (`0x00E19007`):

| Offset | Effect |
|---|---|
| `+0x23C` | InventoryUnhighlightedVFX (the inventory icon) |
| `+0x24C` | InventoryHighlightedVFX |
| `+0x25C` | InventoryTextVFX |
| `+0x26C` | InventoryNewlyAddedVFX |
| `+0x27C` | UpgradeVFX |
| `+0x28C` | StoreIconVFX |

On the RIG menu the inventory icons spawn (their effects load with the RIG); the store icons
spawn nothing there (confirmed: the store's effects are not loaded with the RIG menu).

## 5. The RIG menu's Database page (`VideoSubscreenSM`)

Vtable `0x01B5C9A8`. The mod turns this page into its store (`runtime_coop_shopdb.inc`). All
confirmed by probes and crashes on 25.11.

### Fields

| Offset | Meaning |
|---|---|
| `+0x50` | the player |
| `+0x6C` | the layout (a reference: `-0x10` is the object, `+0xC` its data: `+0x150` the first row's position, `+0x170` the row step, `+0x174` the icon's x offset, `+0x178` the tab step) |
| `+0x7C` | the current tab's list (a reference; the list `+0x10`) |
| `+0x84` | the list's first visible node |
| `+0x8C` | how many rows are visible (at most 6) |
| `+0x98` | **the current row node** (a node list: `[node]` the entry, `[node+4]` the next) |
| `+0xB4` | **6 row slots, 12 bytes each**: `+0` the row frame element, `+4` the icon element, `+8` the row's text object |
| `+0x100` | **3 tab slots, 12 bytes each**: element, the name's text object, chapter |
| `+0x108` | the chapter of the slots |
| `+0x134` | the parent the page spawns its elements into |
| `+0x13C` | the chapter (tab) shown |
| `+0x140` | the cursor row |
| `+0x144` | the tab slot shown |
| `+0x148` | how many chapters (tabs); the carousel wraps at this |
| `+0x14C` | how many tab slots there are (3 at most; on a survival map 2) |

Lists (from the log manager `0x0108A850`): `+0x58` and `+0x70` the entry count, `+0x6C` the
entries (8 bytes each), `+0x68` the chapter's name. An entry's text is the `char*` at `+0x350`;
its data `+0xC` has its type flags at `+0x30C` (1 text, 2 audio, else video: picks the icon).

### Code

| Address | What |
|---|---|
| `0x00EDE9C0` | the page's action handler: `action` at `[esp+0x10]` on its hook |
| `0x00ED1A70` | the condition check (`thiscall`, 3rd argument the condition) |
| `0x00E9EAC0` | the tab's list lookup (hook after it at `0x00E9EAD9`) |
| `0x00EB17A0` | a tab's name (hook at `0x00EB17CA`) |
| `0x00EB0BC0` | a row's text (copies entry `+0x350`, hook at `0x00EB0C5D`) |
| `0x00EB0C80` | a row's icon (spawn at `0x00EB0DF5`; the GUID at `esp+0x10`, the position at `esp+0x20`) |
| `0x00EC2B20` | **lay the rows out**: walks `+0x98` through the 6 rows and leaves it **past them** (null with 6 rows or fewer) |
| `0x00EC2D20` | highlight the cursor row (`+0x140`) and put `+0x98` on it |
| `0x00EC2780` | builds the tab slots (as many as chapters, 3 at most) |
| `0x00ED2060` | next page (wraps at `+0x148`) |

Actions seen (`DS2LogProbe.log`): `0x02` **the page closes**, `0x17` the page opens, `0x18`,
`0x28` (with the open), `0x1A` load the chapters, `0x1B` a chapter's list, `0x22`/`0x23` the list
is entered/left, `0x21` the cursor moves, `0x1C`/`0x1D` down/up, `0x1E`/`0x1F` the tabs.

Conditions: `0x12`/`0x13` previous/next tab (LT/RT), `0x15` select (A, Enter, a click: opens the
log), `0x17` play a log at once, `0x18` the tutorials, `0x1A`, `0x1D` more chapters unlocked.

### Pitfalls (all seen as crashes or stuck UI)

- After `0x00EC2B20` the current row `+0x98` is null; the next select reads it (crash at
  `0x00ED1EA9`). Put it back, then call `0x00EC2D20`, as the page's own action `0x20` does.
- Laying the rows out after the page closed (action `0x02`) spawns elements nothing releases:
  they stay in the level.
- `0x00EC2B20` releases a row's text (`+8` of the row slot) at the start of each row, but on a row
  with no entry (a list shorter than 6) it never clears the pointer: the next layout releases the
  same text again, on freed memory (a heap crash in the allocator, crash 8968). The mod clears it
  on that branch (`0x00EC2CD9`).
- With fewer chapters than 3 the page made fewer tab slots; the memory of the missing slots
  holds other data (crash at `0x00E9ED3D` releasing a "text object" at `0x79`). Check a slot's
  text vtable (`0x01B15AD0`) and its element's back link before touching it.
- Three layouts within a moment of each other crashed the game; space them (750 ms).
- The "DATABASE" title is not in the game's localised string block and does not pass the text
  copy: it is in the page's 3D frame data (replaced in memory by scanning for the string).

## 6. The air meter (the HUD box for vacuum air)

`PlayerAir` (Player `+bot::kPlayerAirRef`, a reference) `+0x88` holds the `AirMeter`
(a reference: `-0x10`). Confirmed in use by the mod's power-up timer (`runtime_coop_buffs.inc`).

| Offset | Meaning |
|---|---|
| `+0x0C` | the meter's data: templates `+0x00` the countdown box, `+0x10` the refill box, `+0x20` "air back" (the piece a vacuum's end plays), `+0x30` the template the spawn takes |
| `+0x58` | the owner (Isaac) |
| `+0x60` | tint RGBA floats |
| `+0x74` | the digits, a 16-byte char buffer the game formats the seconds into |
| `+0x78` | the low-air warning threshold |
| `+0x84` | the "warned" flag |
| `+0x8C` | the box's handle slot |
| `+0x90` | the digits' text object |

| Address | What |
|---|---|
| `0x008836A0` | show: releases the old box, spawns template `+0` (`0x006A04A0`), makes a text object from `+0x74` in tint `+0x60` |
| `0x00883820` | the refill box (template `+0x10`) |
| `0x00883900` | hide: releases the box and the text, then **spawns "air back" (`+0x20`)**: the decompression effect |

Showing the box with the game's own show and hiding it with only the release (not the game's
hide) gives a plain timer box with no vacuum effects. The box beeps once a second by itself
while up; every game sound starts at `0x00728AC0` (`thiscall(audio manager, hash, options)`,
wrappers `0x00728B40`/`0x00728B80`/`0x00728BC0`), where a repeating hash can be muted.

## 7. Localised text

- `LocaleManager::GetLocalizedTextStatic` `0x01371280`: `cdecl(hash)` -> `char*` or null. Wraps
  the method `0x01370B60` (`thiscall(manager, hash)`, `ret 4`) on the manager at `0x020213C8`;
  176 call sites use the wrapper, 5 call the method. The method walks the loaded string tables
  (`manager+0x30` the tables, `+0x34` their count, newest first; `0x01373150` looks a hash up in
  one).
- Hashes are 32-bit; the mod's credits and native lobby already use the wrapper
  (`runtime_coop_credits.inc`, `runtime_coop_nativelobby.inc`); `runtime_coop_menu.inc` patches
  the call at `0x01371A1C` (a formatted lookup).

### 7.1 Text elements of effects: `0x006B8B00`

Effects carry text elements; `0x006B8B00` (`thiscall(element)`) lays one out and fetches its text:

- element `+0x04` the effect instance (`+0x20` its variable block, reference-counted; `+0xA0` a
  colour multiplied in), `+0x10` the font/layout, `+0x14` the parameters (`+0x10` size, `+0x2C`
  flags: `0x1`/`0x2` horizontal alignment, `0x8`/`0x10` vertical, `0x40`, `0x80`, `0x200`,
  **`0x8000` = no text variable**; `+0x40`, `+0x54`, `+0x60` sizes), `+0x18` **the string hash**,
  `+0x30` a character limit, `+0x38`/`+0x3C`.
- First the effect's variables are asked for the hash `0xF3C619FF` (`0x006B8A60(hash, variable
  block)`): if the effect has that variable and `0x8000` is not set, its `+0x20` `char*` is the
  text. That is how 3D panels show live text (prices, counts, names).
- Otherwise `[[0x02021344]+0x30](hash)` (the localised lookup, `0x006B8F7B`) gives the text.

**For a mod:** a 3D panel with any text can come from (a) answering its hash in the localised
lookup (changes every use of that string), or (b) giving its effect the `0xF3C619FF` variable.

### Who asks for which text (the string probe, 26.11.)

| Caller | Texts |
|---|---|
| `0x006B8F7D` | **3D text elements**: tutorials, door and wall labels, the RIG's page names and button bar, pickup names ("PLASMA ENERGY" and its description), RIG stats labels ("AIR", "ARMOR", "NODES", "CREDITS"), "Telekinetic Surgical\nBinding Active", the menu's quotes, the copyright |
| `0x0108A5B5` / `0x0108A5C7` | log titles / log texts (the log manager) |
| `0x0108AA71` / `0x0108AA83` | the objective's long text / its line |
| `0x010A4131` | the Database chapters ("CHAPTER 02" ... "CHAPTER 15") |
| `0x00BAE29F` | chapter names on the save/load screens ("Chapter 1") |
| `0x00A5AF77` | loading-screen tips |
| `0x01371A21` (the method) | Flash menu texts ("continue", "new game", "load game", "settings", "extras", "exit game", the pause menu's "checkpoint restart", "tutorials", "friends list", "quit", "Are you sure you want to quit? ...", "yes", "no"; section headers "//story", "//pause", "///quit") |
| `0x013719D1` (the method) | subtitles ("Isaac...", "What the hell?!", the PA: "Evacuation in progress.") and `{g}%` |
| `0x01370C89` (the method) | time and number punctuation (`:`, `,`, `.`, `[ a.m.]`) |
| `0x00890AD6` / `0x00890B93` | units "sec" and "%" (the bench) |
| `0x01097DC4` | "back" (button prompt) |
| `0x00BBD998` | hashes with no text (none found) |

### Who writes which text (text copies `0x006F4230`, callers seen 26.11.)

| Caller | Text |
|---|---|
| `0x00EB187A` | the Database page's tab names ("CHAPTER 01", "TUTORIALS") |
| `0x00EB0C62` (row text, through the mod's hook) | the Database rows: log titles, tutorial titles |
| `0x010A4EB3` | the objective ("Escape the hospital.", "Follow Daina's route to safety.") |
| `0x010A4B97` | a log's or objective's long text |
| `0x010BFB50` | the **HUD message** ("PATIENT SUIT EQUIPPED"), section 8 |
| `0x006F45BD` | formatted values ("120sec", "15%", "21,785": the bench or stats pages) |
| `0x00FEC177`, `0x00FE3ADD`, `0x00E9F379` | numbers (counts on the HUD and the RIG) |

## 8. The HUD message ("PATIENT SUIT EQUIPPED")

A 3D panel the game shows near Isaac for events (an item equipped, a new log). Its update
`0x010BF980` (`thiscall`, called from `0x010DAAE0`; static):

| Offset | Meaning |
|---|---|
| `+0x0C` | its data (`+0x00` the panel effect's GUID; `+0x158` its display time) |
| `+0x58` | flags (bit 3: show, bit 4: a log message) |
| `+0x6C` | the panel's handle slot (spawned with `0x006A0430` on the owner's `+0xD0`) |
| `+0x70` | its text object |
| `+0x74` | string hashes, one per message type |
| `+0x154` | the owner (Isaac, a reference) |
| `+0x178` | the current message: `[0]` its type, `[8]` an extra string hash, `[+0xC]` a log entry |
| `+0x180` | non-zero while a message is up |

The text is `GetLocalizedTextStatic(+0x74[type])`, then a separator (`0x01B78010`) and
`GetLocalizedTextStatic([+0x178]+8)` when the message names one, copied into a new text object.
Types 2, 6 and 7 play a sound (`0x004045C0` with `0x020AC2AC`, `0x020AB0E8`, `0x020AC92C`); types
9 and 10 carry a log entry (audio logs play). A native message with our own text could come from
here: a type whose hash the mod answers in the lookup (section 7). How a message is queued is
still to be found (the callers of the queue that fills `+0x178`).

## 9. The mod's own overlay (for comparison)

Not the game's UI: DS2 United draws its panels, marks and hint cards itself with Direct3D 9
inside the game's frame (`runtime_coop_overlay.inc`): a mid hook on the renderer's EndScene call
(`0x013CB0F1` in EndFrame `0x013CAF60`, device at `0x0211CDCC`, in-scene flag `0x0211CDC3`, lost
flag `0x0211CDEA`). The device is a pure device (no Get* state), so a D3DSBT_ALL state block is
made, applied and released around each draw.

## 10. Related engine facts found on the way

Not UI, but they cost time to find and other projects will need them.

- **Damage**: `HealthComponent` `0x00F65B80` and `DismemberableHealthComponent` `0x00F73600`
  (vtable slot `+0x2C`) are only the **gate** (`bool ShouldHandleDamage(DamageData const&)`); the
  caller (`0x00EE0DB7`) applies the hit afterwards through the entity's `+0x210`. Change the
  amount before the gate and keep it until the hit is applied; health read right after the gate
  has not changed yet.
- **DamageData**: `+0x00` vtable `0x01B5C74C`, `+0x40` the hit position, `+0x50` the amount
  (float), `+0x58` the body part, `+0x80` the attacker (a reference: the entity `+0x10`),
  `+0x94` the inflictor flags: `0x1` HAND_TO_HAND, `0x2` RANGED, `0x4` DESTRUCTIBLE, `0x8`
  EXECUTION, `0x10` ENV_HAZARD, `0x20` .. `0x8000` the guns (plasma cutter `0x20` .. seeker),
  `0x10000` ALT_FIRE, `0x20000` DETONATOR_DEPLOYED, `0x40000` TK_DAMAGE (a kinesis throw's
  impact, set at `0x00889D60`). A swing with a gun names HAND_TO_HAND and the gun (`0x21`).
- **Pain and stagger** come from data-driven state tables (`playerPainStateTable`,
  `fullBodyPain`, `upperBodyPain`), and enemies' from `CMD_SetPainThreshold` / `CMD_SetPainDecay`;
  no single hit flag was found for them.
- **Limbs** regrowing is the Ubermorph's own state (`CadaverousRegenerationSM`), not a shared one.

## Dismemberment: cutting a zone off a living enemy (found 26.11., from the code)

- `DismemberableHealthComponent` (vtable `0x01B64C68`) cuts a body part with **`0x00F7CE50`**,
  `thiscall(component, joint index, 0)`, `ret 8`. Its own message handler (vtable `+0x04`,
  `0x00F843B0`) cuts every zone of a mask this way.
- The joint index of a zone comes from the ragdoll component (vtable `0x0174491C`):
  **`0x00B961A0`** `thiscall(ragdoll, zone, 2)`, `ret 8`, -1 when the body has no such zone. It
  walks the ragdoll's joint maps (`+0x2C` array, `+0x30` count), the same ones the bots read.
- Zones (bot_sense): 1 and 2 the arms, 3 and 4 the legs, 5 to 9 tails, sacs and other
  appendages, 10 the torso. Per-zone health: 10 floats at component `+0x1F8`.
- The message for it: `iMsgZoneDismembered` (sent from `0x00F7CF7D` inside the cut).
- Used by Super Kinesis (`runtime_coop_buffs.inc` `superk`): a slasher's arm off (a blade), an
  exploder's arms (its sac drops). Kinesis is the med pack button (`0x0080`) while aiming
  (`0x0100`) on the game's virtual pads (device manager `0x0201C0A8` `+0x2C`, `0x44` per pad, buttons
  at `+0x10`; pad 15 the keyboard and mouse, the bots 12 to 14).

## How kinesis chooses what to grab (26.11.)

- `PlayerFireTKSM::GetTargetPositionFromCast` 0x008A3530 (thiscall(sm, mode, out*, x), ret 0xC), mode 0 = the pickup: a sphere cast from the machine's origin (sm +0x70) toward the aim point, radius = player attributes +0x44C × a constant.
- The cast's hits go to the chooser 0x0089BE50 (thiscall(sm, hits, from, to), ret 0xC, returns the index taken; its only caller is 0x008A376B). Hits are at collector +0x10, 0x30 bytes each, the collidable at +0x28, the count at +0x14; the entity is property 0x2001 of the body at collidable + (int8)[collidable+0x10].
- Each hit's score is 0x0088AAB0 (cdecl(collidable, bool* byAim), float in st0; only caller 0x0089BF23): the TKComponent's priority (0x00FE9CD0: TK data +0x88, overridden for some bodies via 0x00FD9160), or −1 when there is no kinesis component. `byAim` is TK data +0x24 bit 0x800.
- 0x0088B390 then sets −1 for what may not be taken (entity +0x16A bit 1, +0x16D, TK data +0x58 immune, keyframed/fixed bodies).
- The highest score wins; on a tie, with `byAim` set, the one nearest the aim line.
- The mod (runtime_coop_buffs.inc `pick`, [Buffs] PreferBlades) adds PreferBladeBonus plus the launch damage (TK data +0x18) for anything at or above PreferBladeDamage, only while this Isaac's own machine is choosing, and a larger bonus for the body Super Kinesis just killed. Each candidate (first 200) is written to DS2United.log as "kinesis pick N: candidate …".

## Entity alpha: translucent enemies (26.11.)

- An entity's alpha is a float at +0x158 (0..1, 1 at construction 0x007D1FDC); +0x15C is its fade speed per second, applied by the fade step 0x007D2700 (Entity::Tick), clamped to 0..1.
- `Entity::SetAlpha` 0x007D10F0, thiscall(entity, float), ret 4: clamps, stores at +0x158 and sets flag 0x100 at +0x168 (changed; cleared again at 0x007D441A).
- Callers: the camera interaction fade (0x00F5AAAB: Isaac goes see-through when the camera clips him), enemy/dismemberment code copying a body's alpha onto its parts (0x00DB1010, 0x00EA352B, 0x01091A68), 0x007D27F9 (the fade step), 0x007D2E37, 0x007FDB2E.
- Probe: [Debug] EnemyAlpha (runtime_coop_phasing.inc `translucent`) holds every living enemy at that opacity on this machine. Whether the renderer draws skinned enemies see-through (blend or dither) is what it is for.

## Limb regeneration (the Ubermorph, 26.11.)

- Only `CadaverousNPC` (the Ubermorph / Hunter) regrows. Other enemies have no regrowth system; one could be built from the same calls the coop regen module uses on clients (`SetDismemberableState(0)` 0x00F64290, `RagdollComponent::RestoreCollisionForDismemberableState` 0x00BB2610, `UpdateLastDismemberState` 0x00FEBC10).
- Decision: `CadaverousNPC::ShouldRegenerate`, vtable slot +0x368 = 0x00FE6C70, thiscall(npc) -> bool. Parts gone are counted through +0x3A0 (one) and +0x39C(1/0), +0x394(1/0) (two pairs). Yes when:
  - three or more parts are gone; or
  - both parts of a pair are gone; or
  - at least one is gone and game time `[0x0204D3C4]` minus npc +0x920 (the last cut) exceeds RegenerationTimeout (attributes +0x1E0, default 45 s); or
  - +0x390 is false and the squared distance to its target (+0x304) exceeds RegenerationDistance (attributes +0x1E4, default 100, so 10 m).
- Tuning commands: `CMD_SetRegenerationTimeout`, `CMD_SetRegenerationDistance` (registered at 0x01025E6C / 0x010273A4).
- A yes starts `CadaverousRegenerationSM` (vtable 0x01B6B568): dormantStart, preRegenerate, regenerate (Undismember 0x00FEBC70 on entry), dormantFall, dormantEnd (the get-up).
- The mod: [Regen] Mode (0 game, 1 never, 2 at once) and DelaySeconds, by hooking ShouldRegenerate (runtime_coop_regen.inc).
- `CadaverousNPCVentComponent` exists: the Ubermorph may have its own way into vents (not yet looked at).

## Things that leave their room in the campaign (26.11.)

- A level is a chain of stream sets; activating one loads its streams and drops the rest (runtime_coop_streams.inc), and what those streams loaded goes with them.
- The game has its own persistence. `CMD_SetPersistent` is a bool at +0x114 of six NPC attribute templates (registered at 0x01062DF9 and five more; the Ubermorph follows Isaac from room to room).
- Other related names: `FUNCSPAWN_OPT_PERSIST` (a spawn option, used at 0x00E92734), `GLO_FLAG_PERSIST` (0x00B7C2A6), `CMD_ContainerPersistGlobally`, `CMD_SetPersistence` / `PersistInWorld` / `Persist_Permanent` (pickups and props), `CMD_DoorGlobalPersistable`.
- Probe: [Debug] PersistEnemies sets +0x114 on every living enemy's attributes (shared by its kind). Not yet seen in play.

## The RIG menu's Database icon (26.11.)

The swap is built ([Shop] RigDatabaseMenuIcon; runtime_coop_shopdb.inc OnDbSpawn): the store icon is read from the player (+0x734, the locator's store icon). The Database icon's own GUID comes from the game's data and is still unknown. One run with [Shop] LogProbe=1, opening the RIG menu, writes it into DS2LogProbe.log.
