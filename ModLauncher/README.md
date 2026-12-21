# ModLauncher (FFloader edition)

Treyarch's Black Ops III Mod Tools launcher, with one change for FFloader: **the Mods list shows every `.zone` file in a mod's `zone_source` folder**, not only `core_mod`, `mp_mod`, `cp_mod` and `zm_mod`. So an extra fastfile, which is linked on its own, can be ticked and built like any other zone.

It's based on Treyarch's source, [TreyarchGames/ModLauncher](https://github.com/TreyarchGames/ModLauncher), commit `6ce0afd` (2020-07-13), which already has the **Save Log** button.

**It's already built.** To use it, follow [Installing](#installing). You only need [Building it yourself](#building-it-yourself) if you want to change the launcher.

**Contents**
- [Installing](#installing)
- [Using it](#using-it)
- [What's changed](#whats-changed)
- [Building it yourself](#building-it-yourself)
- [License](#license)
- [Treyarch's original notes](#treyarchs-original-notes)

## Installing

The ready-to-use launcher is in [`prebuilt/bin/`](prebuilt/bin/). It goes into the Mod Tools' `bin` folder, in place of Treyarch's launcher.

1. **Open the Mod Tools' `bin` folder.** In your Steam Library, right-click **Call of Duty: Black Ops III - Mod Tools** (listed under Tools), then choose **Manage → Browse local files**, and open the `bin` folder. It's the folder with Treyarch's `modlauncher.exe` in it.
2. **Back up Treyarch's launcher.** Rename `modlauncher.exe` to `modlauncher.original.exe`.
3. **Copy everything inside [`prebuilt/bin/`](prebuilt/bin/)** into that `bin` folder, subfolders included. If Windows asks, replace the files.
4. **Start the Mod Tools from Steam** as usual.

What you added:

| File | What it is |
| --- | --- |
| `modlauncher.exe` | This launcher. |
| `Qt5Core.dll`, `Qt5Gui.dll`, `Qt5Widgets.dll`, `Qt5Svg.dll` | Qt 5.15.2, the UI library the launcher is built with. |
| `platforms/`, `styles/`, `imageformats/`, `iconengines/` | Qt's plugins: the Windows backend, the native look, and image loading. |

Treyarch's other tools (Radiant, the Asset Editor) use their own copy of Qt, with different file names (`Qt5Core64r.dll`, ...) and their plugins in `Qt5Modules64r/`, so none of their files are replaced.

**It doesn't start?** If Windows mentions `MSVCP140.dll` or `VCRUNTIME140.dll`, or the launcher closes right away, install the latest [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist) for **x64**.

**To undo it,** delete `modlauncher.exe` and rename `modlauncher.original.exe` back. The Qt files can stay: nothing else uses them.

A Mod Tools update, or Steam's **Verify integrity of tool files**, can put Treyarch's launcher back. If your extra zones disappear from the Mods list, copy `modlauncher.exe` from `prebuilt/bin/` again.

## Using it

It works like Treyarch's launcher. The only difference is in the **Mods** list:
1. Open a mod. Under it you see every `.zone` file in `mods/<mod>/zone_source/`: `core_mod`, `mp_mod`, `cp_mod` and `zm_mod` first (those the mod has), then the others by name.
2. Tick an extra fastfile's zone (such as `mymod_waw_guns`) and press **Build**. That runs `linker_modtools.exe -fs_game <mod> -modsource <zone>`, as for `core_mod`, and writes `mods/<mod>/zone/<zone>.ff`.

Every `.zone` file is listed, including files that are only `#include`d by another zone (a `weaponset_*.zone`, say). Don't tick those: they aren't zones of their own, and linking one fails.

What to put in an extra fastfile, and how FFloader loads it, is in [`../mod/README.md`](../mod/README.md).

## What's changed

| File | Change |
| --- | --- |
| `mlMainWindow.cpp` | `PopulateFileList()` lists every `*.zone` in `mods/<mod>/zone_source/`: the four standard zones first, in their usual order, then the others by name. Ticking one and pressing Build runs `linker_modtools.exe -fs_game <mod> -modsource <zone>`, as for `core_mod`. |
| `stdafx.h` | A stand-in for `stdext::make_checked_array_iterator`, only on Visual Studio 2026 and later. Qt 5.15's headers call it, and VS 2026's standard library removed it ("`stdext`: identifier not found"). |
| `ModLauncher.vcxproj` | Every configuration uses the Visual Studio 2026 toolset (`v145`). **External_Release \| x64** builds into `x64/External_Release/`. Treyarch's project wrote the exe straight into the Mod Tools' `bin` folder, over the installed launcher. It also defines `QT_NO_DEBUG` and links with `/PDBALTPATH:%_PDB%`, so the exe holds no folder paths from the PC that built it. |

Each changed file carries a note saying it was changed, as the Apache License asks.

## Building it yourself

Only needed to change the launcher. Everything here happens in this `ModLauncher` folder.

### What you need

- **Visual Studio 2026** with the **Desktop development with C++** workload ([download](https://visualstudio.microsoft.com/downloads/)). Visual Studio 2019 or 2022 also work: after opening `ModLauncher.sln`, go to **Project → Properties → General** and set **Platform Toolset** to `v142` (2019) or `v143` (2022) for the External_Release | x64 configuration.
- **Qt 5.15.2 for 64-bit MSVC** (`msvc2019_64`). Install it with the [Qt Online Installer](https://www.qt.io/download-qt-installer): in the component list, tick **Archive** to see 5.15.2, then pick **MSVC 2019 64-bit** under it. Then set a `QTDIR` environment variable to that folder, such as `C:\Qt\5.15.2\msvc2019_64`, and restart Visual Studio. The Qt VS Tools extension isn't needed.
- **The Steamworks SDK, version 1.37 exactly.**
  1. Sign in at the [Steamworks downloads page](https://partner.steamgames.com/downloads/list) with your Steam account.
  2. Download **`steamworks_sdk_137.zip`** (v1.37). Not the newest version: the `steam_api64.dll` in every BO3 `bin` folder is from 1.37, and an exe built with a newer SDK calls Steam functions that DLL doesn't have, so it won't start.
  3. Unzip it and copy its `sdk` folder into this `ModLauncher` folder, so that `ModLauncher/sdk/public/steam/steam_api.h` exists.

  The SDK isn't included in this repository because Valve's SDK license doesn't allow sharing it. `.gitignore` keeps your copy out of commits.

### Build

1. Open `ModLauncher.sln` in Visual Studio.
2. In the toolbar, set the two dropdowns to **External_Release** and **x64**. That configuration links the standard Qt library names (`Qt5Core.lib`, ...). The others are Treyarch's: **Release** links Treyarch's own renamed Qt (`Qt5Core64r.lib`), and the rest haven't been tried with this setup.
3. Choose **Build → Build Solution**. The `C5240 '[[nodiscard]]'` warnings come from Qt's own headers and are harmless. A good build ends with `1 succeeded`.
4. The exe is `x64/External_Release/ModLauncher.exe`. The build never touches your BO3 folder.

### Run your build

The exe needs Qt's DLLs and Steam's DLL next to it. Open a command prompt in `x64/External_Release` (in File Explorer, type `cmd` in the address bar and press Enter) and run:

```
"%QTDIR%\bin\windeployqt.exe" --release --no-translations --no-angle --no-opengl-sw --no-system-d3d-compiler --no-compiler-runtime ModLauncher.exe
copy "<Mod Tools folder>\bin\steam_api64.dll" .
echo 455130> steam_appid.txt
```

- `windeployqt` copies the Qt DLLs and plugins in. The options leave out what the launcher doesn't use (translations and OpenGL/Direct3D support).
- `steam_api64.dll` is the one from your Mod Tools' `bin` folder, the same one the installed launcher uses.
- `steam_appid.txt` tells Steam the launcher belongs to BO3 (app 455130), which it needs when you start it yourself instead of through Steam. That includes starting it from Visual Studio.

Then double-click `ModLauncher.exe`, with Steam running. It finds BO3 and the Mod Tools through the `TA_GAME_PATH` and `TA_TOOLS_PATH` environment variables that the Mod Tools set, so it runs from any folder.

To install your build, copy `ModLauncher.exe` into the Mod Tools' `bin` folder as `modlauncher.exe`, along with the Qt files, as in [Installing](#installing).

### Updating `prebuilt/`

When you change the launcher, refresh the ready-to-use copy so others get your change. From this `ModLauncher` folder:

```
copy x64\External_Release\ModLauncher.exe prebuilt\bin\modlauncher.exe
"%QTDIR%\bin\windeployqt.exe" --release --dir prebuilt\bin --no-translations --no-angle --no-opengl-sw --no-system-d3d-compiler --no-compiler-runtime x64\External_Release\ModLauncher.exe
```

## License

- **The launcher** (its source and `prebuilt/bin/modlauncher.exe`): Apache License 2.0, see [`LICENSE`](LICENSE). Copyright 2016 Activision Publishing, Inc. FFloader's changes are under the same license.
- **Qt** (the Qt DLLs and plugin folders in [`prebuilt/bin/`](prebuilt/bin/)): Qt 5.15.2 by The Qt Company, unmodified, under the GNU LGPL version 3. See [`prebuilt/LICENSE.Qt.LGPL3.txt`](prebuilt/LICENSE.Qt.LGPL3.txt), and the GNU GPL version 3 it builds on, [`prebuilt/LICENSE.Qt.GPL3.txt`](prebuilt/LICENSE.Qt.GPL3.txt). Qt's source code is at [download.qt.io](https://download.qt.io/archive/qt/5.15/5.15.2/single/). You may replace these DLLs with your own build of Qt 5.15.
- **The Steamworks SDK** belongs to Valve and isn't included (see [What you need](#what-you-need)).

## Treyarch's original notes

> This is the Launcher App used by the Call of Duty: Black Ops III Mod Tools.
>
> You'll need the Qt and Steam SDK installed. We use VS 2012 to compile but newer versions should work too, even though we don't provide a Qt Creator project it should still be possible to use it if you create your own project.
>
> Opening the project with a different version of VS may display a prompt to upgrade, this is ok and shouldn't cause any problems.
>
> If you have the Qt VS Plugin installed you may get a message saying "There's no Qt Version assigned to this project for platform x64. Please use the 'change Qt version' feature and choose a valid Qt version for this platform", just select your Qt version from the Qt Project Settings Dialog. The plugin is not needed to compile the Launcher.
>
> You'll need to change the compiler and linker search paths to where you have the Qt and Steam SDK installed. Note that the version of the Steam SDK that you use must match the DLL in game\bin (currently 1.37) or you'll get errors when trying to run.
>
> Use the 'Release External' configuration to compile, as this matches the standard Qt DLL names.
>
> If you're trying to debug or launch the application from Visual Studio you'll need to create a file called steam_appid.txt with the number 455130 in the same folder of the exe.
