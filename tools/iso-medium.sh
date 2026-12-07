#!/usr/bin/env bash
# Adds a folder to a DelayOS ISO as /delayos: what the medium carries next to the live image
# (packages of profile/packages-medium.x86_64, the recovery environment; see
# profile/airootfs/usr/lib/delayos/delay-medium). Run by build.sh right after mkarchiso, before
# tools/iso-secureboot.sh. Can also check a finished ISO.
#
#   tools/iso-medium.sh --iso IN.iso --out OUT.iso --dir DIR     DIR/* becomes /delayos/* on the ISO
#   tools/iso-medium.sh --check ISO                              exit 1 when a file is 4 GiB or larger
#
# Everything else, including the El Torito BIOS/UEFI images and the partition layout, is replayed
# 1:1; the volume UUID (archisosearchuuid of the boot entries) and the label stay the same.
#
# --check: an ISO tool that copies the files to a FAT32 stick (Rufus "ISO mode") cannot store a
# file of 4 GiB or more; it then makes an NTFS stick with a chain loader instead, which many PCs
# do not start (docs/ko/secure-boot.md). It also prints the largest files.
set -euo pipefail
# 하는 일: ISO에 /delayos 폴더(추가 패키지, 복구 환경)를 넣고, 4 GiB 이상인 파일이 없는지 검사해요.
# 부르는 곳: build.sh (mkarchiso 직후).
# 참고: 이 머리말은 사용법으로 찍히는 줄 범위(sed -n 으로 $0 을 읽는 줄) 밖에 있어야 해서 여기에 있어요.

log()  { printf '\e[1;36m==>\e[0m %s\n' "$*"; }
warn() { printf '\e[1;33m==> WARNING:\e[0m %s\n' "$*" >&2; }
die()  { printf '\e[1;31m==> ERROR:\e[0m %s\n' "$*" >&2; exit 1; }

IN="" OUT="" DIR="" CHECK=""
while (( $# )); do
  case $1 in
    --iso) IN=${2:-}; shift 2 ;;
    --out) OUT=${2:-}; shift 2 ;;
    --dir) DIR=${2:-}; shift 2 ;;
    --check) CHECK=${2:-}; shift 2 ;;
    -h|--help) sed -n '2,16p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) die "unknown argument: $1" ;;
  esac
done
for t in xorriso blkid; do command -v "$t" >/dev/null || die "$t is missing (pacman -S libisoburn util-linux)"; done

FAT_MAX=4294967295          # largest file FAT32 can hold (4 GiB - 1)
WARN_AT=4187593113          # 3.9 GiB: time to move something to profile/packages-medium.x86_64

# "size path" of every file of an ISO, largest first
iso_files() {
  xorriso -no_rc -report_about SORRY -indev "$1" -find / -type f -exec lsdl -- 2>/dev/null \
    | awk '{ s = $5; sub(/^([^ ]+ +){8}/, ""); gsub(/^'\''|'\''$/, ""); print s, $0 }' | sort -rn
}

check_iso() {
  local iso=$1 list big
  list=$(iso_files "$iso")
  [[ -n $list ]] || die "cannot list the files of $iso"
  log "Largest files on $(basename "$iso"):"
  head -n 6 <<<"$list" | awk '{ s = $1; $1 = ""; printf "      %8.1f MiB %s\n", s / 1048576, $0 }'
  big=$(awk -v m="$FAT_MAX" '$1 > m' <<<"$list")
  if [[ -n $big ]]; then
    awk '{ s = $1; $1 = ""; printf "      TOO LARGE FOR FAT32: %.2f GiB %s\n", s / 1073741824, $0 }' <<<"$big" >&2
    return 1
  fi
  awk -v m="$WARN_AT" '$1 > m { s = $1; $1 = ""; printf "\033[1;33m==> WARNING:\033[0m%s is %.2f GiB: close to the 4 GiB limit of FAT32, move packages to profile/packages-medium.x86_64\n", $0, s / 1073741824 }' <<<"$list" >&2
  return 0
}

if [[ -n $CHECK ]]; then
  [[ -f $CHECK ]] || die "--check: no such file: $CHECK"
  check_iso "$CHECK" || die "$CHECK has a file of 4 GiB or more: a stick made by copying the files (Rufus ISO mode) would not be FAT32"
  log "Every file is under 4 GiB: file-copy tools (Rufus ISO mode) can make a FAT32 stick"
  exit 0
fi

[[ -f $IN ]] || die "--iso: no such file: $IN"
[[ -n $OUT && $OUT != "$IN" ]] || die "--out must be a new file"
[[ -d $DIR ]] || die "--dir: no such folder: $DIR"
if find "$DIR" -type l | grep -q .; then die "$DIR contains symbolic links: FAT32 cannot hold them"; fi
big=$(find "$DIR" -type f -size +4294967295c)
[[ -z $big ]] || die "too large for FAT32: $big"
# names FAT32 cannot hold would be changed by the copying tool and then not be found
bad=$(find "$DIR" -name '*[:"*?<>|\\]*' -print -quit)
[[ -z $bad ]] || die "$bad: this name cannot be stored on FAT32"

UUID="$(blkid -o value -s UUID "$IN")"
LABEL="$(blkid -o value -s LABEL "$IN")"
[[ $UUID =~ ^[0-9]{4}(-[0-9]{2}){6}$ ]] || die "cannot read the ISO 9660 UUID of $IN (got '$UUID')"
rm=()
if xorriso -no_rc -report_about SORRY -indev "$IN" -find /delayos -maxdepth 0 2>/dev/null | grep -q .; then
  rm=(-rm_r /delayos --)
fi
log "Adding /delayos to $(basename "$IN") ($(du -sh "$DIR" | cut -f1): $(ls "$DIR" | tr '\n' ' '))"
rm -f "$OUT"
xorriso -no_rc -report_about WARNING \
  -indev "$IN" -outdev "$OUT" \
  -volume_date uuid "${UUID//-/}" \
  "${rm[@]}" \
  -map "$DIR" /delayos \
  -chown_r 0 /delayos -- -chgrp_r 0 /delayos -- \
  -boot_image any replay \
  -commit || { rm -f "$OUT"; die "xorriso failed"; }

[[ "$(blkid -o value -s UUID "$OUT")" == "$UUID" ]] || die "the new ISO has another UUID: it would not find itself at boot"
[[ "$(blkid -o value -s LABEL "$OUT")" == "$LABEL" ]] || die "the new ISO has another label"
rin=$(xorriso -no_rc -report_about SORRY -indev "$IN" -report_el_torito plain 2>/dev/null)
rout=$(xorriso -no_rc -report_about SORRY -indev "$OUT" -report_el_torito plain 2>/dev/null)
for kind in BIOS UEFI; do
  if grep -q "$kind" <<<"$rin"; then
    grep -q "$kind" <<<"$rout" || die "the new ISO lost its El Torito $kind boot image"
  fi
done
log "/delayos added"
