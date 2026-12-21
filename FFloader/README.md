# FFloader: the DLL's source

This folder is the source of `ffloader.dll`, the part of FFloader that hooks BO3's fastfile loader. It's for anyone who wants to change FFloader, rebuild it, or update it for a new BO3 build.

**Just want to use FFloader in your mod?** You don't need this folder. The DLL is already built in [`../mod/zone/ffloader.dll`](../mod/zone/), and [`../mod/README.md`](../mod/README.md) explains how to set it up.

> [!IMPORTANT]
> **Requires [T7Patch](https://github.com/shiversoftdev/t7patch).** FFloader works in game with T7Patch running. Without it the game crashes, and the cause isn't known yet. If you find it, please [open an issue](https://github.com/TheDutchman45/FFloader/issues).

**Contents**
- [What's in this folder](#whats-in-this-folder)
- [Building](#building)
- [Tests](#tests)
- [Updating for a new BO3 build](#updating-for-a-new-bo3-build)
- [Engine details](#engine-details)
- [The DLL's Lua functions](#the-dlls-lua-functions)
- [Credits and license](#credits-and-license)

## What's in this folder

```
FFloader/
├── src/ffloader.cpp     the DLL's whole source
├── tests/               offline tests: ffloader_test.cpp and run_tests.sh
├── minhook/             MinHook, the hooking library (BSD 2-Clause, kept as is)
├── examples/            an extra fastfile's zone file and sound bank config, for modders
└── build.sh             builds the DLL into ../mod/zone/ffloader.dll
```

The DLL works with two Lua files that a mod ships, [`../mod/ui/ffloader.lua`](../mod/ui/ffloader.lua) and [`../mod/ui/ffloader_config.lua`](../mod/ui/ffloader_config.lua). The Lua reads the mod's rules and hands the DLL a table of which fastfiles go with which maps ([format](#the-dlls-lua-functions)). The DLL does the loading.

## Building

### What you need

FFloader is built with **MinGW-w64** (GCC for Windows). MinHook is included, so there's nothing else to download.

| System | Install |
| --- | --- |
| **Windows** | [MSYS2](https://www.msys2.org/). In its **UCRT64** shell, run `pacman -S mingw-w64-ucrt-x86_64-gcc`. |
| **Linux** | MinGW-w64 (Arch: `mingw-w64-gcc`; Debian/Ubuntu: `g++-mingw-w64-x86-64`), and Wine to run the tests. |

To use another compiler, set `CC` and `CXX` before running the scripts.

### Build

From this folder (on Windows, in the MSYS2 UCRT64 shell):

```
./build.sh
```

That writes `../mod/zone/ffloader.dll`, replacing the prebuilt one. To build somewhere else, such as straight into a mod you're testing:

```
./build.sh path/to/mods/<yourmod>/zone/ffloader.dll
```

The DLL is fully static: it needs only `kernel32` and the Universal C Runtime, which every Windows 10+ and Proton has.

After replacing the DLL, fully restart BO3: the old copy stays loaded until the game exits.

## Tests

```
./tests/run_tests.sh
```

The tests run on your PC, without BO3: directly on Windows, under Wine on Linux (in its own prefix, `~/.cache/ffloader_wine`, made on the first run). They end with `0 failure(s)` when everything passes.

[`tests/ffloader_test.cpp`](tests/ffloader_test.cpp) includes the DLL's source and stands in for the engine. It covers:
- parsing the table the Lua sends;
- where each mode's zone goes in a load request;
- the modes' classes, unload masks and frees;
- priorities;
- path routing, localized zones included;
- the check that the loaded mod is the DLL's own;
- the static storage for rewritten requests.

Run them after every change. They can't tell you whether BO3 accepts the result, though: only a test in game can.

## Updating for a new BO3 build

FFloader only hooks the exact `BlackOps3.exe` it was written for: Steam build 24784313, PE checksum `0x6531394`, image size `0x1d75bc00`. On any other build it hooks nothing and logs `REFUSED: this BlackOps3.exe ... isn't the build FFloader supports`. Mods keep working, just without their extra fastfiles.

To support a new build, find the same functions and data in the new exe and update the constants at the top of [`src/ffloader.cpp`](src/ffloader.cpp):

| Constant | What it is |
| --- | --- |
| `kCheckSum`, `kSizeOfImage` | The new exe's PE checksum and image size, which identify the build. |
| `kLoadAssetsRva`, `kLoadAssetsPrologue` | `DB_LoadXAssets` and its first bytes. |
| `kZonePathRva`, `kZonePathPrologue` | The zone file path lookup and its first bytes. |
| `kZonePriorityRva`, `kZonePriorityPrologue` | The zone priority function (`FastFilePriority`) and its first bytes. |
| `kActiveModRva`, `kPublisherIdOffset` | The loaded mod's Workshop record, and where its publisher ID is in it. |

Then check that the structures and classes in [Engine details](#engine-details) still hold. Run the tests, test in game, and bump `kVersion` if the DLL's behaviour changes.

## Engine details

The addresses here are for BlackOps3.exe Steam build 24784313. Each hooked function must also start with the exact bytes expected, so a changed or already-hooked function is refused.

### The hooks

| Function | RVA | What FFloader does |
| --- | --- | --- |
| `DB_LoadXAssets( zones, count, sync, suppress )` | `0x14236c0` | Adds the map's fastfiles to the request, just before the map's own zone. |
| The zone file path lookup | `0x20c9020` | Points the added mod fastfiles, and their localized zones, at the mod's `zone` folder. |
| The zone priority function (`FastFilePriority`) | `0x1421e90` | Gives each mode's zones a real priority. Optional: without it everything still loads, but the sounds are silent. |

A request is a list of 0x28-byte `ZoneInfo` entries: name, alloc classes, free classes, slots, buffer. A map's own zone is the entry named and allocated in class `0x800` that frees nothing. The loaded mod's folder (or Workshop ID) is read from its Workshop record at RVA `0x1670dd20` + 132, and compared with the folder the DLL is in.

### The modes' memory classes

BO3 decides three things from a zone's memory classes:
- **Where its file is** (the zone open at RVA `0x1425030`):
  - with `0x40` or `0x100` (`core_mod`'s and `zm_mod`'s classes), BO3 asks the mod's path lookup, which FFloader hooks;
  - with a bit of `0x3000c00`, the Workshop map lookup;
  - otherwise it opens `<game>/zone/<name>.ff` directly.
- **What loading it unloads** (`DB_LoadXAssets`, RVA `0x1423850`): every loaded zone whose classes intersect a mask. BO3 builds the mask from the highest of three class groups (`0xfff`, `0x1f000`, `0x3fe0000`) the zone has bits in, from its lowest bit there up.
- **What frees it:**
  - returning to the menu frees `0x2008a00`, widened to `0x2018e00`;
  - a mod reload frees `0x140`, widened to `0xfc0`.

| Mode | Classes | File | Unload mask | Priority (zone / localized zone) |
| --- | --- | --- | --- | --- |
| `stock` | `0x4200` | the game's `zone` folder, directly | `0x1c000` | `zm_common`'s less 2: 1013 / 1012 |
| `override` | `0x8040` | mod lookup, routed by FFloader | `0x18000` | `core_mod`'s: 1409 / 1408 |
| `extra` | `0x10040` | mod lookup, routed by FFloader | `0x10000` | class `0x8000`'s: 1017 / 1016 |

- The modes use bits `0x4000`, `0x8000` and `0x10000` of the middle group. No zone in a logged Zombies match used them.
- Each mode's mask covers only itself and the modes after it. They're added in that order, so loading one never unloads another, nor `core_mod`, `zm_common`, `zm_mod`, the map or the menu.
- `0x200` is the class BO3 loads `zm_levelcommon` in for a Workshop map; `0x40` is `core_mod`'s. The return-to-menu or mod-reload free covers each mode, so the added zones are freed with the match. The map request's own free (`0x400000`), the menu's (`0x800000`) and a map change's (`0x800`) don't touch them.

### Priority

BO3 gives each zone a `FastFilePriority` from its exact class. Only some classes have one:

| Class | Zone | Priority |
| --- | --- | --- |
| `0x80` | `zm_common` | 1014 |
| `0x800` | a stock map | 1018 (a Workshop map: 1406) |
| `0x40` | `core_mod` | 1408 |
| `0x100` | `zm_mod` | 1410 |

- BO3 adds 1 for a zone that isn't localized, and 100 for a patch zone. Any other class gets 0.
- BO3 uses the priority to pick which copy of a duplicate asset wins (RVA `0x1423d20`), and as the zone's sound bank priority (RVA `0x1426210`). A bank with priority 0 loads, but its sounds don't play.
- The added zones' classes would all get 0, so the priority hook ranks each mode as the class in the table above.

### Paths and localized zones

- Before each zone, BO3 loads its localized zone, `<language>_<zone>`, and stops the match load if it can't find one. So FFloader routes that lookup too.
- The linker only builds the localized zones of the languages it's given, so a language without its own file gets `en_<zone>.ff`.
- FFloader only adds a mod fastfile when both `<zone>.ff` and a localized zone are in the mod's folder. It only adds a stock fastfile when both are in the game's `zone` folder.

### Static storage

Map loads are asynchronous, so BO3 can read the request and its names after `DB_LoadXAssets` returns:
- The modified request lives in static storage, never on the stack. BO3's own request is never modified: FFloader hands it a copy with the zones added.
- Four copies rotate, so a copy is only reused four map loads later.

## The DLL's Lua functions

The Lua calls these through `package.loadlib`:

| Function | Does |
| --- | --- |
| `FFLoader_SetMaps( text )` | Replaces the table and returns its entry count. The first call installs the hooks. Returns nothing if the DLL can't run, or if the text isn't valid (the old table stays). |
| `FFLoader_Note( text )` | Writes `LUA: <text>` to the log. |
| `FFLoader_Version()` | Returns `1`. |

`text` is a list of entries separated by spaces, in the form `map=mode:zone`:
- `map` is a map's zone name, or `*` for every map without its own entry in that mode;
- `mode` is `stock`, `override` or `extra`;
- `zone` is a fastfile's name, or `-` for none.

For example: `zm_prototype=extra:mymod_waw_guns *=override:mymod_sounds zm_mycustom=override:-`.

## Credits and license

- **FFloader:** TheDutchman and Westcheme. MIT License with an attribution condition, see [`../LICENSE`](../LICENSE). A public release that uses FFloader, or a modified version of it, must credit "TheDutchman and Westcheme" somewhere its users can see.
- **MinHook** ([`minhook/`](minhook/)): Tsuda Kageyu, with the Hacker Disassembler Engine by Vyacheslav Patkov. BSD 2-Clause License, see [`minhook/LICENSE.txt`](minhook/LICENSE.txt).
