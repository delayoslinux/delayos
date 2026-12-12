#!/usr/bin/env python3
# 하는 일: 파티션 단계가 GlobalStorage에 적은 파일 시스템 이름을 원래 이름("btrfs", "fat32", "linuxswap")으로 되돌려요.
# 부르는 곳: Calamares 설치 단계 (settings.conf의 exec: partition 바로 다음, 다른 모듈보다 먼저).
# Since kpmcore 26.12, Calamares 3.4.2 writes the display name of each file system into GlobalStorage
# "partitions" ("Btrfs", "FAT32", "Linux swap"; in a Korean session "리눅스 스왑"). Calamares' own
# Python modules compare with the untranslated names: fstab, bootloader, grubcfg and initcpiocfg look for
# "btrfs" and "linuxswap", so a btrfs install got an fstab without @home/@log/@cache and lost /home
# (2026.12.12 test ISO). kpmcore 25 gave the untranslated names. This puts them back before any other
# module reads them. Names it does not know stay as they are, lower-cased.
import libcalamares

# kpmcore 26.12 src/fs/filesystem.cpp typeNames() (English and po/ko) -> untranslatedTypeNames()
NAMES = {
    "unknown": "unknown",
    "알 수 없음": "unknown",
    "extended": "extended",
    "확장됨": "extended",
    "ext2": "ext2",
    "ext3": "ext3",
    "ext4": "ext4",
    "linux swap": "linuxswap",
    "리눅스 스왑": "linuxswap",
    "freebsd swap": "freebsdswap",
    "FreeBSD 스왑": "freebsdswap",
    "fat16": "fat16",
    "fat32": "fat32",
    "ntfs": "ntfs",
    "reiserfs": "reiser",
    "reiser4": "reiser4",
    "xfs": "xfs",
    "jfs": "jfs",
    "hfs": "hfs",
    "hfs plus": "hfsplus",
    "ufs": "ufs",
    "unformatted": "unformatted",
    "포맷되지 않음": "unformatted",
    "btrfs": "btrfs",
    "hpfs": "hpfs",
    "luks": "luks",
    "ocfs2": "ocfs2",
    "zfs": "zfs",
    "exfat": "exfat",
    "nilfs2": "nilfs2",
    "lvm pv": "lvm2 pv",
    "f2fs": "f2fs",
    "udf": "udf",
    "iso 9660": "iso9660",
    "luks 2": "luks2",
    "fat12": "fat12",
    "linux_raid_member": "linux_raid_member",
    "bitlocker": "bitlocker",
    "apfs": "apfs",
    "minix": "minix",
    "bcachefs": "bcachefs",
}


def pretty_name():
    return "File system names"


def canon(name):
    key = (name or "").strip()
    return NAMES.get(key.lower(), NAMES.get(key, key.lower()))


def run():
    gs = libcalamares.globalstorage
    parts = gs.value("partitions") or []
    changed = []
    for p in parts:
        old = p.get("fs")
        if isinstance(old, str) and old:
            new = canon(old)
            if new != old:
                p["fs"] = new
                changed.append("%s->%s" % (old, new))
    if changed:
        gs.insert("partitions", parts)
        libcalamares.utils.debug("delayos_fsnames: " + ", ".join(changed))
    return None
