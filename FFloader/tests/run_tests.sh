#!/usr/bin/env bash
# Builds tests/ffloader_test.exe with MinGW-w64 and runs it: directly on Windows (MSYS2 UCRT64 shell),
# under Wine elsewhere. It tests the DLL's own logic (table parsing, load-request rewriting, zone path
# routing, priorities) without BO3.
#
# Under Wine it uses its own prefix (WINEPREFIX, default ~/.cache/ffloader_wine), created on first run.
set -euo pipefail

here="$(cd "$(dirname "$0")/.." && pwd)"
case "$(uname -s)" in
	MINGW* | MSYS* | CYGWIN*) windows=1 default_cc=gcc default_cxx=g++ ;;
	*) windows=0 default_cc=x86_64-w64-mingw32-gcc default_cxx=x86_64-w64-mingw32-g++ ;;
esac
cc="${CC:-$default_cc}"
cxx="${CXX:-$default_cxx}"

build="$(mktemp -d)"
trap 'rm -r -- "$build"' EXIT

for source in buffer hook trampoline hde/hde64; do
	"$cc" -O2 -w -I"$here/minhook/include" -c "$here/minhook/src/$source.c" -o "$build/$(basename "$source").o"
done
"$cxx" -std=c++17 -O1 -Wall -Wextra -fno-exceptions -fno-rtti -I"$here/minhook/include" -static \
	-o "$build/ffloader_test.exe" "$here/tests/ffloader_test.cpp" "$build"/*.o

if [ "$windows" = 1 ]; then
	"$build/ffloader_test.exe"
else
	export WINEPREFIX="${WINEPREFIX:-${XDG_CACHE_HOME:-$HOME/.cache}/ffloader_wine}"
	export WINEDEBUG="${WINEDEBUG:--all}"
	wine "$build/ffloader_test.exe"
fi
