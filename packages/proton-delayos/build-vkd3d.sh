#!/bin/bash
# build-vkd3d.sh: vkd3d-proton (Direct3D 12 on Vulkan) alone, at one commit, for the proton-delayos package.
#
# Why apart from build-proton.sh: a Valve release tag pins vkd3d-proton as it was when the tag was cut, and
# D3D12 games gain from newer vkd3d-proton long before the next tag. Measured 2026-12-26, Cyberpunk 2077
# built-in benchmark (RT Low, 1080p, RTX 4060, 7800X3D, same OS, same Proton, three runs each):
#   proton-11.0-3's own vkd3d-proton (b5cecb2, 2026-10)   94.0 / 92.4 / 94.4 fps
#   this build of f5210c1 (2026-12-16)                    98.1 / 97.6 / 98.3 fps
#   Proton Experimental 11.0-20261221 (same commit)       98.3 / 98.0 / 98.2 fps
# A full Proton build takes hours; this one takes minutes, and Proton copies these two DLLs into a game's
# prefix at every start, so the package only has to carry them (PKGBUILD: DELAYOS_PROTON_VKD3D).
#
#   packages/proton-delayos/build-vkd3d.sh [commit-or-tag] [output-dir]
#
# Needs: git, meson, ninja, glslang, mingw-w64-gcc, wine (widl). Upstream's own package-release.sh does the
# build (release flags, 64- and 32-bit), no DelayOS flags on top.
# Result: <output-dir>/vkd3d-proton/{x86_64-windows,i386-windows}/{d3d12,d3d12core}.dll and version
set -euo pipefail
# 하는 일: vkd3d-proton만 따로 빌드해 proton-delayos 패키지에 넣을 DLL을 만들어요.
# 부르는 곳: 사람이 직접 실행해요. 결과 폴더를 PKGBUILD의 DELAYOS_PROTON_VKD3D로 넘겨요.
REV=${1:-f5210c14b390d2d8000f5d234a3e4d97b3e6d415}
OUT=$(realpath -m "${2:-$PWD/vkd3d-out}")
for t in git meson ninja glslangValidator x86_64-w64-mingw32-gcc i686-w64-mingw32-gcc widl; do
  command -v "$t" >/dev/null || { echo "build-vkd3d.sh: $t is missing" >&2; exit 1; }
done
W=$OUT/work; mkdir -p "$W"
[[ -d $W/src/.git ]] || git clone -q https://github.com/HansKristian-Work/vkd3d-proton "$W/src"
git -C "$W/src" fetch -q --tags origin
git -C "$W/src" checkout -q -f "$REV"
git -C "$W/src" submodule update -q --init --recursive
commit=$(git -C "$W/src" rev-parse HEAD); desc=$(git -C "$W/src" describe --tags --always)
rm -rf "$W/rel"; mkdir -p "$W/rel"
(cd "$W/src" && ./package-release.sh build "$W/rel" --no-package) > "$W/build.log" 2>&1 || { tail -n 30 "$W/build.log" >&2; exit 1; }
d=$OUT/vkd3d-proton; rm -rf "$d"; mkdir -p "$d/x86_64-windows" "$d/i386-windows"
cp "$W"/rel/vkd3d-proton-build/x64/{d3d12,d3d12core}.dll "$d/x86_64-windows/"
cp "$W"/rel/vkd3d-proton-build/x86/{d3d12,d3d12core}.dll "$d/i386-windows/"
echo "$commit vkd3d-proton ($desc, DelayOS build)" > "$d/version"
echo "==> $d ($desc)"
