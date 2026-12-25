#!/usr/bin/env bash
# Invoked by build-windows.ps1. Use positional arguments for Windows paths, including quotes.
set -euo pipefail
src=$1
shift
[[ $src == /* && -f $src/build.sh && -f $src/profile/profiledef.sh ]] || exit 2

# Keep package caches in build.sh's usual WORK. A fresh source and out directory
# prevent a failed build from copying an old ISO or overwriting another checkout.
stage=$(mktemp -d /var/tmp/delayos-wsl.XXXXXXXX)
trap 'rm -rf --one-file-system -- "$stage"' EXIT
tar -C "$src" --exclude=./.git --exclude=./work --exclude=./out --exclude=./out-personal \
    --exclude=./delayos-keys --exclude=./keys -cf - . | tar -C "$stage" -xf -
cd "$stage"
sed -i 's/\r$//' build.sh aur-packages.txt
echo '==> Initialising pacman keys'
pacman-key --init
pacman-key --populate archlinux
OUT="$stage/out" bash ./build.sh "$@"

shopt -s nullglob
sums=(out/*.iso.sha256)
(( ${#sums[@]} == 1 )) || { echo "Expected exactly one new ISO checksum" >&2; exit 1; }
sum=${sums[0]##*/}
iso=${sum%.sha256}
[[ -s out/$iso ]]
(cd out && sha256sum -c -- "$sum")
mkdir -p -- "$src/out"
cp -- "out/$iso" "out/$sum" "$src/out/"
(cd "$src/out" && sha256sum -c -- "$sum")
