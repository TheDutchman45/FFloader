// FFloader: loads extra fastfiles together with the map that uses them.
//
// BO3 loads a mod's core_mod at the menu and its zm_mod with every map, and nothing else. FFloader adds
// more: the mod's Lua (ui/ffloader.lua) tells this DLL which extra fastfiles each map needs, and when
// BO3 loads one of those maps, the DLL adds them to that same load request. BO3 then loads them with
// the map and frees them when the match ends, so their assets are never in memory at the menu (where
// BO3's weapon limit is lowest) or on maps that don't use them.
//
// Three modes (kModes), added in this order, just before the map's own zone:
// - stock:    a fastfile from the game's own zone folder (Treyarch's zm_levelcommon, say). zm_common,
//             the map and core_mod keep their copy of any asset it shares with them.
// - override: a fastfile from the mod's zone folder whose copy of an asset beats the map's (it ranks
//             like core_mod).
// - extra:    a fastfile from the mod's zone folder; the map's copy of an asset beats it.
// At most one of each per map: each mode has its own memory class. FFloader/README.md explains how
// the memory classes and priorities below were chosen.
//
// It hooks three engine functions: DB_LoadXAssets (to add the zones), the mod zone path lookup (to
// point the added zones at the mod's folder) and the zone priority function (so the added zones' sound
// banks play). Nothing is hooked on any other BlackOps3.exe build, and nothing is added unless the mod
// this DLL came with is the one that's loaded.

#include <windows.h>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "MinHook.h"

namespace {

constexpr int kVersion = 1;

// The supported BlackOps3.exe (Steam build 24784313)
constexpr DWORD kCheckSum = 0x6531394;
constexpr DWORD kSizeOfImage = 0x1d75bc00;

// DB_LoadXAssets( zones, count, sync, suppress ), and its first bytes
constexpr std::uintptr_t kLoadAssetsRva = 0x14236c0;
constexpr unsigned char kLoadAssetsPrologue[] = { 0x4c, 0x8b, 0xdc, 0x56, 0x48, 0x81, 0xec, 0x60, 0x0d, 0x00, 0x00 };
// The zone file path lookup: ( name, extension, capacity, out, type, publisher ) -> path length
constexpr std::uintptr_t kZonePathRva = 0x20c9020;
constexpr unsigned char kZonePathPrologue[] = { 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x7c, 0x24, 0x18 };
// A zone's FastFilePriority, from its classes ( flags ) -> priority. Only exact classes have one (core_mod
// 0x40: 1408, zm_mod 0x100: 1410, zm_common 0x80: 1014, a stock map 0x800: 1018, 0x8000: 1016, ...),
// plus 1 for a zone that isn't localized and 100 for a patch zone (flag bits 27 and 28); anything else
// gets 0. BO3 uses it to pick which zone's copy of a duplicate asset wins (RVA 0x1423d20) and as the
// zone's sound bank priority (RVA 0x1426210). A bank with priority 0 loads, but its sounds don't play.
constexpr std::uintptr_t kZonePriorityRva = 0x1421e90;
constexpr unsigned char kZonePriorityPrologue[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 };
constexpr int kClassMask = 0x7ffffff;
// The loaded mod's Workshop record. Its publisher ID (after the 100-byte title and the 32-byte
// internal name) is the mod's folder name, or its Workshop ID for a Workshop copy.
constexpr std::uintptr_t kActiveModRva = 0x1670dd20;
constexpr std::uintptr_t kPublisherIdOffset = 100 + 32;
constexpr std::size_t kPublisherIdSize = 32;

// A map's own zone in a load request: named, allocated in the map class, freeing nothing
constexpr int kMapAllocFlags = 0x800;

// How an added zone is loaded.
//
// Where BO3 looks for the file follows from the zone's classes (the zone open at RVA 0x1425030): with
// 0x40 or 0x100 (core_mod's and zm_mod's classes) it asks the mod's zone path lookup, which this DLL
// hooks; with a bit of 0x3000c00 it asks the Workshop map lookup; otherwise it opens
// <game>/zone/<name>.ff directly.
//
// What loading it unloads: before loading a request, BO3 unloads every loaded zone whose classes
// intersect a mask built from each new zone's classes: in the highest of three groups (0xfff, 0x1f000,
// 0x3fe0000) the zone has bits in, from its lowest bit there up (DB_LoadXAssets, RVA 0x1423850). The
// modes use bits 0x4000, 0x8000 and 0x10000 of the middle group, which no zone in a logged Zombies match
// used, in that order: each one's mask covers only itself and the modes after it, and they're added in
// that order, so a later one can't unload an earlier one even if BO3 unloaded zone by zone.
//
// What frees it: returning to the menu frees 0x2008a00, which BO3 widens to 0x2018e00, and a mod reload
// frees 0x140, widened to 0xfc0. Each mode has a bit of one of them. The map request's own free
// (0x400000), the menu's (0x800000) and a map change's (0x800) don't touch them.
struct Mode {
	const char* name;
	int allocFlags;
	// The class whose priority the zone gets, less priorityBelow (never down to 0)
	int priorityClass;
	int priorityBelow;
	// In the mod's zone folder (routed by the path hook), or the game's own
	bool fromMod;
};
constexpr unsigned kModeCount = 3;
constexpr Mode kModes[kModeCount] = {
	// 0x200 is the class BO3 itself loads zm_levelcommon in for a Workshop map. Neither a mod class nor a
	// Workshop class, so BO3 opens <game>/zone/<name>.ff directly, with its localized zone, xpak and
	// sound banks. Mask 0x1c000. Priority: zm_common's less 2 (1013, or 1012 localized), so zm_common
	// (1014), the map (1018) and core_mod (1408) keep their copies, and only what they lack is used.
	{ "stock", 0x4200, 0x80, 2, false },
	// 0x40 so BO3 asks the mod's lookup. Mask 0x18000. Priority: core_mod's (1408, 1409 when not
	// localized), above a stock map (1018) and a Workshop map (1406), so the mod's copy wins.
	{ "override", 0x8040, 0x40, 0, true },
	// 0x40 so BO3 asks the mod's lookup. Mask 0x10000. Priority: class 0x8000's (1016, 1017 when not
	// localized), above zm_common (1014), below the map (1018) and core_mod (1408), so theirs win.
	{ "extra", 0x10040, 0x8000, 0, true },
};

// A table entry's zone that means "nothing in this mode for this map", even if "*" has one
constexpr char kNoZone[] = "-";
// The map name of the entries for every map without its own entry in that mode
constexpr char kEveryMap[] = "*";
// A mod's own zones, never loaded as extra fastfiles
constexpr const char* kReservedZones[] = { "core_mod", "zm_mod", "mp_mod", "cp_mod" };

struct ZoneInfo {
	const char* name;
	int allocFlags;
	int freeFlags;
	int allocSlot;
	int freeSlot;
	const void* buffer;
	std::size_t bufferSize;
};
static_assert( sizeof( ZoneInfo ) == 0x28, "ZoneInfo layout" );

using LoadAssets = void ( * )( ZoneInfo*, unsigned, int, int );
using ZonePath = int ( * )( const char*, const char*, int, char*, int, const char* );
using ZonePriority = int ( * )( int );

// HKS (BO3's Lua) values and the API stack, at vm+0x48
struct HksValue {
	std::uint32_t type, padding;
	std::uintptr_t value;
};
struct ApiStack {
	HksValue* top;
	HksValue* base;
	HksValue* allocTop;
	HksValue* bottom;
};
static_assert( sizeof( HksValue ) == 16, "HKS value layout" );
constexpr std::uint32_t kHksNumber = 3;
constexpr std::uint32_t kHksString = 4;

constexpr unsigned kMaxEntries = 128;
constexpr std::size_t kNameSize = 64;
constexpr std::size_t kTableTextSize = 8192;
// The largest load request looked at (BO3's are 1 to 3 zones)
constexpr unsigned kMaxZones = 64;
// Requests handed to BO3 rotate through this many static copies
constexpr unsigned kSlots = 4;

struct Entry {
	char map[kNameSize];
	unsigned mode;
	char zone[kNameSize];
};

// The table Lua set, read on the main thread (load requests) and written by Lua (also the main thread)
SRWLOCK g_lock = SRWLOCK_INIT;
Entry g_table[kMaxEntries];
unsigned g_tableCount = 0;
char g_tableText[kTableTextSize] = "";

// What BO3 is given. Map loads are asynchronous (sync 0), so BO3 can still read the zone list and its
// names after DB_LoadXAssets returns: they live here, never on the stack, and a slot is only reused four
// map loads later, long after its map was freed. The zone path hook (on BO3's loader thread) routes
// exactly the mod-folder names in g_addedNames.
ZoneInfo g_requests[kSlots][kMaxZones + kModeCount];
char g_addedNames[kSlots][kModeCount][kNameSize];
unsigned g_nextSlot = 0;
// The zones added most recently, per mode, until a request that frees them is seen (for the log only)
char g_loaded[kModeCount][kNameSize];

LoadAssets g_originalLoadAssets = nullptr;
ZonePath g_originalZonePath = nullptr;
ZonePriority g_originalZonePriority = nullptr;
std::uintptr_t g_base = 0;
// 0 not started, 1 hooks active, 2 refused
int g_state = 0;
// The mod this DLL came with (its folder: mods/<mod>/zone, or the Workshop item's folder)
char g_owner[kNameSize] = "";
// That folder, with a trailing backslash
wchar_t g_folderW[MAX_PATH] = L"";
char g_folderA[MAX_PATH * 2] = "";
// The game's own zone folder (BlackOps3.exe's folder, then zone\), with a trailing backslash; "" if unknown
wchar_t g_gameZoneW[MAX_PATH] = L"";

// --- Basics --------------------------------------------------------------------------------------

// Reads go through ReadProcessMemory, so a bad pointer fails the read instead of crashing the game
bool readBytes( std::uintptr_t address, void* destination, std::size_t size )
{
	SIZE_T got = 0;
	return address && ReadProcessMemory( GetCurrentProcess(), reinterpret_cast<const void*>( address ), destination, size, &got ) && got == size;
}

// Appends a line to ffloader.log, next to the DLL
void logLine( const char* format, ... )
{
	if ( !g_folderW[0] )
	{
		return;
	}
	wchar_t path[MAX_PATH + 32];
	if ( _snwprintf( path, MAX_PATH + 32, L"%lsffloader.log", g_folderW ) < 0 )
	{
		return;
	}
	// The text, cut to fit, then CR LF
	char line[1024];
	constexpr int kTextRoom = static_cast<int>( sizeof( line ) ) - 2;
	int length = std::snprintf( line, kTextRoom, "[%llu] ", static_cast<unsigned long long>( GetTickCount64() ) );
	va_list args;
	va_start( args, format );
	const int body = std::vsnprintf( line + length, kTextRoom - length, format, args );
	va_end( args );
	if ( body < 0 )
	{
		return;
	}
	length += body;
	if ( length > kTextRoom - 1 )
	{
		length = kTextRoom - 1;
	}
	line[length++] = '\r';
	line[length++] = '\n';
	HANDLE file = CreateFileW( path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
	if ( file == INVALID_HANDLE_VALUE )
	{
		return;
	}
	DWORD written = 0;
	WriteFile( file, line, static_cast<DWORD>( length ), &written, nullptr );
	CloseHandle( file );
}

bool nameCharacter( char ch )
{
	return ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ) || ch == '_';
}

// A map or zone name: 1 to 63 of a-z, 0-9 and _
bool validName( const char* text, std::size_t length )
{
	if ( !length || length >= kNameSize )
	{
		return false;
	}
	for ( std::size_t index = 0; index < length; ++index )
	{
		if ( !nameCharacter( text[index] ) )
		{
			return false;
		}
	}
	return true;
}

bool sameFolderName( const char* first, const char* second )
{
	for ( ;; ++first, ++second )
	{
		const char a = ( *first >= 'A' && *first <= 'Z' ) ? *first + ( 'a' - 'A' ) : *first;
		const char b = ( *second >= 'A' && *second <= 'Z' ) ? *second + ( 'a' - 'A' ) : *second;
		if ( a != b )
		{
			return false;
		}
		if ( !a )
		{
			return true;
		}
	}
}

// This DLL's folder and the mod it belongs to: the folder's name, or the one above it for mods/<mod>/zone
void findFolder()
{
	HMODULE module = nullptr;
	if ( !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>( &findFolder ), &module ) )
	{
		return;
	}
	wchar_t path[MAX_PATH];
	const DWORD length = GetModuleFileNameW( module, path, MAX_PATH );
	if ( !length || length >= MAX_PATH )
	{
		return;
	}
	DWORD slash = length;
	while ( slash && path[slash - 1] != L'\\' && path[slash - 1] != L'/' )
	{
		--slash;
	}
	if ( !slash )
	{
		return;
	}
	path[slash] = L'\0';
	std::memcpy( g_folderW, path, ( slash + 1 ) * sizeof( wchar_t ) );

	// The ANSI path BO3's zone lookup takes. A folder that doesn't convert exactly can't be routed to.
	BOOL lossy = FALSE;
	if ( !WideCharToMultiByte( CP_ACP, WC_NO_BEST_FIT_CHARS, g_folderW, -1, g_folderA, sizeof( g_folderA ), nullptr, &lossy ) || lossy )
	{
		g_folderA[0] = '\0';
	}

	// Folder names: the last one, or the one before it when the last is "zone"
	wchar_t* names[2] = { nullptr, nullptr };
	path[slash - 1] = L'\0';
	for ( int which = 0; which < 2; ++which )
	{
		wchar_t* end = path + wcslen( path );
		wchar_t* start = end;
		while ( start > path && start[-1] != L'\\' && start[-1] != L'/' )
		{
			--start;
		}
		names[which] = start;
		if ( start > path )
		{
			start[-1] = L'\0';
		}
		else
		{
			break;
		}
	}
	const wchar_t* owner = names[0] && _wcsicmp( names[0], L"zone" ) == 0 ? names[1] : names[0];
	if ( !owner )
	{
		return;
	}
	std::size_t length8 = 0;
	for ( ; owner[length8]; ++length8 )
	{
		const wchar_t ch = owner[length8];
		const bool ok = ( ch >= L'a' && ch <= L'z' ) || ( ch >= L'A' && ch <= L'Z' ) || ( ch >= L'0' && ch <= L'9' ) || ch == L'_' || ch == L'-';
		if ( !ok || length8 + 1 >= kNameSize )
		{
			return;
		}
		g_owner[length8] = static_cast<char>( ch );
	}
	g_owner[length8] = '\0';
}

// Finds the game's own zone folder: the zone folder in BlackOps3.exe's folder
void findGameZone()
{
	wchar_t path[MAX_PATH];
	const DWORD length = GetModuleFileNameW( nullptr, path, MAX_PATH );
	if ( !length || length >= MAX_PATH )
	{
		return;
	}
	DWORD slash = length;
	while ( slash && path[slash - 1] != L'\\' && path[slash - 1] != L'/' )
	{
		--slash;
	}
	if ( !slash )
	{
		return;
	}
	path[slash] = L'\0';
	const int written = _snwprintf( g_gameZoneW, MAX_PATH, L"%lszone\\", path );
	if ( written < 0 || written >= MAX_PATH )
	{
		g_gameZoneW[0] = L'\0';
	}
}

// Whether this is the BlackOps3.exe build the addresses are for. Gives the build's checksum and image
// size for the log.
bool buildOk( DWORD& checkSum, DWORD& sizeOfImage )
{
	checkSum = 0;
	sizeOfImage = 0;
	g_base = reinterpret_cast<std::uintptr_t>( GetModuleHandleW( nullptr ) );
	IMAGE_DOS_HEADER dos{};
	IMAGE_NT_HEADERS64 pe{};
	if ( !readBytes( g_base, &dos, sizeof( dos ) ) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x800 )
	{
		return false;
	}
	if ( !readBytes( g_base + dos.e_lfanew, &pe, sizeof( pe ) ) || pe.Signature != IMAGE_NT_SIGNATURE ||
		pe.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || pe.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC )
	{
		return false;
	}
	checkSum = pe.OptionalHeader.CheckSum;
	sizeOfImage = pe.OptionalHeader.SizeOfImage;
	return checkSum == kCheckSum && sizeOfImage == kSizeOfImage;
}

bool bytesAre( std::uintptr_t rva, const unsigned char* expected, std::size_t size )
{
	unsigned char seen[16];
	return size <= sizeof( seen ) && readBytes( g_base + rva, seen, size ) && std::memcmp( seen, expected, size ) == 0;
}

// Whether the loaded mod is the one this DLL came with. The DLL stays loaded after the mod is
// unloaded, so this keeps it from touching the base game or another mod.
bool ownerActive()
{
	char active[kPublisherIdSize];
	if ( !g_owner[0] || !readBytes( g_base + kActiveModRva + kPublisherIdOffset, active, sizeof( active ) ) ||
		!memchr( active, '\0', sizeof( active ) ) )
	{
		return false;
	}
	return sameFolderName( active, g_owner );
}

bool fileExists( const wchar_t* path )
{
	const DWORD attributes = GetFileAttributesW( path );
	return attributes != INVALID_FILE_ATTRIBUTES && !( attributes & FILE_ATTRIBUTE_DIRECTORY );
}

// Whether <folder><file>.ff exists
bool fastfileIn( const wchar_t* folder, const char* file )
{
	if ( !folder[0] )
	{
		return false;
	}
	wchar_t path[MAX_PATH + kNameSize + 8];
	const int written = _snwprintf( path, MAX_PATH + kNameSize + 8, L"%ls%hs.ff", folder, file );
	return written > 0 && written < static_cast<int>( MAX_PATH + kNameSize + 8 ) && fileExists( path );
}

// Whether <folder> has a localized zone for zone: <language>_<zone>.ff, two letters then _. BO3 loads
// it just before the zone, and stops the match load if it can't find one.
bool localizedFastfileIn( const wchar_t* folder, const char* zone )
{
	if ( !folder[0] )
	{
		return false;
	}
	wchar_t pattern[MAX_PATH + kNameSize + 8];
	const int written = _snwprintf( pattern, MAX_PATH + kNameSize + 8, L"%ls??_%hs.ff", folder, zone );
	if ( written <= 0 || written >= static_cast<int>( MAX_PATH + kNameSize + 8 ) )
	{
		return false;
	}
	WIN32_FIND_DATAW found;
	const HANDLE search = FindFirstFileW( pattern, &found );
	if ( search == INVALID_HANDLE_VALUE )
	{
		return false;
	}
	FindClose( search );
	return true;
}

// Copies a zone name from a load request; false if it isn't a valid name
bool copyZoneName( const char* name, char* out )
{
	std::size_t length = 0;
	while ( length < kNameSize && name[length] )
	{
		out[length] = name[length];
		++length;
	}
	if ( length >= kNameSize )
	{
		return false;
	}
	out[length] = '\0';
	return validName( out, length );
}

// Whether the load request already has a zone of that name
bool requestHas( const ZoneInfo* zones, unsigned count, const char* zone )
{
	for ( unsigned index = 0; index < count; ++index )
	{
		char name[kNameSize];
		if ( zones[index].name && copyZoneName( zones[index].name, name ) && std::strcmp( name, zone ) == 0 )
		{
			return true;
		}
	}
	return false;
}

// Whether the zone a map's entry names can be added to this request: its files are where the mode
// says, and the request doesn't have it already. Logs why not.
bool zoneAddable( unsigned mode, const char* map, const char* zone, const ZoneInfo* zones, unsigned count )
{
	if ( kModes[mode].fromMod )
	{
		if ( !fastfileIn( g_folderW, zone ) )
		{
			logLine( "MAP %s: not loading %s, %s.ff isn't in the mod's zone folder", map, zone, zone );
			return false;
		}
		if ( !localizedFastfileIn( g_folderW, zone ) )
		{
			logLine( "MAP %s: not loading %s, en_%s.ff isn't in the mod's zone folder (BO3 stops the match load without a localized zone)",
				map, zone, zone );
			return false;
		}
	}
	else if ( !fastfileIn( g_gameZoneW, zone ) || !localizedFastfileIn( g_gameZoneW, zone ) )
	{
		logLine( "MAP %s: not loading %s, it or its localized zone isn't in the game's zone folder (%ls)", map, zone,
			g_gameZoneW[0] ? g_gameZoneW : L"unknown" );
		return false;
	}
	if ( requestHas( zones, count, zone ) )
	{
		logLine( "MAP %s: %s is already in the request", map, zone );
		return false;
	}
	return true;
}

// The zones the table gives a map, per mode: its own entry, else the "*" entry; "" for none. Caller
// holds g_lock. True if any.
bool zonesForMap( const char* map, char ( &zones )[kModeCount][kNameSize] )
{
	bool any = false;
	for ( unsigned mode = 0; mode < kModeCount; ++mode )
	{
		const Entry* own = nullptr;
		const Entry* every = nullptr;
		for ( unsigned index = 0; index < g_tableCount; ++index )
		{
			const Entry& entry = g_table[index];
			if ( entry.mode != mode )
			{
				continue;
			}
			if ( std::strcmp( entry.map, map ) == 0 )
			{
				own = &entry;
			}
			else if ( std::strcmp( entry.map, kEveryMap ) == 0 )
			{
				every = &entry;
			}
		}
		const Entry* chosen = own ? own : every;
		zones[mode][0] = '\0';
		if ( chosen && std::strcmp( chosen->zone, kNoZone ) != 0 )
		{
			std::memcpy( zones[mode], chosen->zone, kNameSize );
			any = true;
		}
	}
	return any;
}

// --- Hooks ---------------------------------------------------------------------------------------

// Adds the map's zones to a request that loads a map with table entries, just before the map:
// [..., stock, override, extra, map, ...], each only if the map has one. Leaves request and
// requestCount alone otherwise.
void addMatchZones( ZoneInfo* zones, unsigned count, ZoneInfo*& request, unsigned& requestCount )
{
	if ( !zones || !count || count > kMaxZones )
	{
		return;
	}
	// The first map-class zone with entries, else the first map-class zone
	unsigned mapIndex = count;
	char map[kNameSize] = "";
	char wanted[kModeCount][kNameSize] = {};
	bool any = false;
	AcquireSRWLockShared( &g_lock );
	for ( unsigned index = 0; index < count && !any; ++index )
	{
		char name[kNameSize];
		if ( !zones[index].name || zones[index].allocFlags != kMapAllocFlags || zones[index].freeFlags != 0 ||
			!copyZoneName( zones[index].name, name ) )
		{
			continue;
		}
		char found[kModeCount][kNameSize];
		any = zonesForMap( name, found );
		if ( any || mapIndex == count )
		{
			std::memcpy( map, name, kNameSize );
			std::memcpy( wanted, found, sizeof( wanted ) );
			mapIndex = index;
		}
	}
	ReleaseSRWLockShared( &g_lock );

	if ( mapIndex == count )
	{
		return;
	}
	if ( !any )
	{
		logLine( "MAP %s: nothing to load with it", map );
		return;
	}
	if ( !ownerActive() )
	{
		logLine( "MAP %s: adding nothing, the loaded mod isn't %s", map, g_owner );
		return;
	}
	any = false;
	for ( unsigned mode = 0; mode < kModeCount; ++mode )
	{
		if ( wanted[mode][0] && !zoneAddable( mode, map, wanted[mode], zones, count ) )
		{
			wanted[mode][0] = '\0';
		}
		any = any || wanted[mode][0];
	}
	if ( !any )
	{
		return;
	}

	AcquireSRWLockExclusive( &g_lock );
	const unsigned slot = g_nextSlot++ % kSlots;
	std::memcpy( g_addedNames[slot], wanted, sizeof( wanted ) );
	ZoneInfo* copy = g_requests[slot];
	std::memcpy( copy, zones, mapIndex * sizeof( ZoneInfo ) );
	unsigned next = mapIndex;
	unsigned at[kModeCount] = {};
	for ( unsigned mode = 0; mode < kModeCount; ++mode )
	{
		if ( g_addedNames[slot][mode][0] )
		{
			copy[next++] = ZoneInfo{ g_addedNames[slot][mode], kModes[mode].allocFlags, 0, zones[mapIndex].allocSlot, 0, nullptr, 0 };
			at[mode] = next;
		}
	}
	std::memcpy( copy + next, zones + mapIndex, ( count - mapIndex ) * sizeof( ZoneInfo ) );
	ReleaseSRWLockExclusive( &g_lock );

	request = copy;
	requestCount = count + ( next - mapIndex );
	for ( unsigned mode = 0; mode < kModeCount; ++mode )
	{
		if ( at[mode] )
		{
			std::memcpy( g_loaded[mode], wanted[mode], kNameSize );
			logLine( "MAP %s: loading %s with it (%s, zone %u of %u in the request)", map, wanted[mode], kModes[mode].name,
				at[mode], requestCount );
		}
	}
}

// The classes a free-only request entry unloads, as DB_LoadXAssets widens them: in each class group,
// from its lowest bit up
unsigned widenedFree( unsigned freeFlags )
{
	static constexpr unsigned kGroups[] = { 0xfffu, 0x1f000u, 0x3fe0000u };
	unsigned mask = 0;
	for ( const unsigned group : kGroups )
	{
		const unsigned bits = freeFlags & group;
		if ( bits )
		{
			mask |= ~( ( bits & ( 0u - bits ) ) - 1u ) & group;
		}
	}
	return mask;
}

// Logs the request that frees the zones the DLL added (returning to the menu, or a mod reload). BO3
// frees them; this only shows that BO3 asked to.
void noteZonesFreed( const ZoneInfo* zones, unsigned count )
{
	if ( !zones || !count || count > kMaxZones )
	{
		return;
	}
	for ( unsigned index = 0; index < count; ++index )
	{
		if ( zones[index].name || zones[index].allocFlags != 0 )
		{
			continue;
		}
		const unsigned freeFlags = static_cast<unsigned>( zones[index].freeFlags );
		const unsigned freed = widenedFree( freeFlags );
		for ( unsigned mode = 0; mode < kModeCount; ++mode )
		{
			const unsigned flags = static_cast<unsigned>( kModes[mode].allocFlags );
			if ( g_loaded[mode][0] && ( freed & flags ) )
			{
				logLine( "FREE: BO3 unloads %s (request frees 0x%x, which covers 0x%x)", g_loaded[mode], freeFlags, freed & flags );
				g_loaded[mode][0] = '\0';
			}
		}
	}
}

void onLoadAssets( ZoneInfo* zones, unsigned count, int sync, int suppress )
{
	noteZonesFreed( zones, count );
	ZoneInfo* request = zones;
	unsigned requestCount = count;
	addMatchZones( zones, count, request, requestCount );
	g_originalLoadAssets( request, requestCount, sync, suppress );
}

// Whether name is a zone the DLL added from the mod's folder, or that zone's localized zone
// ("en_my_weapons": two lowercase letters, then _), which BO3 loads just before it. Gives the added
// zone's own name. An exact name wins over a localized reading of it.
bool addedZone( const char* name, char* zone, bool& localized )
{
	const bool language = name[0] >= 'a' && name[0] <= 'z' && name[1] >= 'a' && name[1] <= 'z' && name[2] == '_';
	bool found = false;
	AcquireSRWLockShared( &g_lock );
	for ( int pass = 0; pass < 2 && !found; ++pass )
	{
		const char* wanted = pass == 0 ? name : ( language ? name + 3 : nullptr );
		if ( !wanted )
		{
			break;
		}
		for ( unsigned slot = 0; slot < kSlots && !found; ++slot )
		{
			for ( unsigned mode = 0; mode < kModeCount && !found; ++mode )
			{
				const char* added = g_addedNames[slot][mode];
				if ( kModes[mode].fromMod && added[0] && std::strcmp( added, wanted ) == 0 )
				{
					found = true;
					localized = pass == 1;
					std::snprintf( zone, kNameSize, "%s", added );
				}
			}
		}
	}
	ReleaseSRWLockShared( &g_lock );
	return found;
}

// Whether name mentions a zone the DLL added from the mod's folder (its sound bank's file, say)
bool mentionsAddedZone( const char* name )
{
	bool found = false;
	AcquireSRWLockShared( &g_lock );
	for ( unsigned slot = 0; slot < kSlots && !found; ++slot )
	{
		for ( unsigned mode = 0; mode < kModeCount && !found; ++mode )
		{
			const char* added = g_addedNames[slot][mode];
			found = kModes[mode].fromMod && added[0] && std::strstr( name, added );
		}
	}
	ReleaseSRWLockShared( &g_lock );
	return found;
}

// Points BO3's lookup of a zone the DLL added from the mod's folder, and of its localized zone, at that
// folder. A language without its own localized zone gets en_<zone>.ff. Every other lookup is BO3's own.
int onZonePath( const char* name, const char* extension, int capacity, char* out, int type, const char* publisher )
{
	if ( !name || !extension )
	{
		return g_originalZonePath( name, extension, capacity, out, type, publisher );
	}
	char zone[kNameSize];
	bool localized = false;
	if ( std::strcmp( extension, ".ff" ) == 0 && addedZone( name, zone, localized ) )
	{
		if ( type == 2 || !out || capacity <= 0 || !g_folderA[0] )
		{
			logLine( "PATH %s: left to BO3 (type %d, capacity %d)", name, type, capacity );
		}
		else
		{
			char file[kNameSize + 4];
			std::snprintf( file, sizeof( file ), "%s", name );
			if ( localized && !fastfileIn( g_folderW, file ) )
			{
				std::snprintf( file, sizeof( file ), "en_%s", zone );
			}
			char path[sizeof( g_folderA ) + kNameSize + 8];
			const int length = std::snprintf( path, sizeof( path ), "%s%s.ff", g_folderA, file );
			if ( !fastfileIn( g_folderW, file ) )
			{
				logLine( "PATH %s: left to BO3, %s.ff isn't in the mod's zone folder (type %d)", name, file, type );
			}
			else if ( length > 0 && length < capacity && length < static_cast<int>( sizeof( path ) ) )
			{
				std::memcpy( out, path, length + 1 );
				logLine( "PATH %s: %s (type %d)", name, path, type );
				return length;
			}
			else
			{
				logLine( "PATH %s: left to BO3, the path doesn't fit (%d of %d)", name, length, capacity );
			}
		}
	}
	else if ( mentionsAddedZone( name ) )
	{
		// Logged to show what else BO3 asks for (sound banks, xpaks)
		logLine( "PATH %s%s: left to BO3 (type %d)", name, extension, type );
	}
	return g_originalZonePath( name, extension, capacity, out, type, publisher );
}

// Gives each mode's zones the priority of the mode's priorityClass (less priorityBelow), keeping the
// localized and patch bits. Every other zone is BO3's own.
int onZonePriority( int flags )
{
	for ( const Mode& mode : kModes )
	{
		if ( ( flags & kClassMask ) == mode.allocFlags )
		{
			const int priority = g_originalZonePriority( ( flags & ~kClassMask ) | mode.priorityClass );
			// Never 0 or below: a bank with priority 0 is silent
			return priority > mode.priorityBelow ? priority - mode.priorityBelow : priority;
		}
	}
	return g_originalZonePriority( flags );
}

// Checks the build and installs the hooks, once. The DLL is pinned first: its hooks must outlive the
// Lua that loaded it.
bool start()
{
	if ( g_state )
	{
		return g_state == 1;
	}
	g_state = 2;
	findFolder();
	findGameZone();
	DWORD checkSum = 0;
	DWORD sizeOfImage = 0;
	if ( !buildOk( checkSum, sizeOfImage ) )
	{
		logLine( "REFUSED: this BlackOps3.exe (checksum 0x%lx, image size 0x%lx) isn't the build FFloader %d supports "
				 "(Steam build 24784313: checksum 0x%lx, image size 0x%lx)",
			static_cast<unsigned long>( checkSum ), static_cast<unsigned long>( sizeOfImage ), kVersion,
			static_cast<unsigned long>( kCheckSum ), static_cast<unsigned long>( kSizeOfImage ) );
		return false;
	}
	if ( !g_owner[0] || !g_folderA[0] )
	{
		logLine( "REFUSED: can't tell which mod folder this DLL is in" );
		return false;
	}
	if ( !bytesAre( kLoadAssetsRva, kLoadAssetsPrologue, sizeof( kLoadAssetsPrologue ) ) ||
		!bytesAre( kZonePathRva, kZonePathPrologue, sizeof( kZonePathPrologue ) ) )
	{
		logLine( "REFUSED: DB_LoadXAssets or the zone path lookup isn't what FFloader expects. Another DLL has probably hooked it "
				 "already, such as another mod's FFloader loaded earlier in this session: restart BO3" );
		return false;
	}
	HMODULE pinned = nullptr;
	if ( !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
			reinterpret_cast<LPCWSTR>( &start ), &pinned ) )
	{
		logLine( "REFUSED: couldn't pin the DLL (error %lu)", GetLastError() );
		return false;
	}
	void* loadAssets = reinterpret_cast<void*>( g_base + kLoadAssetsRva );
	void* zonePath = reinterpret_cast<void*>( g_base + kZonePathRva );
	const MH_STATUS initialized = MH_Initialize();
	if ( ( initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED ) ||
		MH_CreateHook( loadAssets, reinterpret_cast<void*>( &onLoadAssets ), reinterpret_cast<void**>( &g_originalLoadAssets ) ) != MH_OK ||
		MH_CreateHook( zonePath, reinterpret_cast<void*>( &onZonePath ), reinterpret_cast<void**>( &g_originalZonePath ) ) != MH_OK ||
		MH_EnableHook( MH_ALL_HOOKS ) != MH_OK )
	{
		MH_DisableHook( MH_ALL_HOOKS );
		MH_RemoveHook( loadAssets );
		MH_RemoveHook( zonePath );
		logLine( "REFUSED: couldn't install the hooks" );
		return false;
	}
	// Without the priority hook, the added zones still load, but their sound banks get priority 0 and are
	// silent, and which copy of a shared asset wins is BO3's choice
	void* zonePriority = reinterpret_cast<void*>( g_base + kZonePriorityRva );
	if ( !bytesAre( kZonePriorityRva, kZonePriorityPrologue, sizeof( kZonePriorityPrologue ) ) ||
		MH_CreateHook( zonePriority, reinterpret_cast<void*>( &onZonePriority ), reinterpret_cast<void**>( &g_originalZonePriority ) ) != MH_OK ||
		MH_EnableHook( zonePriority ) != MH_OK )
	{
		MH_RemoveHook( zonePriority );
		g_originalZonePriority = nullptr;
		logLine( "PRIORITY HOOK UNAVAILABLE: the zone priority function isn't what FFloader expects; the added fastfiles' sounds won't play" );
	}
	g_state = 1;
	logLine( "ACTIVE: FFloader %d, mod %s, folder %s, game zone folder %ls%s", kVersion, g_owner, g_folderA,
		g_gameZoneW[0] ? g_gameZoneW : L"unknown (no stock fastfiles)", g_originalZonePriority ? "" : " (no priority hook)" );
	return true;
}

// --- Lua stack -----------------------------------------------------------------------------------

ApiStack* stackOf( void* vm )
{
	return reinterpret_cast<ApiStack*>( static_cast<char*>( vm ) + 0x48 );
}

unsigned argumentCount( void* vm )
{
	const ApiStack* stack = stackOf( vm );
	const auto top = reinterpret_cast<std::uintptr_t>( stack->top );
	const auto base = reinterpret_cast<std::uintptr_t>( stack->base );
	if ( !base || top < base || ( top - base ) % sizeof( HksValue ) || ( top - base ) / sizeof( HksValue ) > 16 )
	{
		return 0;
	}
	return static_cast<unsigned>( ( top - base ) / sizeof( HksValue ) );
}

// A string argument (HKS InternString: its bytes start 0x14 in), empty allowed, shorter than limit
bool stringArgument( void* vm, unsigned index, const char*& text, std::size_t& length, std::size_t limit )
{
	if ( index >= argumentCount( vm ) )
	{
		return false;
	}
	const HksValue& value = stackOf( vm )->base[index];
	if ( ( value.type & 15u ) != kHksString || !value.value )
	{
		return false;
	}
	text = reinterpret_cast<const char*>( value.value ) + 0x14;
	length = strnlen( text, limit );
	return length < limit;
}

int pushNumber( void* vm, unsigned number )
{
	// HKS numbers are 32-bit floats in the low half of the value
	float asFloat = static_cast<float>( number );
	std::uint32_t bits = 0;
	std::memcpy( &bits, &asFloat, sizeof( bits ) );
	*stackOf( vm )->top++ = HksValue{ kHksNumber, 0, bits };
	return 1;
}

bool separator( char ch )
{
	return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

// Parses "map=mode:zone map=mode:zone ..." (whitespace between entries). map: a map's zone name, or *
// for every map without its own entry in that mode. mode: stock, override or extra. zone: a fastfile's
// name (not core_mod, zm_mod, mp_mod or cp_mod), or - for none. At most one entry per map and mode.
// False, with error set, if any entry isn't valid.
bool parseTable( const char* text, std::size_t length, Entry* table, unsigned& count, char* error, std::size_t errorSize )
{
	count = 0;
	error[0] = '\0';
	std::size_t position = 0;
	while ( position < length )
	{
		while ( position < length && separator( text[position] ) )
		{
			++position;
		}
		if ( position >= length )
		{
			break;
		}
		std::size_t end = position;
		while ( end < length && !separator( text[end] ) )
		{
			++end;
		}
		const char* start = text + position;
		const int shown = static_cast<int>( end - position > 80 ? 80 : end - position );
		if ( count >= kMaxEntries )
		{
			std::snprintf( error, errorSize, "more than %u entries", kMaxEntries );
			return false;
		}
		const char* equals = static_cast<const char*>( std::memchr( start, '=', end - position ) );
		const char* colon = equals ? static_cast<const char*>( std::memchr( equals, ':', end - position - ( equals - start ) ) ) : nullptr;
		if ( !equals || !colon )
		{
			std::snprintf( error, errorSize, "\"%.*s\" isn't map=mode:zone", shown, start );
			return false;
		}
		Entry& entry = table[count];
		const std::size_t mapLength = static_cast<std::size_t>( equals - start );
		const std::size_t modeLength = static_cast<std::size_t>( colon - equals - 1 );
		const std::size_t zoneLength = static_cast<std::size_t>( text + end - colon - 1 );
		const bool everyMap = mapLength == 1 && start[0] == '*';
		if ( !everyMap && !validName( start, mapLength ) )
		{
			std::snprintf( error, errorSize, "\"%.*s\": the map must be * or 1 to 63 of a-z, 0-9 and _", shown, start );
			return false;
		}
		entry.mode = kModeCount;
		for ( unsigned mode = 0; mode < kModeCount; ++mode )
		{
			if ( std::strlen( kModes[mode].name ) == modeLength && std::strncmp( kModes[mode].name, equals + 1, modeLength ) == 0 )
			{
				entry.mode = mode;
			}
		}
		if ( entry.mode == kModeCount )
		{
			std::snprintf( error, errorSize, "\"%.*s\": the mode must be stock, override or extra", shown, start );
			return false;
		}
		const bool none = zoneLength == 1 && colon[1] == '-';
		if ( !none && !validName( colon + 1, zoneLength ) )
		{
			std::snprintf( error, errorSize, "\"%.*s\": the zone must be - or 1 to 63 of a-z, 0-9 and _", shown, start );
			return false;
		}
		std::memcpy( entry.map, start, mapLength );
		entry.map[mapLength] = '\0';
		std::memcpy( entry.zone, colon + 1, zoneLength );
		entry.zone[zoneLength] = '\0';
		for ( const char* reserved : kReservedZones )
		{
			if ( std::strcmp( entry.zone, reserved ) == 0 )
			{
				std::snprintf( error, errorSize, "\"%.*s\": %s is the mod's own zone, BO3 loads it already", shown, start, reserved );
				return false;
			}
		}
		if ( std::strcmp( entry.zone, entry.map ) == 0 )
		{
			std::snprintf( error, errorSize, "\"%.*s\": a map can't load itself", shown, start );
			return false;
		}
		for ( unsigned index = 0; index < count; ++index )
		{
			if ( table[index].mode == entry.mode && std::strcmp( table[index].map, entry.map ) == 0 )
			{
				std::snprintf( error, errorSize, "two %s fastfiles for %s (%s and %s): put them in one zone with #include",
					kModes[entry.mode].name, entry.map, table[index].zone, entry.zone );
				return false;
			}
		}
		++count;
		position = end;
	}
	return true;
}

// Scratch for FFLoader_SetMaps, off the stack (Lua calls it on the main thread only)
Entry g_parsed[kMaxEntries];

} // namespace

// FFLoader_Version() -> the DLL's version
extern "C" __declspec( dllexport ) int FFLoader_Version( void* vm )
{
	return vm ? pushNumber( vm, kVersion ) : 0;
}

// FFLoader_Note( text ) -> nothing. Writes "LUA: <text>" to the log, for the Lua's diagnostics. At most
// 400 characters. Only once the hooks are active.
extern "C" __declspec( dllexport ) int FFLoader_Note( void* vm )
{
	const char* text = nullptr;
	std::size_t length = 0;
	if ( vm && g_state == 1 && stringArgument( vm, 0, text, length, kTableTextSize ) )
	{
		logLine( "LUA: %.400s", text );
	}
	return 0;
}

// FFLoader_SetMaps( "map=mode:zone map=mode:zone ..." ) -> how many entries the table has now. Replaces
// the whole table; an empty string clears it. The first call installs the hooks. Returns nothing if the
// DLL can't run on this build, or the text isn't a valid table (the old table stays, and the log says
// why).
extern "C" __declspec( dllexport ) int FFLoader_SetMaps( void* vm )
{
	const char* text = nullptr;
	std::size_t length = 0;
	if ( !vm || !stringArgument( vm, 0, text, length, kTableTextSize ) || !start() )
	{
		return 0;
	}
	unsigned count = 0;
	char error[256];
	if ( !parseTable( text, length, g_parsed, count, error, sizeof( error ) ) )
	{
		logLine( "MAPS REFUSED: %s", error );
		return 0;
	}
	AcquireSRWLockExclusive( &g_lock );
	const bool changed = std::strcmp( g_tableText, text ) != 0;
	if ( changed )
	{
		std::memcpy( g_table, g_parsed, count * sizeof( Entry ) );
		g_tableCount = count;
		std::memcpy( g_tableText, text, length + 1 );
	}
	ReleaseSRWLockExclusive( &g_lock );
	if ( changed )
	{
		logLine( "MAPS: %.900s", length ? text : "(none)" );
	}
	return pushNumber( vm, count );
}
