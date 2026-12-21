# Using FFloader in your mod

This folder has the three files your mod needs. This guide takes you from setup to shipping. You don't need to know C++ or build anything: the DLL here is already built.

> [!IMPORTANT]
> **Requires [T7Patch](https://github.com/shiversoftdev/t7patch).** FFloader doesn't work without it: the game crashes. You and every player of your mod need T7Patch installed and running, so say so in your mod's description.

> [!IMPORTANT]
> **Credit is required.** If you release a mod, map or anything else that uses FFloader, credit **TheDutchman and Westcheme** somewhere players can see it: your Workshop description, your readme, or your in-game credits. That's a condition of the [license](../LICENSE). Private use doesn't need it.

**Contents**
- [What's in this folder](#whats-in-this-folder)
- [Words used in this guide](#words-used-in-this-guide)
- [How it works](#how-it-works)
- [Requirements and limits](#requirements-and-limits)
- [Quick start](#quick-start)
- [Configuration](#configuration)
- [Making an extra fastfile](#making-an-extra-fastfile)
- [Scripts: when the fastfile isn't there](#scripts-when-the-fastfile-isnt-there)
- [Shipping your mod](#shipping-your-mod)
- [Co-op](#co-op)
- [Troubleshooting](#troubleshooting)
- [Reporting a problem](#reporting-a-problem)

## What's in this folder

| File | What it is | Copy it into your mod? |
| --- | --- | --- |
| `ui/ffloader.lua` | The loader. You don't edit it. | Yes |
| `ui/ffloader_config.lua` | Your rules: which fastfiles go with which maps. | Yes |
| `zone/ffloader.dll` | The DLL, prebuilt from [`../FFloader/`](../FFloader/). | Yes |
| `README.md` | This guide. | No |

Example files for an extra fastfile (a zone file and a sound bank config) are in [`../FFloader/examples/`](../FFloader/examples/).

## Words used in this guide

| Word | Meaning |
| --- | --- |
| **zone file** | A `.zone` text file in your mod's `zone_source/` folder. It lists the assets to pack, one per line (`weapon,...`, `xmodel,...`). |
| **fastfile** | A `.ff` file the Mod Tools build from a zone file, written to your mod's `zone/` folder. BO3 loads fastfiles, not zone files. |
| **linking** | Building a fastfile from a zone file, with the Mod Tools' `linker_modtools.exe` or the Build button in ModLauncher. |
| **`core_mod` / `zm_mod`** | Your mod's two standard zones. BO3 loads `core_mod` at the menu and `zm_mod` with every Zombies map. |
| **extra fastfile** | A fastfile of your own, linked from its own zone file, that FFloader loads with the maps you choose. |
| **a map's zone name** | The name of the map's own fastfile, such as `zm_prototype` for Nacht der Untoten. See [Map names](#map-names). |

## How it works

BO3 loads a mod's `core_mod` at the menu and its `zm_mod` with every map, and nothing else. So everything a mod adds is in memory all the time. And the menu is where BO3's weapon limit is lowest: it crashes somewhere between 117 and 159 weapons there.

With FFloader you put assets in a fastfile of their own and say which maps load it:

1. Your mod's lobby Lua (`ui/ffloader.lua`) loads `ffloader.dll` from your mod's folder and hands it your rules (`ui/ffloader_config.lua`).
2. When a match starts, BO3 asks its fastfile loader to load the map. The DLL hooks that loader and adds your fastfiles to that same request, just before the map.
3. BO3 loads them with the map, finds their files in your mod's `zone` folder, and frees them when you return to the menu.

Some uses:
- a big weapon pack that only the maps using it load;
- sounds that should only exist on some maps;
- a Treyarch fastfile a map doesn't load by itself, such as `zm_levelcommon` (Widow's Wine and other assets) on The Giant.

The DLL never touches the base game or another mod. It only acts while the mod it came with is loaded, and only on the BO3 build it was written for.

## Requirements and limits

- **[T7Patch](https://github.com/shiversoftdev/t7patch)**, for you and every player. Without it the game crashes and FFloader doesn't work.
- **BO3 on Steam, current build** (24784313). On any other build the DLL does nothing and logs `REFUSED` (see [Troubleshooting](#troubleshooting)). A BO3 update would need FFloader updated ([how](../FFloader/README.md#updating-for-a-new-bo3-build)).
- **Windows**, or Linux with Proton.
- **The BO3 Mod Tools**, to link your extra fastfiles.
- **A mod**, local (`mods/<yourmod>`) or on the Workshop. A custom map on its own can't use FFloader, because the Lua runs in the mod's front end.
- **Zombies.** That's what FFloader was made for. Multiplayer and Campaign are untested.
- **One FFloader mod per game session.** The first FFloader DLL keeps BO3's loader hooked until the game exits. If a player then loads another mod that also uses FFloader, that mod's DLL refuses to hook (`REFUSED: ... restart BO3`), and its extra fastfiles don't load until BO3 restarts. The first DLL leaves the second mod alone. Tell players to restart BO3 when switching between two FFloader mods.
- **At most one fastfile per mode per map** (one `extra`, one `override` and one `stock`). To load more, put their zones in one zone with `#include` (see [The three modes](#the-three-modes)).

## Quick start

The examples use a mod folder called `mymod` and an extra fastfile called `mymod_waw_guns`. Paths like `mods/mymod/` are inside your BO3 folder.

### 1. Copy FFloader's files into your mod

Copy the `ui` and `zone` folders from this folder into `mods/mymod/`, merging them with the folders already there. You should end up with:

```
mods/mymod/
├── ui/ffloader.lua
├── ui/ffloader_config.lua
└── zone/ffloader.dll
```

### 2. Add the Lua to core_mod

In `mods/mymod/zone_source/core_mod.zone`, add:
```
rawfile,ui/ffloader.lua
rawfile,ui/ffloader_config.lua
```

### 3. Run it from the lobby

FFloader's Lua has to run in the front end, and the lobby menu is the best place. In your mod's copy of `ui/uieditor/menus/Lobby/Lobby.lua`:

```lua
require( "ui.ffloader" )                -- with the other require lines at the top

LUI.createMenu.Lobby = function ( controller )
	...
	CoD.FFLoader.Attach( self )         -- at the end, just before "return self"
	return self
end
```

- `require` loads FFloader and sends your rules to the DLL right away. It also makes sure the latest rules are sent the moment a match starts (Solo or the lobby countdown).
- `Attach` keeps the rules up to date while the lobby is open. You need it if your rules depend on a setting or on the lobby's map (see [Conditions](#conditions)). It does no harm otherwise.

If your mod doesn't override the lobby menu, put the `require` line in another front-end Lua file of your mod. Without `Attach`, rules with conditions are only checked when that file loads and at launch, and in co-op a guest's game never launches the match itself.

### 4. Make the extra fastfile

Create `mods/mymod/zone_source/mymod_waw_guns.zone`. [`../FFloader/examples/zone_source/mymod_waw_guns.zone`](../FFloader/examples/zone_source/mymod_waw_guns.zone) is a starting point:

```
>mode,zm
>type,common

#include "zm_mod.class"
ignore,core_common

weapon,mymod_waw_m1_garand
weapon,mymod_waw_thompson
```

Link it on its own, from the folder the Mod Tools are installed in (your BO3 folder, the one with `bin\` and `gdtdb\`):
```
gdtdb\gdtdb.exe /update
bin\linker_modtools.exe -language english -fs_game mymod -modsource mymod_waw_guns
```

Or tick it in the [ModLauncher](../ModLauncher/README.md) that comes with FFloader, which lists every zone of a mod, and press Build. It's already built: [install it](../ModLauncher/README.md#installing) by copying its files into the Mod Tools' `bin` folder.

This writes `mods/mymod/zone/mymod_waw_guns.ff` and `en_mymod_waw_guns.ff`. FFloader needs both. [Making an extra fastfile](#making-an-extra-fastfile) covers what to put in it.

Don't `#include` this zone from `core_mod.zone` or `zm_mod.zone`. That would load it everywhere again.

### 5. Add a rule

In `mods/mymod/ui/ffloader_config.lua`:
```lua
FFLoader.Rules = {
	{ maps = { "zm_prototype", "zm_asylum", "zm_sumpf" }, extra = "mymod_waw_guns" },
}
```

### 6. Build and test

Build `core_mod` as usual. Then start the mod, load Nacht der Untoten, and open `mods/mymod/zone/ffloader.log`:

```
ACTIVE: FFloader 1, mod mymod, folder ...\mods\mymod\zone\, game zone folder ...\zone\
MAPS: zm_prototype=extra:mymod_waw_guns zm_asylum=extra:mymod_waw_guns zm_sumpf=extra:mymod_waw_guns
MAP zm_prototype: loading mymod_waw_guns with it (extra, zone 2 of 3 in the request)
PATH en_mymod_waw_guns: ...\mods\mymod\zone\en_mymod_waw_guns.ff (type 1)
PATH mymod_waw_guns: ...\mods\mymod\zone\mymod_waw_guns.ff (type 1)
```

Back at the menu:
```
FREE: BO3 unloads mymod_waw_guns (request frees 0x2008a00, which covers 0x10000)
```

In game, `/give mymod_waw_m1_garand` works on Nacht, and on a map without the fastfile it doesn't.

After replacing `ffloader.dll`, fully restart BO3: the old copy stays loaded until the game exits.

## Configuration

Everything goes in `ui/ffloader_config.lua`, as a list of rules:

```lua
local FFLoader = CoD.FFLoader

FFLoader.Rules = {
	{ maps = { "zm_prototype", "zm_asylum", "zm_sumpf" }, extra = "mymod_waw_guns" },
	{ maps = FFLoader.Maps.Treyarch, override = "mymod_sounds" },
}
```

### Rule fields

| Field | What it is |
| --- | --- |
| `maps` | The maps: one map (`"zm_tomb"`), a list (`{ "zm_prototype", "zm_asylum" }`), a group (`FFLoader.Maps.BO3`, `FFLoader.Maps.Chronicles`, `FFLoader.Maps.Treyarch`), or `"*"` for every map, custom maps too. |
| `extra` | A fastfile in your mod's zone folder. If the map has the same asset, the map's copy wins. |
| `override` | A fastfile in your mod's zone folder. If the map has the same asset, yours wins. |
| `stock` | A fastfile from the game's own zone folder. |
| `dvar`, `value` | Optional condition: the rule only counts while the dvar has this value. See [Conditions](#conditions). |
| `workshop` | Optional condition: the rule only counts while the lobby's map is this Workshop item. |

A rule needs `maps` and at least one of `extra`, `override` and `stock`. Fastfile names go without `.ff`. Names are case-insensitive.

### The three modes

Each mode is loaded differently. "Wins" is about an asset that's in two loaded fastfiles: BO3 uses one copy, by the fastfiles' priority.

| Mode | File from | If the map has the same asset | Good for |
| --- | --- | --- | --- |
| `extra` | your mod's `zone` folder | the map's copy wins | weapons and other assets the map doesn't have |
| `override` | your mod's `zone` folder | your copy wins, as with `core_mod` | sounds or assets that should replace the map's |
| `stock` | the game's `zone` folder | `zm_common`'s, the map's and `core_mod`'s copies win | a Treyarch fastfile the map doesn't load itself, such as `zm_levelcommon` |

When a map has more than one, they're loaded in this order, before the map: `stock`, `override`, `extra`.

**One of each per map.** Each mode has its own memory class (see [Engine details](../FFloader/README.md#engine-details)). To load two extra fastfiles with one map, make a zone that includes both and load that:

```
// zone_source/mymod_waw_and_perks.zone
>mode,zm
>type,common

#include "zm_mod.class"
ignore,core_common
#include "mymod_waw_guns_assets.zone"
#include "mymod_perks_assets.zone"
```

Put the asset lines of each in an include file (no `>mode` header), as `mymod_waw_guns_assets.zone` here.

### Map names

Maps are named by their zone name, the name of the map's own fastfile. `ffloader.log` names every map you load (`MAP zm_tomb: ...`), so that's the easiest way to find one.

| Map | Zone name | | Map | Zone name |
| --- | --- | --- | --- | --- |
| Shadows of Evil | `zm_zod` | | Nacht der Untoten | `zm_prototype` |
| The Giant | `zm_factory` | | Verrückt | `zm_asylum` |
| Der Eisendrache | `zm_castle` | | Shi No Numa | `zm_sumpf` |
| Zetsubou No Shima | `zm_island` | | Kino der Toten | `zm_theater` |
| Gorod Krovi | `zm_stalingrad` | | Ascension | `zm_cosmodrome` |
| Revelations | `zm_genesis` | | Shangri-La | `zm_temple` |
| | | | Moon | `zm_moon` |
| | | | Origins | `zm_tomb` |

- `FFLoader.Maps.BO3` is the left column, `FFLoader.Maps.Chronicles` the right one, `FFLoader.Maps.Treyarch` both.
- A Workshop map's zone name is the name of its `.ff` file in `steamapps/workshop/content/311210/<item ID>/`.

### Which rule wins

For each map, and separately for each of `extra`, `override` and `stock`:
1. A rule that names the map beats a `"*"` rule.
2. Among those, the first rule in the list whose conditions are true wins.

`false` means "nothing in this mode", for example to keep a `"*"` fastfile off one map:

```lua
{ maps = "zm_mycustom", override = false },
{ maps = "*", override = "mymod_sounds" },
```

### Conditions

**A dvar's value.** The rule counts only while the dvar has one of the values. `value` defaults to `1`, and a list means any of them:

```lua
{ maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = 1, extra = "mymod_bo1_guns" },
{ maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = { 2, 3 }, extra = "mymod_bo2_guns" },
```

The dvar is read with `IsDvarValueEqualTo`, because `Engine.GetDvarString` returns nothing for a mod's own dvars in the menu.

**The lobby's Workshop map.** The rule counts only while the map picked in the lobby is that Workshop item. Use it for a Workshop map whose zone name another custom map could reuse:

```lua
{ maps = "zm_coast", workshop = "2910206016", override = "mymod_sounds" },
```

Write Workshop IDs in quotes: BO3's Lua numbers are 32-bit floats, too small to hold them. A random map pick counts too: the lobby knows the real map, it only hides it.

With conditions, use `CoD.FFLoader.Attach( self )` in the lobby ([step 3](#3-run-it-from-the-lobby)), so the rules are checked again whenever the setting or the map changes.

### Examples

```lua
local FFLoader = CoD.FFLoader

FFLoader.Rules = {
	-- Guns for the three World at War maps
	{ maps = { "zm_prototype", "zm_asylum", "zm_sumpf" }, extra = "mymod_waw_guns" },

	-- Sounds that replace the maps' own, on every Treyarch map
	{ maps = FFLoader.Maps.Treyarch, override = "mymod_sounds" },

	-- ...and on one Workshop map, only when it's that Workshop item
	{ maps = "zm_coast", workshop = "2910206016", override = "mymod_sounds" },

	-- Treyarch's zm_levelcommon with The Giant
	{ maps = "zm_factory", stock = "zm_levelcommon" },

	-- A gun set picked by a setting
	{ maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = 1, extra = "mymod_bo1_guns" },
	{ maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = 2, extra = "mymod_bo2_guns" },
}
```

On Nacht with `mymod_gun_set` at 2, the first rule wins `extra` for Nacht (it comes first), so Nacht gets `mymod_waw_guns` and `mymod_sounds`. Kino der Toten gets `mymod_bo2_guns` and `mymod_sounds`.

### Mistakes in the config

FFloader skips a rule it can't use, keeps the others, and writes why to the log:

```
LUA: CONFIG PROBLEMS: rule 2: unknown field 'extras'; rule 2: no stock, override or extra fastfile
```

If the config file itself has an error, the log says `ui/ffloader_config.lua failed: ...` and no fastfiles are loaded.

### Lua functions

For your own menus:

| Function | What it does |
| --- | --- |
| `CoD.FFLoader.Attach( menu )` | Sends the rules now, and again every 500 ms while `menu` is open. |
| `CoD.FFLoader.Update()` | Sends the rules now, if they changed. True if the DLL has the current rules. |
| `CoD.FFLoader.IsActive()` | True once the DLL runs and has taken the rules. False without the DLL, on another BO3 build, and so on. Use it to warn players in a menu. |
| `CoD.FFLoader.BuildTable()` | The table that would be sent, and a list of problems, without sending anything. |

## Making an extra fastfile

An extra fastfile is a zone like `core_mod`, linked on its own. [`../FFloader/examples/`](../FFloader/examples/) has a zone file and a sound bank config to start from.

### What goes where

| What | Where | Why |
| --- | --- | --- |
| Weapons, models, anims, images, FX | the extra fastfile | This is what the extra fastfile is for. Weapons are what hit BO3's weapon limit. |
| Tables your scripts only read when the fastfile is loaded | the extra fastfile | |
| Sounds | the extra fastfile's own sound bank | Loaded only with it. See below. |
| Scripts (GSC and CSC) | `core_mod` / `zm_mod` | Scripts link when the match starts, and a `#using` of a script in a fastfile that isn't loaded fails. |
| Tables a script names literally | `core_mod` / `zm_mod` | The linker puts them in the script's zone anyway. |

- **Keep your scripts' `#precache` lines.** A `#precache` registers a name, it doesn't pull the asset into `core_mod`. The server can't play an effect or attach a model that isn't precached.
- **Weapon limits still apply in a match.** Your extra fastfiles load on top of the map's weapons and `core_mod`'s. Keep each one to what its maps need.

### Its own sounds

A fastfile can have its own sound bank, loaded and freed with it:
1. Add `sound,mymod_waw_guns` to the zone (the example has it).
2. Add `mods/mymod/sound/zoneconfig/mymod_waw_guns.szc`, listing its alias files. Start from [`../FFloader/examples/sound/zoneconfig/mymod_waw_guns.szc`](../FFloader/examples/sound/zoneconfig/mymod_waw_guns.szc).
3. Link the fastfile. That also writes the bank: `zone/snd/all/mymod_waw_guns.all.sabl` and `.sabs`, and `zone/snd/en/mymod_waw_guns.en.sabl` and `.sabs`.

- The linker looks for alias CSVs in `share/raw/sound/aliases/`. An `.szc` `"Filename"` also takes a relative path, such as `"../../../../mods/mymod/sound/aliases/mymod_waw_guns.csv"`. A path like that names your mod's folder, so change it if you rename the folder.
- An added fastfile's sounds only play because the DLL gives it a sound bank priority. Without that (`PRIORITY HOOK UNAVAILABLE` in the log), its bank loads but stays silent.
- Alias names are global. With `override`, an alias name the map also uses plays your sound; with `extra`, the map's.

### Linking

```
gdtdb\gdtdb.exe /update
bin\linker_modtools.exe -language english -fs_game mymod -modsource mymod_waw_guns
```

- Relink it whenever its assets change. A change that's only in it doesn't need a `core_mod` build.
- The linker exits with an error code (such as 168) whenever it logs a `^1ERROR`, even if it wrote the fastfile. Judge the build by whether a new `.ff` was written.
- Build with `-language english` at least. Before a fastfile, BO3 loads its localized zone (`en_mymod_waw_guns.ff` for English) and stops the match load if there's none. A player whose language has no file of its own gets the English one from FFloader.

## Scripts: when the fastfile isn't there

Your scripts live in `core_mod` or `zm_mod`, so they run on every map, with or without the extra fastfile. It can also be missing because:
- the map has no rule for it;
- the DLL refused (a BO3 update, or another FFloader mod loaded first this session);
- a player is missing the file.

So check that the fastfile's assets are loaded before using them, and fall back to the map's own:

```c
function mymod_waw_guns_loaded()
{
	return GetWeapon( "mymod_waw_m1_garand" ).name != "none";
}

function __init__()
{
	if ( !mymod_waw_guns_loaded() )
	{
		return; // this map keeps its own weapons
	}
	...
}
```

Do the same in CSC. In menus, `CoD.FFLoader.IsActive()` tells you whether FFloader is running at all.

## Shipping your mod

**Local mod** (`mods/mymod/zone/`):
- `ffloader.dll`;
- each extra fastfile's `.ff` and `en_*.ff`, its `.xpak` if the linker wrote one, and its sound bank (`snd/all/<name>.all.sabl`/`.sabs`, `snd/en/<name>.en.sabl`/`.sabs`).

**Workshop:** the Workshop item has your `zone` folder's files at its top level, so the same files go there. FFloader looks for the DLL in both places (`mods/<mod>/zone/` and `steamapps/workshop/content/311210/<item ID>/`), and logs next to it.

**T7Patch:** players need it, so say in your Workshop description or readme that your mod requires [T7Patch](https://github.com/shiversoftdev/t7patch).

**MinHook's license:** `ffloader.dll` has [MinHook](https://github.com/TsudaKageyu/minhook) built into it, and MinHook's BSD 2-Clause license requires its notice to come with the DLL. Ship MinHook's license text with your mod, for example as `zone/LICENSE.MinHook.txt` next to the DLL. The text is in [`../FFloader/minhook/LICENSE.txt`](../FFloader/minhook/LICENSE.txt), and the release zip has it as `LICENSE.MinHook.txt`.

**Credit:** put "Uses FFloader by TheDutchman and Westcheme" (a link to this repository is welcome) in your Workshop description, readme or in-game credits. The [license](../LICENSE) requires it for public releases.

## Co-op

Every player's game loads the map itself, so every player's FFloader has to add the same fastfiles:
- **Rules without conditions:** nothing to do. Every player has the same mod and the same rules.
- **`workshop`:** the lobby's map is the same for everyone.
- **`dvar`:** the dvar must have the same value on every player's game. A setting only the host has changed isn't enough.

If the games load different fastfiles, their scripts can disagree, and a guest can be disconnected (a clientfield mismatch, for example).

## Troubleshooting

**The game crashes?** Check that [T7Patch](https://github.com/shiversoftdev/t7patch) is installed and running. FFloader doesn't work without it.

Everything else shows in `ffloader.log`, next to the DLL (`mods/<mod>/zone/ffloader.log`). Each line starts with a timestamp in milliseconds.

| Log | Meaning | What to do |
| --- | --- | --- |
| *(no log at all)* | The DLL never ran. | Check that T7Patch is running, then steps 1 to 3: the DLL in `mods/<mod>/zone/`, both `rawfile` lines, the `require` line, and a rebuilt `core_mod`. |
| `REFUSED: this BlackOps3.exe ... isn't the build FFloader supports` | Another BO3 build. | FFloader needs updating for it. Your scripts fall back meanwhile. |
| `REFUSED: DB_LoadXAssets or the zone path lookup isn't what FFloader expects` | Another DLL hooked BO3's loader first, usually another mod's FFloader earlier in this session. | Restart BO3. |
| `REFUSED: can't tell which mod folder this DLL is in` | The DLL isn't in a mod's folder, or the folder name has characters other than `a-z`, `0-9`, `_` and `-`. | Put it in `mods/<mod>/zone/`. |
| `PRIORITY HOOK UNAVAILABLE` | The fastfiles load, but their sounds won't play, and which copy of an asset wins is BO3's choice. | [Report it](#reporting-a-problem). |
| `MAPS REFUSED: ...` | The table the Lua sent isn't valid. The reason follows. | Usually a config problem the Lua didn't catch. |
| `LUA: CONFIG PROBLEMS: ...` | A rule was skipped. | Fix the rule. |
| `MAP zm_x: nothing to load with it` | No rule gives that map a fastfile. | Check the map's zone name. |
| `MAP zm_x: not loading a, a.ff isn't in the mod's zone folder` | Not linked, or not copied. | Link it ([step 4](#4-make-the-extra-fastfile)). |
| `MAP zm_x: not loading a, en_a.ff isn't in the mod's zone folder` | The localized zone is missing. | Link with `-language english` and ship `en_a.ff`. |
| `MAP zm_x: not loading a, it or its localized zone isn't in the game's zone folder` | A `stock` fastfile that doesn't exist. | Check its name in the game's `zone` folder. |
| `MAP zm_x: a is already in the request` | BO3 loads that fastfile with this map already. | Nothing: it's loaded. |
| `MAP zm_x: adding nothing, the loaded mod isn't mymod` | This DLL belongs to another mod folder. | Each mod ships its own copy, in its own folder. |
| `PATH ...: left to BO3` | A lookup FFloader didn't redirect, with the reason. | Logged to show what BO3 asked for. |
| `FREE: BO3 unloads a ...` | BO3 asked to free an added fastfile (back at the menu, or a mod reload). | Nothing: that's the normal end of a match. |

**Sounds don't play?** In the console log (`logfile 2`), a loaded bank shows as `SOUND Adding Bank <name>.all <priority>`. If the bank isn't there, check the zone's `sound,` line and the `snd/` files.

## Reporting a problem

[Open an issue](https://github.com/TheDutchman45/FFloader/issues) with:
- your `ffloader.log`;
- your `ui/ffloader_config.lua`;
- the map, and what you expected to happen;
- whether T7Patch was running.
