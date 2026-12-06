#!/usr/bin/env bash
# Builds the Proton smoke test and benchmark programs (Windows executables) with mingw-w64.
#   packages/proton-delayos/tests/build-tests.sh [outdir]     (default: ./proton-tests)
# Needs mingw-w64-gcc (pacman -S mingw-w64-gcc). Everything is linked statically: no MinGW DLLs needed.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
OUT="${1:-$PWD/proton-tests}"
mkdir -p "$OUT"
F=(-O2 -s -static -Wall)
x86_64-w64-mingw32-gcc "${F[@]}" -o "$OUT/console64.exe" "$HERE/console.c"
i686-w64-mingw32-gcc   "${F[@]}" -o "$OUT/console32.exe" "$HERE/console.c"
x86_64-w64-mingw32-gcc "${F[@]}" -o "$OUT/bench64.exe"   "$HERE/bench.c" -lgdi32
i686-w64-mingw32-gcc   "${F[@]}" -o "$OUT/bench32.exe"   "$HERE/bench.c" -lgdi32
x86_64-w64-mingw32-g++ "${F[@]}" -std=c++17 -o "$OUT/d3d11tri.exe" "$HERE/d3d11tri.cpp" -ld3d11 -ldxgi -ld3dcompiler -luuid
x86_64-w64-mingw32-g++ "${F[@]}" -std=c++17 -o "$OUT/d3d12tri.exe" "$HERE/d3d12tri.cpp" -ld3d12 -ld3dcompiler -luuid

# the .NET program needs mono's C# compiler (pacman -S mono); skipped without it
if command -v mcs >/dev/null; then
  mcs -nologo -optimize+ -target:exe -out:"$OUT/dotnet.exe" "$HERE/dotnet.cs"
else
  echo "mcs not found: dotnet.exe not built" >&2
fi
ls -l "$OUT"
