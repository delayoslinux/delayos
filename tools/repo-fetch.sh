#!/usr/bin/env bash
# Takes packages out of the PUBLISHED DelayOS repository (GitHub Releases, docs/ko/packaging.md) instead
# of building them again. build.sh uses it on a fresh build machine for linux-delayos (+headers) and
# delayos-sb-general: a new machine then needs neither the hours of kernel compile nor the Secure
# Boot signing keys to rebuild an ISO around the kernel that is already published.
#
#   tools/repo-fetch.sh [--repo delayos] --version <name>          version in the repository ("" = not there)
#   tools/repo-fetch.sh [--repo delayos] --depends <name>          its dependencies, one per line
#   tools/repo-fetch.sh [--repo delayos] --dest DIR <name>...      download + verify, print the file paths
#
# Every package is checked twice: the SHA-256 of the repository database, and its detached PGP
# signature against the DelayOS repository key of this checkout (packages/delayos-keyring: the
# primary key must be the one in delayos-trusted). A file that is in DIR already and still passes
# is not downloaded again. Needs curl, bsdtar, gpg, sha256sum. Does not need root.
#
# Environment: DELAYOS_REPO_URL (default: the Server line of packages/delayos-mirrorlist).
set -euo pipefail
export LC_ALL=C LANG=C
# 하는 일: 이미 공개된 저장소에서 패키지를 내려받아요 (커널을 다시 빌드하지 않아도 되게).
# 부르는 곳: build.sh (새 빌드 PC에서 커널과 delayos-sb-general을 가져올 때).
# 참고: 이 머리말은 사용법으로 찍히는 줄 범위(sed -n 으로 $0 을 읽는 줄) 밖에 있어야 해서 여기에 있어요.

die() { printf '\e[1;31m==> ERROR:\e[0m %s\n' "$*" >&2; exit 1; }
msg() { printf '\e[1;36m==>\e[0m %s\n' "$*" >&2; }

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
ROOT="${DELAYOS_REPO_ROOT:-$(cd "$HERE/.." && pwd -P)}"
REPO=delayos MODE=fetch DEST="" NAMES=()
while (( $# )); do
  case $1 in
    --repo) REPO=${2:?}; shift 2 ;;
    --dest) DEST=${2:?}; shift 2 ;;
    --version) MODE=version; shift ;;
    --depends) MODE=depends; shift ;;
    -h|--help) sed -n '2,17p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) die "unknown option $1" ;;
    *) NAMES+=("$1"); shift ;;
  esac
done
(( ${#NAMES[@]} )) || die "no package name given"
for t in curl bsdtar gpg sha256sum; do command -v "$t" >/dev/null || die "$t is missing"; done

URL="${DELAYOS_REPO_URL:-}"
if [[ -z $URL ]]; then
  URL=$(sed -n 's/\r$//; s/^Server *= *//p' "$ROOT/packages/delayos-mirrorlist/delayos-mirrorlist" | head -n1)
  URL=${URL//\$repo/$REPO}
fi
[[ $URL == https://* || $URL == file://* ]] || die "no repository URL (packages/delayos-mirrorlist/delayos-mirrorlist)"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
get() { curl -fsSL --retry 3 --retry-delay 2 -o "$2" "$1"; }   # $1 = url, $2 = file

get "$URL/$REPO.db" "$TMP/db" || die "cannot download $URL/$REPO.db"
mkdir "$TMP/dbx"
bsdtar -xf "$TMP/db" -C "$TMP/dbx" 2>/dev/null || die "$REPO.db is not a pacman database"

# the desc file of a package, by exact name
desc_of() { # $1 = name
  local d
  for d in "$TMP/dbx"/*/desc; do
    [[ -f $d ]] || continue
    [[ "$(awk '/^%NAME%$/ {getline; print; exit}' "$d")" == "$1" ]] && { echo "$d"; return 0; }
  done
  return 1
}
field() { awk -v k="%$2%" '$0==k {f=1; next} f && /^$/ {exit} f {print}' "$1"; }   # $1 = desc, $2 = FIELD

case $MODE in
  version) d=$(desc_of "${NAMES[0]}") && field "$d" VERSION || true; exit 0 ;;
  depends) d=$(desc_of "${NAMES[0]}") && field "$d" DEPENDS || true; exit 0 ;;
esac

[[ -n $DEST ]] || die "--dest DIR is missing"
mkdir -p "$DEST"

# ---- the repository key of this checkout
KEYDIR="$ROOT/packages/delayos-keyring"
[[ -s $KEYDIR/delayos.gpg && -s $KEYDIR/delayos-trusted ]] || die "no repository key in packages/delayos-keyring: the packages cannot be verified"
export GNUPGHOME="$TMP/gnupg"
install -d -m700 "$GNUPGHOME"
gpg --batch --quiet --import "$KEYDIR/delayos.gpg" 2>/dev/null || die "cannot import packages/delayos-keyring/delayos.gpg"
mapfile -t TRUSTED < <(sed -e 's/\r$//' -e 's/:.*//' -e '/^$/d' "$KEYDIR/delayos-trusted")
(( ${#TRUSTED[@]} )) || die "packages/delayos-keyring/delayos-trusted is empty"

verify() { # $1 = package file, $2 = signature file, $3 = sha256 of the database
  local st primary t
  [[ "$(sha256sum "$1" | cut -d' ' -f1)" == "$3" ]] || return 1
  st=$(gpg --batch --status-fd 1 --verify "$2" "$1" 2>/dev/null) || return 1
  # VALIDSIG <fingerprint> ... <fingerprint of the primary key> (last field)
  primary=$(awk '$2=="VALIDSIG" {print $NF}' <<<"$st")
  for t in "${TRUSTED[@]}"; do [[ -n $primary && $primary == "$t" ]] && return 0; done
  return 1
}

for n in "${NAMES[@]}"; do
  d=$(desc_of "$n") || die "$n is not in [$REPO] ($URL)"
  f=$(field "$d" FILENAME); sum=$(field "$d" SHA256SUM); ver=$(field "$d" VERSION)
  [[ -n $f && -n $sum ]] || die "$n: incomplete database entry"
  if [[ -f $DEST/$f && -f $DEST/$f.sig ]] && verify "$DEST/$f" "$DEST/$f.sig" "$sum"; then
    msg "$n $ver: already in $DEST (verified)"
  else
    msg "$n $ver: downloading $f"
    get "$URL/$f" "$DEST/$f.part" || die "cannot download $URL/$f"
    get "$URL/$f.sig" "$DEST/$f.sig" || die "cannot download $URL/$f.sig"
    mv -f "$DEST/$f.part" "$DEST/$f"
    verify "$DEST/$f" "$DEST/$f.sig" "$sum" \
      || { rm -f "$DEST/$f" "$DEST/$f.sig"; die "$f: checksum or signature is wrong (not signed by the DelayOS repository key)"; }
    msg "$n $ver: verified (sha256 + DelayOS repository key)"
  fi
  printf '%s\n' "$DEST/$f"
done
