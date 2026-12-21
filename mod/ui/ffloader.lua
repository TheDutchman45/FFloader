-- FFloader: loads extra fastfiles together with the maps that use them. See mod/README.md of the
-- FFloader repository.
--
-- This file finds ffloader.dll in your mod's folder and tells it which extra fastfiles each map needs,
-- following the rules in ui/ffloader_config.lua. When a match starts, the DLL adds them to BO3's load
-- of that map. You shouldn't need to edit this file: your rules go in ui/ffloader_config.lua.
--
-- Setup, in your mod's lobby menu (ui/uieditor/menus/Lobby/Lobby.lua) or another front-end Lua file:
--   require( "ui.ffloader" )        -- near the top
--   CoD.FFLoader.Attach( self )     -- in LUI.createMenu.Lobby, just before "return self"
-- and in zone_source/core_mod.zone:
--   rawfile,ui/ffloader.lua
--   rawfile,ui/ffloader_config.lua
CoD = CoD or {}
CoD.FFLoader = CoD.FFLoader or {}
local FFLoader = CoD.FFLoader

FFLoader.DLL_NAME = FFLoader.DLL_NAME or "ffloader.dll"
local REFRESH_MS = 500
-- The modes, in the order the DLL adds them before the map
local MODES = { "stock", "override", "extra" }
local RULE_FIELDS = { maps = true, stock = true, override = true, extra = true, dvar = true, value = true, workshop = true }
-- A mod's own zones; BO3 loads them already
local RESERVED_ZONES = { core_mod = true, zm_mod = true, mp_mod = true, cp_mod = true }

-- Map groups for a rule's maps
FFLoader.Maps = {
	-- Black Ops III: Shadows of Evil, The Giant, Der Eisendrache, Zetsubou No Shima, Gorod Krovi, Revelations
	BO3 = { "zm_zod", "zm_factory", "zm_castle", "zm_island", "zm_stalingrad", "zm_genesis" },
	-- Zombies Chronicles: Nacht der Untoten, Verruckt, Shi No Numa, Kino der Toten, Ascension, Shangri-La,
	-- Moon, Origins
	Chronicles = { "zm_prototype", "zm_asylum", "zm_sumpf", "zm_theater", "zm_cosmodrome", "zm_temple", "zm_moon", "zm_tomb" },
	Treyarch = {},
}
for _, group in ipairs( { FFLoader.Maps.BO3, FFLoader.Maps.Chronicles } ) do
	for _, map in ipairs( group ) do
		table.insert( FFLoader.Maps.Treyarch, map )
	end
end

-- Your rules (ui/ffloader_config.lua sets them)
FFLoader.Rules = FFLoader.Rules or {}
local okConfig, configError = pcall( require, "ui.ffloader_config" )
FFLoader.configError = not okConfig and tostring( configError ) or nil

local function AsList( value )
	if type( value ) == "table" then
		return value
	elseif value == nil then
		return {}
	end
	return { value }
end

-- A map or fastfile name: 1 to 63 of a-z, 0-9 and _
local function ValidName( name )
	return type( name ) == "string" and string.len( name ) <= 63 and string.match( name, "^[a-z0-9_]+$" ) ~= nil
end

-- Whether a dvar has this value. Read with IsDvarValueEqualTo: Engine.GetDvarString returns nothing for
-- a mod's own dvars in the menu.
local function DvarIs( dvar, value )
	if type( IsDvarValueEqualTo ) ~= "function" then
		return false
	end
	local ok, equal = pcall( IsDvarValueEqualTo, dvar, tostring( value ) )
	return ok and equal and true or false
end

-- The lobby's map (ui_mapname): a Workshop item ID for a Workshop map, a map name otherwise; "" if unknown.
-- A random pick is the real map too, only hidden in the lobby.
function FFLoader.LobbyMap()
	if Dvar and Dvar.ui_mapname then
		local ok, map = pcall( function ()
			return Dvar.ui_mapname:get()
		end )
		if ok and map ~= nil then
			return tostring( map )
		end
	end
	if Engine and type( Engine.GetDvarString ) == "function" then
		local ok, map = pcall( Engine.GetDvarString, "ui_mapname" )
		if ok and map ~= nil then
			return tostring( map )
		end
	end
	return ""
end

-- A rule's problems (added to problems); true if it can be used
local function CheckRule( rule, where, problems )
	if type( rule ) ~= "table" then
		table.insert( problems, where .. " isn't a table: put it in { }" )
		return false
	end
	local ok = true
	local function Problem( text )
		table.insert( problems, where .. ": " .. text )
		ok = false
	end
	-- Two loop variables: BO3's Lua runs a one-variable pairs loop zero times
	for key, _value in pairs( rule ) do
		if not RULE_FIELDS[key] then
			Problem( "unknown field '" .. tostring( key ) .. "'" )
		end
	end
	local anyMode = false
	for _, mode in ipairs( MODES ) do
		local zone = rule[mode]
		if zone == false then
			anyMode = true
		elseif type( zone ) == "string" then
			anyMode = true
			zone = string.lower( zone )
			if not ValidName( zone ) then
				Problem( mode .. " '" .. zone .. "' isn't a fastfile name (a-z, 0-9 and _, no .ff)" )
			elseif RESERVED_ZONES[zone] then
				Problem( zone .. " is your mod's own zone, BO3 loads it already" )
			end
		elseif zone ~= nil then
			Problem( mode .. " must be a fastfile name in quotes, or false" )
		end
	end
	if not anyMode then
		Problem( "no stock, override or extra fastfile" )
	end
	local maps = AsList( rule.maps )
	if #maps == 0 then
		Problem( "no maps" )
	end
	for _, map in ipairs( maps ) do
		local name = type( map ) == "string" and string.lower( map ) or nil
		if name ~= "*" and not ValidName( name ) then
			Problem( "'" .. tostring( map ) .. "' isn't a map's zone name" )
		end
	end
	if rule.dvar ~= nil and type( rule.dvar ) ~= "string" then
		Problem( "dvar must be a dvar's name in quotes" )
	end
	for _, item in ipairs( AsList( rule.workshop ) ) do
		if type( item ) ~= "string" or not string.match( item, "^%d+$" ) then
			Problem( "workshop IDs must be digits in quotes (\"2910206016\"): BO3's Lua numbers are too small for them" )
		end
	end
	return ok
end

-- Whether a rule's conditions are true. lobbyMap() reads the lobby's map when a rule needs it.
local function RuleApplies( rule, lobbyMap )
	if rule.dvar ~= nil then
		local values = rule.value == nil and { 1 } or AsList( rule.value )
		local matched = false
		for _, value in ipairs( values ) do
			matched = matched or DvarIs( rule.dvar, value )
		end
		if not matched then
			return false
		end
	end
	if rule.workshop ~= nil then
		local map = lobbyMap()
		local matched = false
		for _, item in ipairs( AsList( rule.workshop ) ) do
			matched = matched or item == map
		end
		if not matched then
			return false
		end
	end
	return true
end

-- The table for the DLL ("map=mode:zone ..."), and a list of the problems found in the rules. A rule with
-- a problem is left out; the others still count.
function FFLoader.BuildTable()
	local problems = {}
	local rules = FFLoader.Rules
	if type( rules ) ~= "table" then
		return "", { "FFLoader.Rules isn't a table" }
	end
	local lobbyMapValue = nil
	local function LobbyMap()
		lobbyMapValue = lobbyMapValue or FFLoader.LobbyMap()
		return lobbyMapValue
	end
	-- chosen[map][mode]: the first applying rule's zone, "-" for false
	local chosen, order = {}, {}
	for index, rule in ipairs( rules ) do
		if CheckRule( rule, "rule " .. index, problems ) and RuleApplies( rule, LobbyMap ) then
			for _, map in ipairs( AsList( rule.maps ) ) do
				map = string.lower( map )
				if not chosen[map] then
					chosen[map] = {}
					table.insert( order, map )
				end
				for _, mode in ipairs( MODES ) do
					local zone = rule[mode]
					if zone ~= nil and chosen[map][mode] == nil then
						chosen[map][mode] = zone == false and "-" or string.lower( zone )
					end
				end
			end
		end
	end
	local entries = {}
	for _, map in ipairs( order ) do
		for _, mode in ipairs( MODES ) do
			local zone = chosen[map][mode]
			if zone == map then
				table.insert( problems, map .. " can't load itself" )
			elseif zone ~= nil then
				table.insert( entries, map .. "=" .. mode .. ":" .. zone )
			end
		end
	end
	return table.concat( entries, " " ), problems
end

-- Where the DLL can be: a local mod's zone folder, or the Workshop item's folder, which has the zone
-- folder's files at its top level
local function DllPaths()
	if not Engine or type( Engine.UsingModsUgcName ) ~= "function" then
		return nil
	end
	local okName, mod = pcall( Engine.UsingModsUgcName )
	if not okName or type( mod ) ~= "string" or not string.match( mod, "^[%w_%-]+$" ) then
		return nil
	end
	local folder = ( string.match( mod, "^%d+$" ) and "../../workshop/content/311210/" or "./mods/" ) .. mod
	return { folder .. "/zone/" .. FFLoader.DLL_NAME, folder .. "/" .. FFLoader.DLL_NAME }
end

-- One of the DLL's functions, or false. Looked up once per Lua session: the DLL can't appear while BO3 runs.
local function DllFunction( name )
	FFLoader.functions = FFLoader.functions or {}
	if FFLoader.functions[name] ~= nil then
		return FFLoader.functions[name]
	end
	FFLoader.functions[name] = false
	local paths = DllPaths()
	local okPackage, package = pcall( require, "package" )
	if not paths or not okPackage or type( package ) ~= "table" or type( package.loadlib ) ~= "function" then
		return false
	end
	for _, path in ipairs( paths ) do
		local loaded, result = pcall( package.loadlib, path, name )
		if loaded and type( result ) == "function" then
			FFLoader.functions[name] = result
			return result
		end
	end
	return false
end

-- Hands the DLL the current table, if it changed, and logs problems in the rules. reason ("load",
-- "attach", "timer" or "launch") goes to the log at launch. True if the DLL has the current table.
function FFLoader.Update( reason )
	local text, problems = FFLoader.BuildTable()
	local setMaps = DllFunction( "FFLoader_SetMaps" )
	if not setMaps then
		return false
	end
	if text ~= FFLoader.sentText then
		local ok, count = pcall( setMaps, text )
		if ok and type( count ) == "number" then
			FFLoader.sentText = text
		end
	end
	local note = DllFunction( "FFLoader_Note" )
	if note then
		local problemText = table.concat( problems, "; " )
		if FFLoader.configError then
			problemText = "ui/ffloader_config.lua failed: " .. FFLoader.configError .. ( problemText ~= "" and ( "; " .. problemText ) or "" )
		end
		if problemText ~= ( FFLoader.notedProblems or "" ) then
			FFLoader.notedProblems = problemText
			if problemText ~= "" then
				pcall( note, "CONFIG PROBLEMS: " .. problemText )
			end
		end
		if reason == "launch" then
			local lobbyMap = FFLoader.LobbyMap()
			pcall( note, "launch, lobby map " .. ( lobbyMap ~= "" and lobbyMap or "unknown" ) )
		end
	end
	return FFLoader.sentText == text
end

-- Whether the DLL runs and has accepted a table from this Lua session
function FFLoader.IsActive()
	return FFLoader.sentText ~= nil
end

-- Updates the table the moment a match starts (a Solo start or the lobby's countdown)
local function HookLaunch()
	local base = CoD.LobbyBase
	if base and type( base.LaunchGame ) == "function" and base.LaunchGame ~= FFLoader.launchGameWrapper then
		local launchGame = base.LaunchGame
		FFLoader.launchGameWrapper = function ( ... )
			pcall( FFLoader.Update, "launch" )
			return launchGame( ... )
		end
		base.LaunchGame = FFLoader.launchGameWrapper
	end
	if type( StartGame ) == "function" and StartGame ~= FFLoader.startGameWrapper then
		local startGame = StartGame
		FFLoader.startGameWrapper = function ( ... )
			pcall( FFLoader.Update, "launch" )
			return startGame( ... )
		end
		StartGame = FFLoader.startGameWrapper
	end
end

-- Keeps the table current while menu (the lobby) is open, and once more at launch. Needed when rules
-- have conditions (a dvar, or the lobby's map): every player's game, co-op guests included, updates its
-- own table this way.
function FFLoader.Attach( menu )
	pcall( FFLoader.Update, "attach" )
	pcall( HookLaunch )
	if menu and type( menu.addElement ) == "function" and LUI and LUI.UITimer and LUI.UITimer.newElementTimer then
		pcall( function ()
			menu:addElement( LUI.UITimer.newElementTimer( REFRESH_MS, false, function ()
				pcall( FFLoader.Update, "timer" )
			end ) )
		end )
	end
end

pcall( FFLoader.Update, "load" )
pcall( HookLaunch )
