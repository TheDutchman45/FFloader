-- FFloader configuration: which extra fastfiles BO3 loads with which maps.
-- The full reference is in mod/README.md of the FFloader repository, under "Configuration".
--
-- Each rule names some maps and the fastfiles to load with them:
--   maps     = "zm_tomb", a list { "zm_prototype", "zm_asylum" }, a group (FFLoader.Maps.BO3,
--              FFLoader.Maps.Chronicles or FFLoader.Maps.Treyarch), or "*" for every map, custom maps too.
--   extra    = a fastfile in your mod's zone folder. If the map has the same asset, the map's copy wins.
--   override = a fastfile in your mod's zone folder. If the map has the same asset, yours wins.
--   stock    = a fastfile from the game's own zone folder, such as "zm_levelcommon".
-- Fastfile names go without ".ff". At most one extra, one override and one stock fastfile per map: to
-- load more, #include their zones into one zone.
--
-- Optional conditions; the rule only counts while they're true:
--   dvar = "name", value = 1    the dvar has this value (value defaults to 1; { 1, 2 } means either)
--   workshop = "2910206016"     the lobby's map is this Workshop item (digits in quotes)
--
-- Which rule wins, for each map and each of extra/override/stock: a rule that names the map beats a "*"
-- rule, and among those, the first one in the list whose conditions are true. false means "nothing",
-- e.g. { maps = "zm_mycustom", override = false } keeps a "*" override fastfile off one map.
--
-- Maps are named by their zone name: zm_prototype for Nacht der Untoten, zm_factory for The Giant, ...
-- (mod/README.md has the list). ffloader.log names every map you load: "MAP zm_tomb: ...".
local FFLoader = CoD.FFLoader

FFLoader.Rules = {
	-- Your rules go here. Some examples; remove the -- in front of one to use it.

	-- mymod_waw_guns.ff with the three World at War maps:
	-- { maps = { "zm_prototype", "zm_asylum", "zm_sumpf" }, extra = "mymod_waw_guns" },

	-- mymod_sounds.ff with every Treyarch map, its sounds beating the map's:
	-- { maps = FFLoader.Maps.Treyarch, override = "mymod_sounds" },

	-- The same with a Workshop map, but only when it's that Workshop item (another map could use the
	-- same zone name):
	-- { maps = "zm_coast", workshop = "2910206016", override = "mymod_sounds" },

	-- Treyarch's zm_levelcommon (BO3 loads it with Workshop maps) with The Giant too:
	-- { maps = "zm_factory", stock = "zm_levelcommon" },

	-- A different fastfile depending on a setting (the dvar mymod_gun_set):
	-- { maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = 1, extra = "mymod_bo1_guns" },
	-- { maps = FFLoader.Maps.Chronicles, dvar = "mymod_gun_set", value = 2, extra = "mymod_bo2_guns" },
}
