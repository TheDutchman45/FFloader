#!/usr/bin/env bash
# Builds ffloader.dll with MinGW-w64 and puts it in the repository's mod/zone/ (next to this FFloader/
# folder), with the Lua files a mod copies.
#   ./build.sh                 -> ../mod/zone/ffloader.dll
#   ./build.sh path/to/out.dll -> somewhere else, e.g. straight into mods/<yourmod>/zone/ffloader.dll
#
# Needs MinGW-w64 gcc and g++:
# - Linux: x86_64-w64-mingw32-gcc/g++ (Arch: mingw-w64-gcc; Debian/Ubuntu: g++-mingw-w64-x86-64).
# - Windows: an MSYS2 UCRT64 shell with mingw-w64-ucrt-x86_64-gcc installed. The script picks gcc/g++
#   there by itself.
# Or set CC and CXX yourself.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/.." && pwd)"
out="${1:-$repo/mod/zone/ffloader.dll}"
case "$(uname -s)" in
	MINGW* | MSYS* | CYGWIN*) default_cc=gcc default_cxx=g++ ;;
	*) default_cc=x86_64-w64-mingw32-gcc default_cxx=x86_64-w64-mingw32-g++ ;;
esac
cc="${CC:-$default_cc}"
cxx="${CXX:-$default_cxx}"

objects="$(mktemp -d)"
trap 'rm -r -- "$objects"' EXIT

# MinHook (minhook/, BSD 2-clause, see minhook/LICENSE.txt), as C
for source in buffer hook trampoline hde/hde64; do
	"$cc" -O2 -w -I"$here/minhook/include" -c "$here/minhook/src/$source.c" -o "$objects/$(basename "$source").o"
done

mkdir -p "$(dirname "$out")"
# Fully static, so the DLL needs nothing beyond what Windows (or Proton) already has
"$cxx" -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -I"$here/minhook/include" \
	-shared -static -static-libgcc -static-libstdc++ -s \
	-o "$out" "$here/src/ffloader.cpp" "$objects"/*.o

echo "Built $out"
