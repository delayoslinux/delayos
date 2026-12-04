#!/usr/bin/env python3
# DelayOS BIOS boot on a GPT disk: the PC was started in BIOS (legacy) mode (no /sys/firmware/efi) and
# the disk GRUB goes to has a GPT. GRUB i386-pc then needs a small "BIOS boot" partition (bios_grub)
# for its core image; Calamares makes none ("erase" on BIOS makes an msdos table, but "alongside",
# "replace" and manual partitioning keep an existing GPT) and the bootloader step failed with
# "embedding is not possible" at the very end of the installation. delay-deploy bios-grub puts it in
# the free sectors in front of the first partition; nothing else on the disk moves.
#
# UEFI, msdos disks, a disk that has one already, a boot loader location that is a partition:
# nothing to do. A failure never stops the installation here (the bootloader step reports it).
#
# GlobalStorage in: bootLoader.installPath (partition module), partitions
import os
import subprocess

import libcalamares

TOOL = "/usr/local/bin/delay-deploy"


def _ko():
    # installer language = the live session's language (English unless the session is Korean)
    for k in ("DELAYOS_LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        v = (os.environ.get(k) or "").strip()
        if v and v not in ("C", "POSIX") and not v.startswith("C."):
            return v.lower().startswith("ko")
    try:
        with open("/etc/locale.conf") as f:
            for line in f:
                if line.startswith("LANG="):
                    return line[5:].strip().strip('"').lower().startswith("ko")
    except OSError:
        pass
    return False


KO = _ko()


def T(ko, en):
    return ko if KO else en


def pretty_name():
    return T("BIOS 부팅을 준비하는 중", "Preparing BIOS startup")


def _lsblk(dev, col):
    try:
        return subprocess.run(["lsblk", "-dno", col, dev], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                              text=True, timeout=30).stdout.strip()
    except Exception:  # noqa
        return ""


def _disk_of(dev):
    try:
        out = subprocess.run(["lsblk", "-lpnso", "NAME,TYPE", dev], stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True, timeout=30).stdout
    except Exception:  # noqa
        return ""
    for line in out.splitlines():
        f = line.split()
        if len(f) == 2 and f[1] == "disk":
            return f[0]
    return ""


def run():
    if os.path.isdir("/sys/firmware/efi"):
        return None
    gs = libcalamares.globalstorage
    disk = ""
    bl = gs.value("bootLoader")
    if isinstance(bl, dict) and bl.get("installPath"):
        disk = bl["installPath"]
        if _lsblk(disk, "TYPE") != "disk":
            # GRUB goes into a partition's boot sector (chosen by hand): no embedding area is used
            libcalamares.utils.debug("delayos_biosgrub: boot loader location %s is not a disk" % disk)
            return None
    else:
        for p in gs.value("partitions") or []:
            if p.get("mountPoint") == "/" and p.get("device"):
                disk = _disk_of(p["device"])
    if not disk:
        libcalamares.utils.debug("delayos_biosgrub: no boot disk known")
        return None
    if _lsblk(disk, "PTTYPE") != "gpt":
        return None
    try:
        p = subprocess.run([TOOL, "bios-grub", disk], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, errors="replace", timeout=120)
        out, rc = p.stdout or "", p.returncode
    except Exception as e:  # noqa
        out, rc = str(e), 1
    lines = [l.strip() for l in out.strip().splitlines() if l.strip()]
    if rc == 0:
        libcalamares.utils.debug("delayos_biosgrub: " + (" | ".join(lines[-2:]) if lines else "ok"))
    else:
        libcalamares.utils.warning("delayos_biosgrub (rc=%d): %s" % (rc, " | ".join(lines[-4:])))
    return None
