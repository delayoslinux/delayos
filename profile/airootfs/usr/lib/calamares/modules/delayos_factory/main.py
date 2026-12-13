#!/usr/bin/env python3
# 하는 일: 설치가 끝난 시스템의 읽기 전용 스냅샷 @factory를 만들어요 ("이 PC 초기화"가 이걸로 새 시스템을 만들어요).
# 부르는 곳: Calamares 설치 단계 (settings.conf의 exec: delayos_winsetup 다음, umount 전).
# DelayOS factory copy: the installation is complete (packages, user account, boot loader), so
# take the read-only btrfs snapshot @factory of the system (@). "이 PC 초기화" in the recovery
# environment makes a new system from it (delay-snapshot reset keep|wipe); docs/ko/recovery.md.
# A snapshot costs no space now; it grows only as the running system changes.
# Does nothing on ext4/xfs installations. A failure never fails the installation.
import os

import libcalamares

TOOL = "/usr/local/bin/delay-snapshot"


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
    return T("초기화용 사본을 만드는 중", "Creating the factory reset copy")


def run():
    gs = libcalamares.globalstorage
    fs = ""
    for p in gs.value("partitions") or []:
        if p.get("mountPoint") == "/":
            fs = p.get("fs") or ""
    # btrfs(암호화한 경우 포함)일 때만 스냅샷을 만들어요. ext4/xfs 설치에서는 그냥 넘어가요.
    if fs not in ("btrfs", "luks", "luks2"):
        return None
    try:
        # its own loader for the recovery environment on the EFI partition (does nothing without the
        # recovery partition or on BIOS): reachable from the firmware even when /boot is damaged
        if gs.value("delayos_recovery") == "1":
            libcalamares.utils.target_env_call(["/usr/local/bin/delay-deploy", "recovery", "loader"])
    except Exception as e:  # noqa
        libcalamares.utils.warning("delayos_factory: recovery loader: %s" % e)
    try:
        rc = libcalamares.utils.target_env_call([TOOL, "factory", "--refresh"])
        if rc != 0:
            libcalamares.utils.warning("delayos_factory: delay-snapshot factory exited with %d" % rc)
    except Exception as e:  # noqa
        libcalamares.utils.warning("delayos_factory: %s" % e)
    return None
