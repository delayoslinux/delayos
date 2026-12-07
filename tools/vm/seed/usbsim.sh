#!/bin/bash
# Makes raw disk images that look like USB sticks written from a DelayOS ISO, for boot tests in a VM
# (run as root in the build VM; attach the result with tools/vm/raw2vmdk.ps1 + testvm.ps1 -Stick).
#
#   usbsim.sh fat32 <iso> <out.img> [mbr|gpt]   what Rufus "ISO mode" does: one FAT32 partition, the
#                                               files of the ISO copied onto it (label = ISO label cut
#                                               to 11 characters, upper case). mbr (default) also gets
#                                               syslinux, so that the stick starts on BIOS like a
#                                               Rufus "BIOS or UEFI" stick. Fails when a file is 4 GiB
#                                               or larger: Rufus would use NTFS + UEFI:NTFS then.
#   usbsim.sh dd <iso> <out.img>                Rufus "DD mode" / dd / balenaEtcher: the ISO bytes
#   usbsim.sh ventoy <iso> <out.img> [secure]   a Ventoy stick (needs the unpacked ventoy release in
#                                               $VENTOY_DIR) with the ISO copied onto it
set -euo pipefail
die() { echo "usbsim: $*" >&2; exit 1; }
# 하는 일: ISO로 USB 스틱처럼 보이는 raw 디스크 이미지를 만들어요 (부팅 테스트용).
# 부르는 곳: 개발자가 빌드 VM에서 root로 직접 실행해요 (그다음 tools/vm/raw2vmdk.ps1).
# 참고: 이 머리말은 사용법으로 찍히는 줄 범위(sed -n 으로 $0 을 읽는 줄) 밖에 있어야 해서 여기에 있어요.
mode=${1:-}; iso=${2:-}; out=${3:-}; opt=${4:-}
[[ -f $iso && -n $out ]] || { sed -n '2,15p' "$0"; exit 2; }
isosize=$(stat -c %s "$iso")
cleanup() { mountpoint -q /mnt/usbsim-iso && umount /mnt/usbsim-iso; mountpoint -q /mnt/usbsim-dst && umount /mnt/usbsim-dst; [[ -n ${loop:-} ]] && losetup -d "$loop" 2>/dev/null; return 0; }
trap cleanup EXIT
mkdir -p /mnt/usbsim-iso /mnt/usbsim-dst

case $mode in
  dd)
    # a stick is larger than the image: pad to the next GiB
    cp --sparse=always "$iso" "$out"
    truncate -s $(( (isosize / 1073741824 + 2) * 1073741824 )) "$out"
    ;;
  fat32)
    scheme=${opt:-mbr}
    mount -o loop,ro "$iso" /mnt/usbsim-iso
    big=$(find /mnt/usbsim-iso -type f -size +4294967295c)
    [[ -z $big ]] || die "4 GiB or larger, FAT32 cannot hold it (Rufus would switch to NTFS + UEFI:NTFS): $big"
    rm -f "$out"; truncate -s $(( (isosize / 1073741824 + 2) * 1073741824 )) "$out"
    if [[ $scheme == gpt ]]; then
      sgdisk -Z "$out" >/dev/null 2>&1 || true
      sgdisk -n 1:2048:0 -t 1:0700 -c 1:"Main Data Partition" "$out" >/dev/null     # Rufus GPT: Microsoft basic data
    else
      printf 'label: dos\nstart=2048, type=c, bootable\n' | sfdisk -q "$out"
    fi
    loop=$(losetup --find --show --partscan "$out")
    label=$(blkid -o value -s LABEL "$iso"); label=${label^^}; label=${label:0:11}
    mkfs.fat -F 32 -n "$label" "${loop}p1" >/dev/null
    # mtools, not a mount: after build.sh upgraded the live system's kernel package, the running
    # kernel of the build VM can no longer load the vfat module
    ( cd /mnt/usbsim-iso && MTOOLS_SKIP_CHECK=1 mcopy -s -Q -i "${loop}p1" ./* ::/ )
    if [[ $scheme == mbr ]] && command -v syslinux >/dev/null && [[ -d /mnt/usbsim-iso/boot/syslinux ]]; then
      # Rufus installs the syslinux version of the ISO into the partition and its MBR
      syslinux --install --directory boot/syslinux "${loop}p1"
      dd if=/usr/lib/syslinux/bios/mbr.bin of="$loop" bs=440 count=1 conv=notrunc status=none
    fi
    echo "usbsim: $(blkid -o export "${loop}p1" | tr '\n' ' ')"
    MTOOLS_SKIP_CHECK=1 mdir -i "${loop}p1" ::/ ::/delayos | head -40
    sync
    ;;
  ventoy)
    V=${VENTOY_DIR:?set VENTOY_DIR to the unpacked ventoy-x.y.z folder}
    rm -f "$out"; truncate -s $(( (isosize / 1073741824 + 3) * 1073741824 )) "$out"
    loop=$(losetup --find --show --partscan "$out")
    args=(-I); [[ $opt == secure ]] && args+=(-s)
    ( set +o pipefail; cd "$V" && yes | bash ./Ventoy2Disk.sh "${args[@]}" "$loop" )
    partprobe "$loop"; sleep 2
    # exFAT: needs the exfat kernel module (reboot the build VM first when build.sh ran in this boot)
    mount "${loop}p1" /mnt/usbsim-dst
    cp "$iso" /mnt/usbsim-dst/
    sync
    ;;
  *) die "unknown mode: $mode" ;;
esac
cleanup; trap - EXIT
ls -la "$out"; du -h "$out"
