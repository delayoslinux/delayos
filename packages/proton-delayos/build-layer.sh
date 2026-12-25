#!/bin/bash
# build-layer.sh: one of Proton's Direct3D translation layers alone, at one commit, for the proton-delayos package:
#   vkd3d-proton   Direct3D 12 on Vulkan   (d3d12.dll, d3d12core.dll)
#   dxvk           Direct3D 8 to 11 on Vulkan (d3d8, d3d9, d3d10core, d3d11, dxgi)
#
# Why apart from build-proton.sh: a Valve release tag pins both as they were when the tag was cut, and games
# gain from newer ones long before the next tag. Measured 2026-12-26, Cyberpunk 2077 built-in benchmark
# (RT Low, 1080p, RTX 4060, 7800X3D, same OS, same Proton, three runs each):
#   proton-11.0-3's own vkd3d-proton (b5cecb2, 2026-10)   94.0 / 92.4 / 94.4 fps
#   this build of f5210c1 (2026-12-16)                    98.1 / 97.6 / 98.3 fps
#   Proton Experimental 11.0-20261221 (same commit)       98.3 / 98.0 / 98.2 fps
# A full Proton build takes hours; a layer takes minutes, and Proton copies these DLLs into a game's prefix
# at every start, so the package only has to carry them (PKGBUILD: DELAYOS_PROTON_VKD3D, DELAYOS_PROTON_DXVK).
#
#   packages/proton-delayos/build-layer.sh vkd3d-proton|dxvk <commit-or-tag> <output-dir>
#
#   LAYER_URL   source repository (default: upstream, HansKristian-Work/vkd3d-proton or doitsujin/dxvk)
#
# Needs: git, meson, ninja, glslang, mingw-w64-gcc, and for vkd3d-proton wine (widl). Upstream's own
# package-release.sh does the build (release flags, 64- and 32-bit), no DelayOS flags on top.
# Result: <output-dir>/<layer>/{x86_64-windows,i386-windows}/*.dll and <output-dir>/<layer>/version
# (first word of version = the full commit hash, as in Proton's own version files)
set -euo pipefail
# 하는 일: vkd3d-proton이나 DXVK만 따로 빌드해 proton-delayos 패키지에 넣을 DLL을 만들어요.
# 부르는 곳: packages/proton-delayos/update-layers.sh, 개발자가 직접.
die() { echo "build-layer.sh: $*" >&2; exit 1; }
L=${1:-}; REV=${2:-}; OUT=${3:-}
[[ -n $REV && -n $OUT ]] || die "usage: build-layer.sh vkd3d-proton|dxvk <commit-or-tag> <output-dir>"
case $L in
  vkd3d-proton) url=https://github.com/HansKristian-Work/vkd3d-proton; dlls=(d3d12 d3d12core); need=(widl) ;;
  dxvk)         url=https://github.com/doitsujin/dxvk;                 dlls=(d3d8 d3d9 d3d10core d3d11 dxgi); need=() ;;
  *) die "unknown layer '$L' (vkd3d-proton, dxvk)" ;;
esac
url=${LAYER_URL:-$url}; OUT=$(realpath -m "$OUT")
for t in git meson ninja glslangValidator x86_64-w64-mingw32-gcc i686-w64-mingw32-gcc "${need[@]}"; do
  command -v "$t" >/dev/null || die "$t is missing"
done
W=$OUT/work-$L; mkdir -p "$W"
[[ -d $W/src/.git ]] || git clone -q "$url" "$W/src"
git -C "$W/src" fetch -q --tags origin
git -C "$W/src" checkout -q -f "$REV" 2>/dev/null || { git -C "$W/src" fetch -q origin "$REV" && git -C "$W/src" checkout -q -f FETCH_HEAD; } || die "cannot check out $L $REV"
git -C "$W/src" submodule update -q --init --recursive
commit=$(git -C "$W/src" rev-parse HEAD); desc=$(git -C "$W/src" describe --tags --always)
rm -rf "$W/rel"; mkdir -p "$W/rel"
# vkd3d-proton: package-release.sh <version> <destdir>, result <destdir>/vkd3d-proton-<version>/{x64,x86}
# dxvk:         package-release.sh <version> <destdir>, result <destdir>/dxvk-<version>/{x64,x32}
(cd "$W/src" && ./package-release.sh build "$W/rel" --no-package) > "$W/build.log" 2>&1 || { tail -n 30 "$W/build.log" >&2; die "$L $desc does not build (log: $W/build.log)"; }
d=$OUT/$L; rm -rf "$d"
for a in x86_64-windows:x64 i386-windows:x86 i386-windows:x32; do
  s=$W/rel/$L-build/${a#*:}; [[ -d $s ]] || continue
  mkdir -p "$d/${a%%:*}"
  for f in "${dlls[@]}"; do cp "$s/$f.dll" "$d/${a%%:*}/" || die "$f.dll (${a#*:}) was not built"; done
done
for a in x86_64-windows i386-windows; do [[ -d $d/$a ]] || die "no $a build of $L"; done
# a DLL that is not a PE file of the right machine must never reach a package
for f in "$d"/x86_64-windows/*.dll "$d"/i386-windows/*.dll; do
  m=$(od -An -tx1 -j"$(( $(od -An -tu4 -j60 -N4 "$f") + 4 ))" -N2 "$f" | tr -d ' ')
  case $f in */x86_64-windows/*) [[ $m == 6486 ]] ;; *) [[ $m == 4c01 ]] ;; esac || die "$f is not a PE file for its folder (machine $m)"
done
echo "$commit $L ($desc, DelayOS build)" > "$d/version"
echo "==> $d ($desc)"
