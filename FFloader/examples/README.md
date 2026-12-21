# Examples: an extra fastfile

Starting points for your own extra fastfile, a fastfile FFloader loads with the maps you choose. Both files use the name `mymod_waw_guns`. Rename them, and the name inside them, to your own.

| File | Copy it to | What it is |
| --- | --- | --- |
| [`zone_source/mymod_waw_guns.zone`](zone_source/mymod_waw_guns.zone) | `mods/<yourmod>/zone_source/` | The zone file: which assets go in the fastfile. |
| [`sound/zoneconfig/mymod_waw_guns.szc`](sound/zoneconfig/mymod_waw_guns.szc) | `mods/<yourmod>/sound/zoneconfig/` | The fastfile's own sound bank. Only needed if it has sounds; otherwise delete the `sound,` line in the zone file. |

Then link the zone on its own, and give it to some maps in `ui/ffloader_config.lua`. The full steps are in [`../../mod/README.md`](../../mod/README.md), under [Quick start](../../mod/README.md#quick-start) and [Making an extra fastfile](../../mod/README.md#making-an-extra-fastfile).
