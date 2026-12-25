#!/usr/bin/env bash
# Build on Arch with gcc, libdrm, freetype2 and noto-fonts-cjk. Uses the existing libdrm runtime.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dest=${1:?recovery root}
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
font=/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc
data="$dest/usr/share/delayos-re"
test -s "$font"
cxx=(g++ -std=c++17 -Wall -Wextra -Os -fstack-protector-strong -D_FORTIFY_SOURCE=3 -Wl,-z,relro,-z,now)
"${cxx[@]}" -I/usr/include/freetype2 "$here/font.cpp" -lfreetype -o "$tmp/font"
"${cxx[@]}" -s "$here/ui.cpp" -I/usr/include/libdrm -ldrm -o "$tmp/delay-recovery-ui"
mkdir -p "$data"
"$tmp/font" "$font" "$here/ui.cpp" "$here/../profile/airootfs/usr/local/bin/delay-recovery" \
  "$here/../../profile/airootfs/usr/share/delayos/apps/common/delay-sysfiles" >"$tmp/glyphs"
install -Dm644 "$tmp/glyphs" "$data/glyphs"
install -Dm644 /usr/share/licenses/noto-fonts-cjk/LICENSE "$data/OFL.txt"
install -Dm755 "$tmp/delay-recovery-ui" "$dest/usr/local/bin/delay-recovery-ui"
