#!/bin/bash
# update-layers.sh: proton-delayos with the vkd3d-proton and DXVK that Valve's Proton branch pins today.
#
# Takes the published proton-delayos package, replaces the two translation layers with builds of the commits
# that a Proton branch (default experimental_11.0: what Proton Experimental ships) pins as submodules, and
# writes a package with the next pkgrel (3 -> 3.1 -> 3.2 ...). Everything else in the package stays byte for
# byte. No change upstream = no package, exit 0.
#
#   packages/proton-delayos/update-layers.sh [--ref BRANCH] [--out DIR] [--check] [--force]
#
#   --ref BRANCH   branch or tag of ValveSoftware/Proton whose pins are followed (default experimental_11.0)
#   --out DIR      work and result directory (default ./layers-out); about 5 GB while it runs
#   --check        only say what would change (no download of the package, no build)
#   --force        build and package even when the commits are the published ones
#   DELAYOS_PROTON_PACKAGE=/path/proton-delayos-*.pkg.tar.zst   start from this package instead of the published one
#
# Why Valve's pins and not upstream master: Valve moves them after its own testing, with the Wine these
# layers run on. Limit: the package's Wine stays the release tag's (11.0-3), so BRANCH must be an
# experimental branch of the SAME major version; a layer that needs a newer Wine would only show in a game.
# Nothing here starts a game: the checks are "it builds" and "the DLLs are PE files of the right machine".
# Not as root (makepkg). Needs what build-layer.sh needs, plus curl, python, libarchive, pacman.
# Result: DIR/proton-delayos-<version>-x86_64.pkg.tar.zst (only when something changed) and DIR/summary.txt.
# The package is unsigned; tools/repo-build.sh import + tools/repo-publish.sh put it online.
set -euo pipefail
# 하는 일: Valve Proton 브랜치가 고정한 vkd3d-proton/DXVK 커밋으로 proton-delayos 패키지를 새로 만들어요.
# 부르는 곳: .github/workflows/proton-layers.yml, 개발자가 직접.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
die() { echo "update-layers.sh: $*" >&2; exit 1; }
REF=experimental_11.0; OUT=$PWD/layers-out; CHECK=0; FORCE=0
while (( $# )); do
  case "$1" in
    --ref) REF=${2:?}; shift ;; --out) OUT=${2:?}; shift ;; --check) CHECK=1 ;; --force) FORCE=1 ;;
    -h|--help) sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) die "unknown option $1" ;;
  esac; shift
done
(( EUID )) || (( CHECK )) || die "run as a normal user (makepkg refuses root)"
OUT=$(realpath -m "$OUT"); mkdir -p "$OUT"
REPO=https://github.com/delayoslinux/delayos/releases/download/repo-delayos
api() { curl -fsSL -m 60 ${GITHUB_TOKEN:+-H "Authorization: Bearer $GITHUB_TOKEN"} -H 'Accept: application/vnd.github+json' "$1"; }

# 1. what Valve pins
declare -A want url
for l in vkd3d-proton dxvk; do
  j=$(api "https://api.github.com/repos/ValveSoftware/Proton/contents/$l?ref=$REF") || die "cannot read the $l pin of ValveSoftware/Proton@$REF"
  want[$l]=$(python3 -c 'import json,sys; print(json.load(sys.stdin)["sha"])' <<<"$j")
  url[$l]=$(python3 -c 'import json,sys; print(json.load(sys.stdin)["submodule_git_url"])' <<<"$j")
  [[ ${want[$l]} =~ ^[0-9a-f]{40}$ ]] || die "$l pin of $REF is not a commit: ${want[$l]}"
  case ${url[$l]} in https://github.com/HansKristian-Work/vkd3d-proton*|https://github.com/doitsujin/dxvk*|https://github.com/ValveSoftware/*) ;; *) die "$l comes from an unexpected repository: ${url[$l]}" ;; esac
done

# 2. what is published (the database names the file; the package's version files name the commits)
curl -fsSL -m 120 -o "$OUT/delayos.db" "$REPO/delayos.db" || die "cannot read the [delayos] database"
desc=$(bsdtar -xOf "$OUT/delayos.db" 'proton-delayos-[0-9]*/desc')
field() { awk -v k="%$1%" '$0==k{getline v; print v}' <<<"$desc"; }
pubver=$(field VERSION); pubfile=$(field FILENAME); pubsum=$(field SHA256SUM)
[[ -n $pubver && -n $pubfile ]] || die "proton-delayos is not in the [delayos] database"
PKG=${DELAYOS_PROTON_PACKAGE:-}
declare -A have
if [[ -z $PKG && $CHECK == 1 && -z ${GITHUB_ACTIONS:-} ]]; then
  echo "published: proton-delayos $pubver"; for l in vkd3d-proton dxvk; do echo "$REF pins $l ${want[$l]}"; done
  echo "(--check without DELAYOS_PROTON_PACKAGE: the published commits are inside the 430 MB package, not read)"; exit 0
fi
if [[ -z $PKG ]]; then
  mkdir -p "$OUT/dl"; PKG=$OUT/dl/$pubfile
  if [[ ! -f $PKG ]] || ! sha256sum "$PKG" | grep -q "^$pubsum "; then
    curl -fsSL -m 1800 -o "$PKG" "$REPO/${pubfile//:/.}" || die "cannot download $pubfile"
    sha256sum "$PKG" | grep -q "^$pubsum " || die "$pubfile does not match the database's SHA-256"
  fi
fi
T=usr/share/steam/compatibilitytools.d/proton-delayos
for l in vkd3d-proton dxvk; do have[$l]=$(bsdtar -xOf "$PKG" "$T/files/lib/wine/$l/version" | awk '{print $1; exit}'); done
changed=()   # (filled in this shell: a "{ ...; } | tee" would fill it in a subshell and lose it)
echo "proton-delayos $pubver (published), pins of ValveSoftware/Proton@$REF:" > "$OUT/summary.txt"
for l in vkd3d-proton dxvk; do
  if [[ ${have[$l]} == "${want[$l]}" ]]; then echo "  $l ${have[$l]:0:12} is current"
  else echo "  $l ${have[$l]:0:12} -> ${want[$l]:0:12}"; changed+=("$l"); fi
done >> "$OUT/summary.txt"
cat "$OUT/summary.txt"
(( FORCE )) && changed=(vkd3d-proton dxvk)
if (( ${#changed[@]} == 0 )); then echo "Nothing to do." | tee -a "$OUT/summary.txt"; exit 0; fi
(( CHECK )) && exit 0

# 3. build what changed
for l in "${changed[@]}"; do LAYER_URL=${url[$l]} bash "$HERE/build-layer.sh" "$l" "${want[$l]}" "$OUT/build"; done

# 4. the same package with the new layers and the next pkgrel: <PKGBUILD's pkgrel>[.N]
base=$(sed -n 's/^pkgrel=\${DELAYOS_PROTON_PKGREL:-\([0-9]*\)}.*/\1/p' "$HERE/PKGBUILD"); [[ -n $base ]] || die "cannot read pkgrel from PKGBUILD"
cur=${pubver##*-}; n=0
[[ $cur == "$base" ]] && n=1
[[ $cur == "$base".* ]] && n=$(( ${cur#*.} + 1 ))
rel=$base; (( n )) && rel=$base.$n
rm -rf "$OUT/pkg"; mkdir -p "$OUT/pkg"; cp "$HERE/PKGBUILD" "$OUT/pkg/"
env=(DELAYOS_PROTON_PACKAGE="$PKG" DELAYOS_PROTON_PKGREL="$rel" PKGDEST="$OUT" PKGEXT=.pkg.tar.zst)
for l in "${changed[@]}"; do case $l in vkd3d-proton) env+=(DELAYOS_PROTON_VKD3D="$OUT/build/$l") ;; dxvk) env+=(DELAYOS_PROTON_DXVK="$OUT/build/$l") ;; esac; done
(cd "$OUT/pkg" && env "${env[@]}" makepkg -f -d --noconfirm) > "$OUT/makepkg.log" 2>&1 || { tail -n 20 "$OUT/makepkg.log" >&2; die "makepkg failed"; }
new=$(ls "$OUT"/proton-delayos-*-"$rel"-x86_64.pkg.tar.zst)
[[ $new != "$PKG" ]] || die "the new package has the published version ($pubver)"

# 5. the new package must differ from the old one in the layers only
# (.MTREE has every file's SHA-256 and every link's target)
mt() { bsdtar -xOf "$1" .MTREE | zcat | awk '$1 ~ /^\.\//{o=$1; for(i=2;i<=NF;i++) if($i ~ /^(sha256digest|link)=/) o=o" "$i; print o}' | sort; }
mt "$PKG" > "$OUT/old.list"; mt "$new" > "$OUT/new.list"
other=$(diff "$OUT/old.list" "$OUT/new.list" | grep '^[<>]' | awk '{print $2}' | sort -u | grep -v -E "^\./(\.BUILDINFO|\.PKGINFO|$T/delayos-build\.txt|$T/files/lib/wine/(vkd3d-proton|dxvk)/(version|(x86_64|i386)-windows/(d3d8|d3d9|d3d10core|d3d11|d3d12|d3d12core|dxgi)\.dll))$" || true)
[[ -z $other ]] || die "files outside the layers changed: $(tr '\n' ' ' <<<"$other")"
[[ $(wc -l < "$OUT/old.list") == $(wc -l < "$OUT/new.list") ]] || die "the file count changed"
for l in vkd3d-proton dxvk; do
  [[ $(bsdtar -xOf "$new" "$T/files/lib/wine/$l/version" | awk '{print $1; exit}') == "${want[$l]}" ]] || { [[ " ${changed[*]} " != *" $l "* ]] || die "$l in the new package is not ${want[$l]}"; }
done
rm -rf "$OUT/pkg" "$OUT/build"/work-*/rel "$OUT"/old.list "$OUT"/new.list
echo "Built $(basename "$new") ($(du -h "$new" | cut -f1)): ${changed[*]}" | tee -a "$OUT/summary.txt"
