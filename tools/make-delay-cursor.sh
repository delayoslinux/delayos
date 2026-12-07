#!/bin/bash
# 하는 일: SVG 원본에서 Delay Cursor 마우스 포인터 테마를 만들어요.
# 부르는 곳: tools/content-generate.sh, tools/repo-build.sh (빌드 때).
# Builds the Delay Cursor theme (the default mouse pointers of DelayOS) from its SVG sources:
#   assets-src/cursors/delay-cursor/<name>.svg   one file per pointer shape (original DelayOS artwork)
#   assets-src/cursors/delay-cursor/aliases.txt  every other cursor name -> one of those shapes
# into <airootfs>/usr/share/icons/Delay-Cursor (Xcursor files + symlinks + index.theme).
# build.sh runs it before the content packages are built (delayos-shell ships the result); it needs
# rsvg-convert (librsvg) and xcursorgen (xorg-xcursorgen).
#
# Usage: tools/make-delay-cursor.sh [<airootfs>]      (default: profile/airootfs)
#
# Sizes: the nominal sizes 24 32 48 64 96 (Settings > 마우스 포인터 > size, and 200 % scaling picks the
# double size). The design grid is 32 units = the nominal size; the SVG canvas has 4 units of room on
# every side for the glow, so an image is 1.25 x the nominal size (24 -> 30 px) and nothing is clipped.
# Hotspots are written in each SVG ("Hotspot: x,y" in design units). An SVG with a group id="spin"
# (로딩 / 백그라운드 작업) becomes an animated cursor: 24 frames of 15 degrees, 40 ms each.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
SRC="$ROOT/assets-src/cursors/delay-cursor"
AIROOTFS="${1:-$ROOT/profile/airootfs}"
OUT="$AIROOTFS/usr/share/icons/Delay-Cursor"
SIZES=(24 32 48 64 96)
FRAMES=24 STEP=15 DELAY=40

die() { printf 'make-delay-cursor: %s\n' "$*" >&2; exit 1; }
[[ -f $SRC/aliases.txt ]] || die "$SRC is missing (assets-src/cursors/delay-cursor)"
command -v rsvg-convert >/dev/null || die "rsvg-convert is missing (pacman -S librsvg)"
command -v xcursorgen >/dev/null || die "xcursorgen is missing (pacman -S xorg-xcursorgen)"

tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
rm -rf "$OUT"; mkdir -p "$OUT/cursors"

shapes=0
for svg in "$SRC"/*.svg; do
  name=$(basename "$svg" .svg)
  hot=$(grep -o 'Hotspot: [0-9.]*,[0-9.]*' "$svg" | head -n1) || die "$name.svg: no 'Hotspot: x,y' comment"
  hot=${hot#Hotspot: }; hx=${hot%,*}; hy=${hot#*,}
  frames=1; grep -q 'id="spin"' "$svg" && frames=$FRAMES
  cfg="$tmp/$name.cfg"; : > "$cfg"
  for f in $(seq 0 $((frames - 1))); do
    src=$svg
    if (( frames > 1 )); then
      src="$tmp/$name-f$f.svg"
      sed "s/id=\"spin\" transform=\"rotate(0 /id=\"spin\" transform=\"rotate($((f * STEP)) /" "$svg" > "$src"
    fi
    for n in "${SIZES[@]}"; do
      px=$((n * 40 / 32))
      png="$tmp/$name-$n-$f.png"
      rsvg-convert -w "$px" -h "$px" -o "$png" "$src"
      read -r x y < <(awk -v x="$hx" -v y="$hy" -v n="$n" 'BEGIN { printf "%d %d\n", (x + 4) * n / 32 + .5, (y + 4) * n / 32 + .5 }')
      if (( frames > 1 )); then echo "$n $x $y $png $DELAY"; else echo "$n $x $y $png"; fi >> "$cfg"
    done
  done
  sort -n -s -k1,1 "$cfg" > "$cfg.sorted"       # xcursorgen: the frames of one size together, in order
  xcursorgen "$cfg.sorted" "$OUT/cursors/$name"
  shapes=$((shapes + 1))
done
(( shapes )) || die "no SVG in $SRC"

links=0
while read -r alias target _; do
  [[ -z $alias || $alias == \#* ]] && continue
  [[ -e $OUT/cursors/$target ]] || die "aliases.txt: $alias -> $target, but there is no $target.svg"
  [[ -e $OUT/cursors/$alias ]] && die "aliases.txt: $alias is a shape or listed twice"
  ln -s "$target" "$OUT/cursors/$alias"
  links=$((links + 1))
done < "$SRC/aliases.txt"

cat > "$OUT/index.theme" <<'EOF'
[Icon Theme]
Name=Delay Cursor
Comment=DelayOS mouse pointers (original artwork, GPL-3.0-or-later)
Inherits=breeze_cursors
EOF
echo "make-delay-cursor: $shapes shapes, $links aliases -> $OUT"
