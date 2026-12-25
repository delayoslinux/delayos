#!/usr/bin/env bash
set -euo pipefail
# Remaster a matching, pre-validated DelayOS seed and preserve both boot catalogs.
trial=$1
tag=$2
m="$PWD/$tag"
[[ $tag =~ ^[a-zA-Z0-9_-]+$ && ! -e "$m" ]]
stage=${STAGE:?set STAGE to the prepared tree}
export STAGE
flavor=${FLAVOR:-ko}
[[ $flavor = ko || $flavor = global ]]
iso=${SEED:?set SEED to a signed DelayOS image of this flavor}
esp=${ESP:?set ESP to the matching FAT image from the Secure Boot build}
[[ -s $iso && -s $esp ]]
old=$(blkid -o value -s UUID "$iso")
[[ $old =~ ^[0-9]{4}(-[0-9]{2}){6}$ ]]
day=$(date -u -d "${ISO_DATE:?set ISO_DATE to YYYY-MM-DD}" +%F)
new=$day-04-00-00-00
old_day=${old:0:10}
version=${day//-/.}
[[ $old != "$new" ]]
mkdir -p "$m"/{iso/arch/{boot/x86_64,x86_64},iso/boot,iso/delayos}
for path in EFI/DelayOS/grub.cfg boot/grub/grub.cfg boot/grub/loopback.cfg boot/syslinux/archiso_sys-linux.cfg boot/syslinux/archiso_pxe-linux.cfg boot/syslinux/archiso_head.cfg;do
 mkdir -p "$m/iso/$(dirname "$path")"
 xorriso -no_rc -report_about SORRY -abort_on FAILURE -osirrox on -indev "$iso" -extract "/$path" "$m/iso/$path" >/dev/null 2>&1
 chmod u+w "$m/iso/$path"
 sed -i "s/$old/$new/g;s/${old_day//-/[.]}/$version/g" "$m/iso/$path"
done
# Older seeds left safe graphics without a video handoff inside the nested
# menu. Keep the current GOP mode so simpledrm uses the displayed resolution.
grub="$m/iso/EFI/DelayOS/grub.cfg"
grep -q -- '--id delayos-safe {' "$grub"
if ! grep -A1 -- '--id delayos-safe {' "$grub" | grep -q 'set gfxpayload=keep'; then
    sed -i '/--id delayos-safe {/a\        set gfxpayload=keep' "$grub"
fi
# Older safe entries have no quiet splash. Reapply it once on both boot paths.
# The EFI stub must select the framebuffer mode again after the GRUB menu.
# Keep text VTs 2 onward available for maintenance.
for cfg in "$grub" "$m/iso/boot/syslinux/archiso_sys-linux.cfg"; do
    grep -Eq '^[[:space:]]*(linux|APPEND) .* nomodeset( |$)' "$cfg"
    if ! grep -Eq ' nomodeset( .*)? fbcon=vc:2-63( |$)' "$cfg"; then
        sed -i '/ nomodeset/ {
            / quiet /!s/ systemd.show_status=/ quiet splash plymouth.use-simpledrm systemd.show_status=/
            s/ nomodeset/ nomodeset fbcon=vc:2-63/
        }' "$cfg"
    fi
done
if ! grep -q ' nomodeset .*video=efifb:1024x768' "$grub"; then
    sed -i '/ nomodeset/s/ nomodeset/ nomodeset video=efifb:1024x768/' "$grub"
fi
# Esc, safe graphics and the alternate language stay available. The hidden
# BIOS menu should not display a second logo or change video modes.
sed -i -e 's/^UI vesamenu\.c32$/UI menu.c32/' -e '/^MENU BACKGROUND /d' \
    -e 's/^MENU VSHIFT .*/MENU VSHIFT 2/' -e 's/^MENU TABMSGROW .*/MENU TABMSGROW 16/' \
    -e 's/^MENU CMDLINEROW .*/MENU CMDLINEROW 16/' -e 's/^MENU HELPMSGROW .*/MENU HELPMSGROW 18/' \
    -e 's/^MENU HELPMSGENDROW .*/MENU HELPMSGENDROW 22/' "$m/iso/boot/syslinux/archiso_head.cfg"
grep -q '^UI menu.c32$' "$m/iso/boot/syslinux/archiso_head.cfg"
grep -q "$new" "$m/iso/EFI/DelayOS/grub.cfg"
touch "$m/iso/boot/$new.uuid"
echo "$version-$flavor" >"$m/iso/arch/version"
echo 'DelayOS read-only compact media 1' >"$m/iso/delayos/compact-v1"
cp "$trial/SHA256SUMS" "$m/iso/delayos/media.sha256"
# Make the offline index visible to Windows Setup before the live mounts.
mkdir -p "$m/iso/delayos/pkgs"
cp "$stage/pkgs/"{delayos-medium.db,install.list} "$m/iso/delayos/pkgs/"
cp "$stage/boot/vmlinuz-linux-delayos" ready/initramfs-linux-delayos.img "$m/iso/arch/boot/x86_64/"
python -IB - <<'PY' >"$m/iso/arch/pkglist.x86_64.txt"
import os
from pathlib import Path
rows=[]
for p in (Path(os.environ['STAGE'])/'tree/var/lib/pacman/local').glob('*/desc'):
 f=p.read_text().splitlines();rows.append(f[f.index('%NAME%')+1]+' '+f[f.index('%VERSION%')+1])
print('\n'.join(sorted(rows)))
PY
grep -Eqx 'linux-delayos 7\.4\.[0-9]+-[0-9]+' "$m/iso/arch/pkglist.x86_64.txt"
# Keep the GRUB, shim and MokManager binaries unchanged in EFI and on the USB filesystem.
cp "$esp" "$m/esp.img"
chmod u+w "$m/esp.img"
mcopy -o -i "$m/esp.img" "$m/iso/EFI/DelayOS/grub.cfg" ::/EFI/DelayOS/grub.cfg
mtype -i "$m/esp.img" ::/EFI/DelayOS/grub.cfg |cmp - "$m/iso/EFI/DelayOS/grub.cfg"
test -s "$trial/outer/delayos.media"
mksquashfs "$trial/outer" "$m/iso/arch/x86_64/airootfs.sfs" -noappend -noD -noF -no-fragments -no-sparse -b 128K -processors 3 -mem 192M -no-progress -all-root -root-mode 0555 >"$m/outer.log"
(cd "$m/iso/arch/x86_64" && sha512sum airootfs.sfs >airootfs.sha512)
dest="$m/delayos-$version-$flavor-7.4-gaming-x86_64.iso"
maps=()
while IFS= read -r f;do maps+=(-map "$m/iso/$f" "/$f");done < <(cd "$m/iso";find . -type f -printf '%P\n'|sort)
xorriso -no_rc -report_about WARNING -abort_on FAILURE -indev "$iso" -outdev "$dest" \
 -rm_r /delayos -- -rm "/boot/$old.uuid" -- -overwrite on "${maps[@]}" \
 -boot_image any replay -append_partition 2 C12A7328-F81F-11D2-BA4B-00A0C93EC93B "$m/esp.img" \
 -volume_date uuid "${new//-/}" -commit >"$m/build.log" 2>&1 || { tail -8 "$m/build.log";exit 1; }
stat -c '%s %n' "$dest"
if (( $(stat -c %s "$dest") > 2000000000 )); then
    echo 'Compact release exceeds 2,000,000,000 bytes.' >&2
    exit 1
fi
test "$(blkid -o value -s UUID "$dest")" = "$new"
xorriso -no_rc -report_about SORRY -indev "$dest" -report_el_torito plain >"$m/catalog" 2>&1
grep 'El Torito boot img' "$m/catalog"
grep -q BIOS "$m/catalog";grep -q UEFI "$m/catalog"
(cd "$m" && sha256sum ./*.iso >SHA256SUMS)
date
