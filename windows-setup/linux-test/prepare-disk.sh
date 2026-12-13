#!/bin/bash
# Test VM only (/dev/sda is the empty virtual disk): imitate what DelayOS-Setup.exe leaves on a
# Windows PC. ESP | MSR | "C:" (NTFS) | free 26 GiB | DELAYSETUP 6 GiB (ISO files, plan) | WinRE
set -eu
D=/dev/sda
[[ $(lsblk -dno SIZE -b $D) -gt 60000000000 ]] || { echo "unexpected disk"; exit 1; }
findmnt -S ${D}1 >/dev/null 2>&1 && { echo "already prepared?"; exit 1; } || true
MiB=1048576; GiB=$((1024*MiB))
c_start=$((117*MiB)); c_size=$((30*GiB)); root_start=$((c_start+c_size)); root_end=$((root_start+26*GiB))
st_off=$root_end; st_size=$((6*GiB)); re_off=$((st_off+st_size)); re_size=$((750*MiB))
s() { echo $(( $1 / 512 )); }
wipefs -qa $D
sfdisk -q $D <<EOF
label: gpt
start=$(s $MiB), size=$(s $((100*MiB))), type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B, name="EFI system partition"
start=$(s $((101*MiB))), size=$(s $((16*MiB))), type=E3C9E316-0B5C-4DB8-817D-F92DF00215AE, name="Microsoft reserved partition"
start=$(s $c_start), size=$(s $c_size), type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name="Basic data partition"
start=$(s $st_off), size=$(s $st_size), type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, name="Basic data partition"
start=$(s $re_off), size=$(s $re_size), type=DE94BBA4-06D1-4D40-A16A-BFD50179D6AC, name="Basic data partition"
EOF
partprobe $D; udevadm settle
mkfs.fat -F 32 -n SYSTEM ${D}1 >/dev/null
mkdir -p /tmp/esp && mount -t vfat ${D}1 /tmp/esp && mkdir -p /tmp/esp/EFI/Microsoft/Boot /tmp/esp/EFI/Boot && echo fake > /tmp/esp/EFI/Microsoft/Boot/bootmgfw.efi && cp /tmp/esp/EFI/Microsoft/Boot/bootmgfw.efi /tmp/esp/EFI/Boot/bootx64.efi && umount /tmp/esp
command -v mkfs.ntfs >/dev/null && mkfs.ntfs -Q -L Windows ${D}3 >/dev/null || echo "no mkfs.ntfs: C: left unformatted"
mkfs.fat -F 32 -n DELAYSETUP ${D}4 >/dev/null
mkdir -p /tmp/stg && mount -t vfat ${D}4 /tmp/stg
cp -r /run/archiso/bootmnt/. /tmp/stg/
ARGS="delay.autoinstall=1 delay.autoinstall.mode=${MODE:-minimal} delay.autoinstall.target=beside-windows delay.autoinstall.lang=ko_KR.UTF-8 systemd.wants=delay-autoinstall.service"
# what BootFiles.PatchGrubCfg does
sed -i -E "/^\s*linux\s.*archisobasedir=/ s|\$| $ARGS|" /tmp/stg/EFI/DelayOS/grub.cfg
grep -c "delay.autoinstall=1" /tmp/stg/EFI/DelayOS/grub.cfg
cat > /tmp/stg/delayos-autoinstall.conf <<EOF
# test VM imitation of DelayOS-Setup.exe
DELAYOS_AUTOINSTALL=1
MODE=${MODE:-minimal}
TARGET=beside-windows
STAGING_PARTUUID=$(blkid -s PARTUUID -o value ${D}4)
DISK_GUID=$(sfdisk --json $D | python3 -c 'import json,sys; print(json.load(sys.stdin)["partitiontable"]["id"].lower())')
DISK_SIZE=$(blockdev --getsize64 $D)
ROOT_START=$root_start
ROOT_END=$root_end
ROOT_MIN_BYTES=$((26*GiB))
STAGING_OFFSET=$st_off
STAGING_SIZE=$st_size
LANG=ko_KR.UTF-8
TIMEZONE=Asia/Seoul
HOSTNAME=delayos-pc
SETUP_VERSION=test
CREATED=$(date -u +%Y-%m-%dT%H:%M:%SZ)
EOF
sync
cat /tmp/stg/delayos-autoinstall.conf
sfdisk --json $D > /tmp/table.json
lsblk -o NAME,SIZE,FSTYPE,LABEL,PARTUUID $D
