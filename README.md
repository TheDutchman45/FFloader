# FFloader

**Load extra fastfiles with the maps that need them, in Call of Duty: Black Ops III mods.**

FFloader lets a BO3 Zombies mod pack assets (weapons, models, sounds, ...) into fastfiles of their own and load each one only with the maps that use it, instead of loading everything everywhere.

> [!WARNING]
> **Not tested in game yet.** FFloader comes from a loader that ran in BO3, but this generic version has only passed its offline tests so far. If you try it, please [open an issue](https://github.com/TheDutchman45/FFloader/issues) with your `ffloader.log`, whether it worked or not.

## Credit (required)

If you release a mod, map or anything else that uses FFloader, or a modified version of it, you must credit **TheDutchman and Westcheme** somewhere its users can see it: your Workshop description, your readme, or your in-game credits. For example:

> Uses FFloader by TheDutchman and Westcheme: https://github.com/TheDutchman45/FFloader

This is a condition of the [license](LICENSE). Private use doesn't need credit.

## How it works

Normally BO3 loads a mod's `core_mod` at the menu and its `zm_mod` with every map, and nothing else. So everything a mod adds is in memory on every map, and in the menu too, where BO3 crashes somewhere between 117 and 159 weapons.

FFloader adds another way to load assets:

1. **Make separate zone files.** Next to `core_mod.zone`, create zone files of your own, such as `zone_source/mymod_waw_guns.zone`, each listing some assets.
2. **Compile each one in the Mod Tools.** Linking a zone file on its own turns it into a fastfile of its own: `zone/mymod_waw_guns.ff`. Use the Mod Tools' linker from the command line, or the [ModLauncher](ModLauncher/) in this repository.
3. **Say which maps get which fastfile**, in a small Lua config: `{ maps = { "zm_prototype", "zm_asylum" }, extra = "mymod_waw_guns" }`.
4. **FFloader finds and loads them.** When a match starts, your mod's Lua hands the rules to `ffloader.dll`, which ships in your mod's `zone` folder. The DLL adds your fastfiles to BO3's own load of the map. BO3 finds them in your mod's `zone` folder, loads them with the map, and frees them when the match ends.

```
zone_source/mymod_waw_guns.zone
        │
        │  link it on its own in the Mod Tools
        ▼
zone/mymod_waw_guns.ff   ◀── ui/ffloader_config.lua: "load it with Nacht der Untoten"
        │
        │  a match on Nacht starts: ffloader.dll adds it to BO3's load of the map
        ▼
loaded with Nacht, freed back at the menu
```

Each fastfile is loaded in one of three modes:

| Mode | The fastfile is in | When the map has the same asset |
| --- | --- | --- |
| `extra` | your mod's `zone` folder | the map's copy is used |
| `override` | your mod's `zone` folder | your copy is used |
| `stock` | the game's own `zone` folder, such as Treyarch's `zm_levelcommon` | the map's copy is used |

To use it you don't write C++ or build anything: copy three files into your mod, add a few lines to two files, and write your rules.

## What's in this repository

| Folder | What it is | Instructions |
| --- | --- | --- |
| [`mod/`](mod/) | What your mod needs: the Lua loader, the config file for your rules, and the prebuilt DLL. **Start here.** | [`mod/README.md`](mod/README.md) |
| [`FFloader/`](FFloader/) | The DLL's source, its offline tests, and example zone files. | [`FFloader/README.md`](FFloader/README.md) |
| [`ModLauncher/`](ModLauncher/) | Treyarch's Mod Tools launcher, changed to list every zone file of a mod, so an extra fastfile can be built with a click. Already built, in [`ModLauncher/prebuilt/bin/`](ModLauncher/prebuilt/bin/). | [`ModLauncher/README.md`](ModLauncher/README.md) |

Each folder's README explains how to use, build and install that part.

### ModLauncher is ready to use

You don't need to build the ModLauncher. Copy everything inside [`ModLauncher/prebuilt/bin/`](ModLauncher/prebuilt/bin/) into the Mod Tools' `bin` folder, the one with Treyarch's `modlauncher.exe` (rename that one to back it up first). Then start the Mod Tools from Steam as usual. Step by step, and how to undo it: [`ModLauncher/README.md`](ModLauncher/README.md#installing).


## Dependencies for building

You only need these to change and rebuild a part. The DLL in [`mod/zone/`](mod/zone/) and the launcher in [`ModLauncher/prebuilt/`](ModLauncher/prebuilt/) are already built.

| To build | You need | How |
| --- | --- | --- |
| `ffloader.dll` | **Windows:** [MSYS2](https://www.msys2.org/) with `mingw-w64-ucrt-x86_64-gcc`.<br>**Linux:** MinGW-w64, and Wine for the tests. | [`FFloader/README.md`](FFloader/README.md#building) |
| `ModLauncher.exe` | Visual Studio 2026 (or 2019/2022) with "Desktop development with C++"; Qt 5.15.2 for 64-bit MSVC (`msvc2019_64`); the Steamworks SDK **1.37** exactly, `steamworks_sdk_137.zip` from the [Steamworks downloads page](https://partner.steamgames.com/downloads/list) (sign in with your Steam account). | [`ModLauncher/README.md`](ModLauncher/README.md#building-it-yourself) |
| Your extra fastfiles | The BO3 Mod Tools (`linker_modtools.exe`). | [`mod/README.md`](mod/README.md#making-an-extra-fastfile) |

MinHook, the hooking library the DLL uses, is included in [`FFloader/minhook/`](FFloader/minhook/).

## License

FFloader is under the **MIT License with an attribution condition**: see [`LICENSE`](LICENSE). In short, you can use, change and share it, as long as you:
- keep the copyright and license text with any copy of FFloader's code, and
- credit TheDutchman and Westcheme in anything you release publicly that uses it.

Some parts keep their own licenses:
- [`ModLauncher/`](ModLauncher/): Apache License 2.0, Copyright 2016 Activision Publishing, Inc. FFloader's changes to it are under the same license. See [`ModLauncher/LICENSE`](ModLauncher/LICENSE).
- The Qt DLLs and plugins in [`ModLauncher/prebuilt/bin/`](ModLauncher/prebuilt/bin/): Qt 5.15.2 by The Qt Company, unmodified, under the GNU LGPL version 3. See [`ModLauncher/README.md`](ModLauncher/README.md#license).
- [`FFloader/minhook/`](FFloader/minhook/): BSD 2-Clause License, Copyright Tsuda Kageyu, with portions Copyright Vyacheslav Patkov. See [`FFloader/minhook/LICENSE.txt`](FFloader/minhook/LICENSE.txt).

## Credits

- **TheDutchman and Westcheme**: FFloader.
- **Tsuda Kageyu**: [MinHook](https://github.com/TsudaKageyu/minhook), with the Hacker Disassembler Engine by **Vyacheslav Patkov**.
- **Treyarch**: the original [ModLauncher](https://github.com/TreyarchGames/ModLauncher).
- **The Qt Company**: [Qt](https://www.qt.io/), which the ModLauncher is built with.

FFloader is a fan project. It isn't affiliated with or endorsed by Activision or Treyarch. Call of Duty and Black Ops are trademarks of Activision Publishing, Inc.

## Reporting a problem

[Open an issue](https://github.com/TheDutchman45/FFloader/issues) with your `ffloader.log`, your `ui/ffloader_config.lua`, and the map you loaded. [`mod/README.md`](mod/README.md#troubleshooting) explains what each log line means.
