// Tests ffloader's table parsing, load-request rewriting, zone path routing and priorities without BO3.
// It includes the DLL's source, so it can call its internals, and stands in for the engine: a fake
// active-mod record, temporary "zone folders" and stub engine functions. Nothing is hooked.
// Run with tests/run_tests.sh.

#include "../src/ffloader.cpp"

#include <cstdlib>
#include <string>

namespace {

int g_failures = 0;

void check( bool condition, const char* what )
{
	std::printf( "%s %s\n", condition ? "ok  " : "FAIL", what );
	if ( !condition )
	{
		++g_failures;
	}
}

constexpr unsigned kStockMode = 0;
constexpr unsigned kOverrideMode = 1;
constexpr unsigned kExtraMode = 2;

// The fake engine: the active mod's publisher ID lives in this buffer, and g_base is set so that
// g_base + kActiveModRva + kPublisherIdOffset points at it
char g_fakeActiveMod[kPublisherIdSize];
void setActiveMod( const char* name )
{
	std::memset( g_fakeActiveMod, 0, sizeof( g_fakeActiveMod ) );
	std::strncpy( g_fakeActiveMod, name, sizeof( g_fakeActiveMod ) - 1 );
	g_base = reinterpret_cast<std::uintptr_t>( g_fakeActiveMod ) - kActiveModRva - kPublisherIdOffset;
}

int g_priorityFlags = -1;
int g_priorityResult = 1234;
int stubZonePriority( int flags )
{
	g_priorityFlags = flags;
	return g_priorityResult;
}

int g_stubCalls = 0;
int stubZonePath( const char*, const char*, int, char* out, int, const char* )
{
	++g_stubCalls;
	std::strcpy( out, "stock" );
	return 5;
}

Entry g_scratch[kMaxEntries];
char g_error[256];

bool parse( const char* text, unsigned& count )
{
	return parseTable( text, std::strlen( text ), g_scratch, count, g_error, sizeof( g_error ) );
}

bool setTable( const char* text )
{
	unsigned count = 0;
	if ( !parse( text, count ) )
	{
		return false;
	}
	std::memcpy( g_table, g_scratch, count * sizeof( Entry ) );
	g_tableCount = count;
	return true;
}

ZoneInfo zone( const char* name, int alloc, int free )
{
	return ZoneInfo{ name, alloc, free, 0, 0, nullptr, 0 };
}

void createFile( const wchar_t* folder, const char* name )
{
	wchar_t path[MAX_PATH];
	_snwprintf( path, MAX_PATH, L"%ls%hs", folder, name );
	CloseHandle( CreateFileW( path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr ) );
}

void deleteFile( const wchar_t* folder, const char* name )
{
	wchar_t path[MAX_PATH];
	_snwprintf( path, MAX_PATH, L"%ls%hs", folder, name );
	DeleteFileW( path );
}

// The classes loading a zone unloads, as DB_LoadXAssets builds them: in the highest class group the
// zone has bits in, from its lowest bit there up
unsigned loadMask( unsigned flags )
{
	static constexpr unsigned kGroups[] = { 0x3fe0000u, 0x1f000u, 0xfffu };
	for ( const unsigned group : kGroups )
	{
		const unsigned bits = flags & group;
		if ( bits )
		{
			return ~( ( bits & ( 0u - bits ) ) - 1u ) & group;
		}
	}
	return 0;
}

bool named( const ZoneInfo& info, const char* name )
{
	return info.name && std::strcmp( info.name, name ) == 0;
}

bool inStaticStorage( const ZoneInfo* request, unsigned count )
{
	return request >= &g_requests[0][0] && request + count <= &g_requests[0][0] + kSlots * ( kMaxZones + kModeCount );
}

// Runs a request through addMatchZones; gives the request BO3 would get
ZoneInfo* run( ZoneInfo* zones, unsigned count, unsigned& resultCount )
{
	ZoneInfo* result = zones;
	resultCount = count;
	addMatchZones( zones, count, result, resultCount );
	return result;
}

void untouched( ZoneInfo* zones, unsigned count, const char* what )
{
	unsigned resultCount = 0;
	ZoneInfo* result = run( zones, count, resultCount );
	check( result == zones && resultCount == count, what );
}

} // namespace

int main()
{
	// A temporary mod folder (<temp>/ffloader_test/zone) and game zone folder (<temp>/ffloader_test/game_zone)
	wchar_t temp[MAX_PATH];
	GetTempPathW( MAX_PATH, temp );
	wchar_t folder[MAX_PATH];
	_snwprintf( folder, MAX_PATH, L"%lsffloader_test\\", temp );
	CreateDirectoryW( folder, nullptr );
	_snwprintf( g_folderW, MAX_PATH, L"%lszone\\", folder );
	CreateDirectoryW( g_folderW, nullptr );
	WideCharToMultiByte( CP_ACP, 0, g_folderW, -1, g_folderA, sizeof( g_folderA ), nullptr, nullptr );
	_snwprintf( g_gameZoneW, MAX_PATH, L"%lsgame_zone\\", folder );
	CreateDirectoryW( g_gameZoneW, nullptr );
	std::strcpy( g_owner, "MyMod" );
	g_originalZonePath = &stubZonePath;
	g_originalZonePriority = &stubZonePriority;

	const char* modFiles[] = { "my_weapons.ff", "en_my_weapons.ff", "my_sounds.ff", "en_my_sounds.ff", "no_localized.ff",
		"cd.ff", "en_cd.ff", "ab_cd.ff", "en_ab_cd.ff" };
	for ( const char* file : modFiles )
	{
		createFile( g_folderW, file );
	}
	const char* gameFiles[] = { "zm_levelcommon.ff", "en_zm_levelcommon.ff", "stock_no_localized.ff" };
	for ( const char* file : gameFiles )
	{
		createFile( g_gameZoneW, file );
	}

	// --- Table parsing ---
	unsigned count = 99;
	check( parse( "", count ) && count == 0, "an empty table parses to no entries" );
	check( parse( "zm_prototype=extra:my_weapons  *=override:my_sounds\tzm_factory=stock:zm_levelcommon\n", count ) && count == 3 &&
			std::strcmp( g_scratch[0].map, "zm_prototype" ) == 0 && g_scratch[0].mode == kExtraMode &&
			std::strcmp( g_scratch[0].zone, "my_weapons" ) == 0 && std::strcmp( g_scratch[1].map, "*" ) == 0 &&
			g_scratch[1].mode == kOverrideMode && g_scratch[2].mode == kStockMode && std::strcmp( g_scratch[2].zone, "zm_levelcommon" ) == 0,
		"three entries parse, with any whitespace between them" );
	check( parse( "zm_x=extra:a zm_x=override:b zm_x=stock:c", count ) && count == 3, "one entry of each mode for a map" );
	check( parse( "zm_x=extra:- *=extra:a", count ) && count == 2 && std::strcmp( g_scratch[0].zone, "-" ) == 0, "- (none) is a zone" );
	const char* bad[] = { "zm_prototype", "zm_prototype=my_weapons", "zm_prototype=extras:my_weapons", "zm_prototype=extra:",
		"zm_prototype=:my_weapons", "ZM_X=extra:a", "zm_x=extra:A", "zm_x=extra:a/../b", "=extra:a", "zm_x=extra:core_mod",
		"zm_x=override:zm_mod", "zm_x=extra:mp_mod", "zm_x=extra:cp_mod", "zm_x=extra:zm_x", "zm_x=extra:a zm_x=extra:b",
		"*=extra:a *=extra:b", "**=extra:a", "zm_x=extra:*", "zm_x=extra:a=b", "zm_x=extra:a:b", "zm_x=extra:--" };
	for ( const char* text : bad )
	{
		char what[160];
		std::snprintf( what, sizeof( what ), "refuses \"%s\"", text );
		g_error[0] = '\0';
		check( !parse( text, count ) && g_error[0], what );
	}
	parse( "zm_x=extra:a zm_x=extra:b", count );
	check( std::strstr( g_error, "#include" ) != nullptr, "a second zone in one mode says to #include it instead" );
	std::string many;
	for ( unsigned index = 0; index < kMaxEntries; ++index )
	{
		many += "m" + std::to_string( index ) + "=extra:z ";
	}
	check( parse( many.c_str(), count ) && count == kMaxEntries, "the most entries parse" );
	many += "one_more=extra:z";
	check( !parse( many.c_str(), count ), "one more is refused" );

	// --- One extra fastfile ---
	check( setTable( "zm_prototype=extra:my_weapons zm_sumpf=extra:not_there zm_asylum=extra:no_localized" ), "table set" );
	setActiveMod( "mymod" );
	check( ownerActive(), "the owner check ignores case" );

	// Nacht's map request: [free 0x400000] [zm_prototype 0x800]
	ZoneInfo nacht[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_prototype", 0x800, 0 ) };
	unsigned requestCount = 0;
	ZoneInfo* request = run( nacht, 2, requestCount );
	check( request != nacht && requestCount == 3, "Nacht's request gets one more zone" );
	check( request[0].name == nullptr && request[0].freeFlags == 0x400000, "the free entry stays first" );
	check( named( request[1], "my_weapons" ) && request[1].allocFlags == 0x10040 && request[1].freeFlags == 0,
		"the extra zone comes just before the map, in classes 0x10040" );
	check( request[2].name == nacht[1].name && request[2].allocFlags == 0x800, "the map zone follows, unchanged" );
	check( request[1].name >= &g_addedNames[0][0][0] && request[1].name < &g_addedNames[0][0][0] + sizeof( g_addedNames ),
		"the added zone's name is in static storage" );
	check( inStaticStorage( request, requestCount ), "the request is in static storage" );
	check( std::strcmp( nacht[1].name, "zm_prototype" ) == 0 && nacht[0].name == nullptr, "the engine's own request is never changed" );

	// Its classes: found in the mod's folder, unloads only FFloader's own zones, freed with the match
	check( ( 0x10040 & 0x140 ) != 0 && ( 0x10040 & 0x3000c00 ) == 0, "an extra zone is looked up in the mod's folder" );
	check( loadMask( 0x10040 ) == 0x10000, "loading an extra zone only unloads an older extra zone (mask 0x10000)" );

	// Requests that must stay as they are
	ZoneInfo sumpf[] = { zone( "zm_sumpf", 0x800, 0 ) };
	untouched( sumpf, 1, "a fastfile that isn't in the mod's zone folder isn't added" );
	ZoneInfo asylum[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_asylum", 0x800, 0 ) };
	untouched( asylum, 2, "a fastfile without a localized zone isn't added (BO3 would stop the load)" );
	ZoneInfo factory[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_factory", 0x800, 0 ) };
	untouched( factory, 2, "a map without entries is untouched" );
	ZoneInfo frontend[] = { zone( "core_specialists", 0x400000, 0 ), zone( "core_frontend", 0x800000, 0 ) };
	untouched( frontend, 2, "the menu's load is untouched" );
	ZoneInfo release[] = { zone( nullptr, 0, 0x2008a00 ) };
	untouched( release, 1, "a release-only request is untouched" );
	ZoneInfo already[] = { zone( "my_weapons", 0x800, 0 ), zone( "zm_prototype", 0x800, 0 ) };
	untouched( already, 2, "a request that already has the zone is untouched" );
	untouched( nullptr, 0, "an empty request is untouched" );
	setActiveMod( "some_other_mod" );
	untouched( nacht, 2, "nothing is added while another mod is loaded" );
	setActiveMod( "" );
	untouched( nacht, 2, "nothing is added with no mod loaded" );
	setActiveMod( "mymod" );

	// A Workshop map's request, with BO3's own zm_levelcommon in it
	check( setTable( "zm_giant=extra:my_weapons" ), "a Workshop map's entry" );
	ZoneInfo giant[] = { zone( "zm_levelcommon", 0x200, 0 ), zone( nullptr, 0, 0x400000 ), zone( "zm_giant", 0x800, 0 ) };
	request = run( giant, 3, requestCount );
	check( requestCount == 4 && named( request[0], "zm_levelcommon" ) && request[1].name == nullptr && named( request[2], "my_weapons" ) &&
			named( request[3], "zm_giant" ),
		"Der Riese: the extra zone goes just before zm_giant" );

	// --- Path routing ---
	check( setTable( "zm_prototype=extra:my_weapons" ), "Nacht again" );
	run( nacht, 2, requestCount );
	char out[256] = "";
	char expected[600];
	g_stubCalls = 0;
	std::snprintf( expected, sizeof( expected ), "%smy_weapons.ff", g_folderA );
	check( onZonePath( "my_weapons", ".ff", sizeof( out ), out, 1, nullptr ) == static_cast<int>( std::strlen( expected ) ) &&
			std::strcmp( out, expected ) == 0 && g_stubCalls == 0,
		"the added zone's .ff lookup goes to the mod's zone folder" );
	check( onZonePath( "my_weapons", ".xpak", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 1, "other extensions use the stock lookup" );
	check( onZonePath( "my_weapons", ".ff", sizeof( out ), out, 2, nullptr ) == 5 && g_stubCalls == 2, "lookup type 2 uses the stock lookup" );
	check( onZonePath( "zm_prototype", ".ff", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 3, "other zones use the stock lookup" );
	check( onZonePath( "my_weapons", ".ff", 10, out, 1, nullptr ) == 5 && g_stubCalls == 4, "a path that doesn't fit falls back to the stock lookup" );
	check( onZonePath( nullptr, ".ff", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 5, "no name goes to the stock lookup" );
	std::snprintf( expected, sizeof( expected ), "%sen_my_weapons.ff", g_folderA );
	check( onZonePath( "en_my_weapons", ".ff", sizeof( out ), out, 1, nullptr ) == static_cast<int>( std::strlen( expected ) ) &&
			std::strcmp( out, expected ) == 0 && g_stubCalls == 5,
		"its English localized zone goes to the mod's zone folder" );
	std::strcpy( out, "" );
	check( onZonePath( "fr_my_weapons", ".ff", sizeof( out ), out, 1, nullptr ) == static_cast<int>( std::strlen( expected ) ) &&
			std::strcmp( out, expected ) == 0 && g_stubCalls == 5,
		"a language without its own file gets the English localized zone" );
	check( onZonePath( "en_my_sounds", ".ff", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 6,
		"a localized zone of a zone that wasn't added is BO3's" );
	check( onZonePath( "e_my_weapons", ".ff", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 7, "a one-letter prefix isn't a language" );
	check( onZonePath( "snd/all/my_weapons.all", ".sabl", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 8,
		"its sound bank's lookup is BO3's own" );

	// An exact name wins over a localized reading of it: with cd and ab_cd both added, ab_cd is ab_cd
	check( setTable( "zm_x=override:cd zm_x=extra:ab_cd" ), "cd and ab_cd" );
	ZoneInfo mapX[] = { zone( "zm_x", 0x800, 0 ) };
	request = run( mapX, 1, requestCount );
	check( requestCount == 3 && named( request[0], "cd" ) && named( request[1], "ab_cd" ), "both are added" );
	std::snprintf( expected, sizeof( expected ), "%sab_cd.ff", g_folderA );
	check( onZonePath( "ab_cd", ".ff", sizeof( out ), out, 1, nullptr ) > 0 && std::strcmp( out, expected ) == 0, "ab_cd's lookup gets ab_cd.ff" );
	std::snprintf( expected, sizeof( expected ), "%sen_cd.ff", g_folderA );
	check( onZonePath( "en_cd", ".ff", sizeof( out ), out, 1, nullptr ) > 0 && std::strcmp( out, expected ) == 0, "en_cd's lookup gets en_cd.ff" );

	// --- Priority ---
	auto priorityFlags = [&]( int flags ) {
		g_priorityFlags = -1;
		return onZonePriority( flags ) == 1234 ? g_priorityFlags : -2;
	};
	check( priorityFlags( 0x10040 ) == 0x8000, "an extra zone gets class 0x8000's priority" );
	check( priorityFlags( 0x10040 | 0x8000000 ) == ( 0x8000 | 0x8000000 ), "its localized zone too, keeping the localized bit" );
	check( priorityFlags( 0x10040 | 0x10000000 ) == ( 0x8000 | 0x10000000 ), "the patch bit is kept" );
	check( priorityFlags( 0x8040 ) == 0x40 && priorityFlags( 0x8040 | 0x8000000 ) == ( 0x40 | 0x8000000 ),
		"an override zone gets core_mod's priority" );
	g_priorityFlags = -1;
	check( onZonePriority( 0x4200 ) == 1232 && g_priorityFlags == 0x80, "a stock zone ranks 2 below zm_common's class" );
	g_priorityFlags = -1;
	check( onZonePriority( 0x4200 | 0x8000000 ) == 1232 && g_priorityFlags == ( 0x80 | 0x8000000 ), "its localized zone too" );
	g_priorityResult = 2;
	check( onZonePriority( 0x4200 ) == 2, "a stock zone's priority never drops to 0 (a silent bank)" );
	g_priorityResult = 1234;
	check( priorityFlags( 0x40 ) == 0x40 && priorityFlags( 0x80 ) == 0x80 && priorityFlags( 0x200 ) == 0x200 && priorityFlags( 0x800 ) == 0x800 &&
			priorityFlags( 0x4000 ) == 0x4000 && priorityFlags( 0x8000 ) == 0x8000 && priorityFlags( 0x10000 ) == 0x10000 &&
			priorityFlags( 0x10040 | 0x800 ) == ( 0x10040 | 0x800 ),
		"every other zone's classes go to BO3 unchanged" );

	// --- Slots rotate: after four more map loads, the first slot is reused ---
	check( setTable( "zm_prototype=extra:my_weapons" ), "Nacht for the slots" );
	ZoneInfo* first = nullptr;
	for ( unsigned load = 0; load < kSlots + 1; ++load )
	{
		ZoneInfo* result = run( nacht, 2, requestCount );
		if ( load == 0 )
		{
			first = result;
		}
		else if ( load < kSlots )
		{
			check( result != first, "a newer map load doesn't reuse a recent slot" );
		}
		else
		{
			check( result == first, "the slot is reused four map loads later" );
		}
	}

	// --- "*" and "-" ---
	check( setTable( "*=override:my_sounds zm_prototype=extra:my_weapons zm_castle=override:-" ), "a table with * and -" );
	request = run( factory, 2, requestCount );
	check( requestCount == 3 && named( request[1], "my_sounds" ) && request[1].allocFlags == 0x8040 && named( request[2], "zm_factory" ),
		"a map without its own entry gets the * override zone, in classes 0x8040" );
	request = run( nacht, 2, requestCount );
	check( requestCount == 4 && request[0].name == nullptr && named( request[1], "my_sounds" ) && named( request[2], "my_weapons" ) &&
			named( request[3], "zm_prototype" ),
		"Nacht gets the * override zone and its own extra zone: override first" );
	ZoneInfo castle[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_castle", 0x800, 0 ) };
	untouched( castle, 2, "- keeps the * zone off a map" );
	ZoneInfo custom[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_mycustom", 0x800, 0 ) };
	request = run( custom, 2, requestCount );
	check( requestCount == 3 && named( request[1], "my_sounds" ), "a custom map gets the * zone too" );
	untouched( frontend, 2, "the menu's load is still untouched" );
	untouched( release, 1, "a release-only request is still untouched" );
	check( setTable( "*=extra:my_sounds zm_prototype=extra:my_weapons" ), "* and a map's own entry in the same mode" );
	request = run( nacht, 2, requestCount );
	check( requestCount == 3 && named( request[1], "my_weapons" ), "a map's own entry beats *" );
	request = run( factory, 2, requestCount );
	check( requestCount == 3 && named( request[1], "my_sounds" ) && request[1].allocFlags == 0x10040, "other maps get the * entry" );

	// --- Stock fastfiles, from the game's own zone folder ---
	check( setTable( "zm_factory=stock:zm_levelcommon zm_tomb=stock:stock_no_localized zm_moon=stock:not_there" ), "stock entries" );
	request = run( factory, 2, requestCount );
	check( requestCount == 3 && request[0].name == nullptr && named( request[1], "zm_levelcommon" ) && request[1].allocFlags == 0x4200 &&
			request[1].freeFlags == 0 && named( request[2], "zm_factory" ),
		"The Giant gets zm_levelcommon just before the map, in classes 0x4200" );
	check( ( 0x4200 & 0x140 ) == 0 && ( 0x4200 & 0x3000c00 ) == 0, "BO3 opens a stock zone straight from the game's zone folder" );
	ZoneInfo tomb[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_tomb", 0x800, 0 ) };
	untouched( tomb, 2, "a stock zone without a localized zone isn't added" );
	ZoneInfo moon[] = { zone( nullptr, 0, 0x400000 ), zone( "zm_moon", 0x800, 0 ) };
	untouched( moon, 2, "a stock zone that isn't in the game's zone folder isn't added" );
	ZoneInfo hasLevelCommon[] = { zone( "zm_levelcommon", 0x200, 0 ), zone( nullptr, 0, 0x400000 ), zone( "zm_factory", 0x800, 0 ) };
	untouched( hasLevelCommon, 3, "a request that already has the stock zone doesn't get a second one" );
	const wchar_t savedGameZone = g_gameZoneW[0];
	g_gameZoneW[0] = L'\0';
	untouched( factory, 2, "with the game's zone folder unknown, a stock zone isn't added" );
	g_gameZoneW[0] = savedGameZone;
	g_stubCalls = 0;
	run( factory, 2, requestCount );
	check( onZonePath( "zm_levelcommon", ".ff", sizeof( out ), out, 1, nullptr ) == 5 &&
			onZonePath( "en_zm_levelcommon", ".ff", sizeof( out ), out, 1, nullptr ) == 5 && g_stubCalls == 2,
		"a stock zone's lookups are never routed to the mod's folder" );

	// --- All three modes on one map ---
	check( setTable( "zm_factory=extra:my_weapons zm_factory=stock:zm_levelcommon zm_factory=override:my_sounds" ), "one of each" );
	request = run( factory, 2, requestCount );
	check( requestCount == 5 && request[0].name == nullptr && named( request[1], "zm_levelcommon" ) && request[1].allocFlags == 0x4200 &&
			named( request[2], "my_sounds" ) && request[2].allocFlags == 0x8040 && named( request[3], "my_weapons" ) &&
			request[3].allocFlags == 0x10040 && named( request[4], "zm_factory" ) && request[4].allocFlags == 0x800,
		"stock, override and extra, in that order, just before the map" );
	check( inStaticStorage( request, requestCount ), "three added zones fit the static storage" );

	// Masks: each mode unloads only itself and the modes after it, never a mod, common, map or menu zone
	check( loadMask( 0x4200 ) == 0x1c000 && loadMask( 0x8040 ) == 0x18000 && loadMask( 0x10040 ) == 0x10000, "the three masks" );
	check( ( loadMask( 0x8040 ) & 0x4200 ) == 0 && ( loadMask( 0x10040 ) & ( 0x4200 | 0x8040 ) ) == 0,
		"a later zone can't unload an earlier one" );
	for ( const Mode& mode : kModes )
	{
		char what[128];
		std::snprintf( what, sizeof( what ), "loading a %s zone unloads no core_mod, zm_common, zm_mod, map or menu zone", mode.name );
		check( ( loadMask( mode.allocFlags ) & ( 0x40 | 0x80 | 0x100 | 0x200 | 0x800 | 0x400000 | 0x800000 ) ) == 0, what );
		std::snprintf( what, sizeof( what ), "returning to the menu and a mod reload free a %s zone; other frees don't", mode.name );
		check( ( widenedFree( 0x2008a00 ) & mode.allocFlags ) && ( widenedFree( 0x140 ) & mode.allocFlags ) &&
				!( widenedFree( 0x400000 ) & mode.allocFlags ) && !( widenedFree( 0x800000 ) & mode.allocFlags ) &&
				!( widenedFree( 0x800 ) & mode.allocFlags ),
			what );
	}
	check( widenedFree( 0x2008a00 ) == 0x2018e00, "the return-to-menu free 0x2008a00 widens to 0x2018e00" );
	check( widenedFree( 0x140 ) == 0xfc0, "a mod reload's free 0x140 widens to 0xfc0" );
	check( ( loadMask( 0x200 ) & 0x4200 ) != 0, "a Workshop map's own zm_levelcommon (class 0x200) unloads a stock zone" );

	// Freeing, as logged
	check( g_loaded[kStockMode][0] && g_loaded[kOverrideMode][0] && g_loaded[kExtraMode][0], "all three were added" );
	ZoneInfo menuFree[] = { zone( nullptr, 0, 0x800000 ) };
	ZoneInfo mapFree[] = { zone( nullptr, 0, 0x400000 ) };
	noteZonesFreed( menuFree, 1 );
	noteZonesFreed( mapFree, 1 );
	check( g_loaded[kStockMode][0] && g_loaded[kOverrideMode][0] && g_loaded[kExtraMode][0],
		"the menu's and the map request's frees aren't logged as freeing them" );
	ZoneInfo matchEnd[] = { zone( nullptr, 0, 0x2008a00 ) };
	noteZonesFreed( matchEnd, 1 );
	check( !g_loaded[kStockMode][0] && !g_loaded[kOverrideMode][0] && !g_loaded[kExtraMode][0], "returning to the menu is logged as freeing all three" );
	run( factory, 2, requestCount );
	ZoneInfo modReload[] = { zone( nullptr, 0, 0x140 ) };
	noteZonesFreed( modReload, 1 );
	check( !g_loaded[kStockMode][0] && !g_loaded[kOverrideMode][0] && !g_loaded[kExtraMode][0], "a mod reload is logged as freeing all three" );

	// --- An empty table adds nothing ---
	check( setTable( "" ), "the table clears" );
	untouched( nacht, 2, "with an empty table Nacht is untouched" );
	untouched( factory, 2, "with an empty table The Giant is untouched" );

	for ( const char* file : modFiles )
	{
		deleteFile( g_folderW, file );
	}
	for ( const char* file : gameFiles )
	{
		deleteFile( g_gameZoneW, file );
	}
	deleteFile( g_folderW, "ffloader.log" );
	RemoveDirectoryW( g_gameZoneW );
	RemoveDirectoryW( g_folderW );
	RemoveDirectoryW( folder );
	std::printf( "%d failure(s)\n", g_failures );
	return g_failures ? 1 : 0;
}
