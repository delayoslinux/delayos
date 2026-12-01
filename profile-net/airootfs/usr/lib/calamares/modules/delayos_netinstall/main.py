#!/usr/bin/env python3
# DelayOS net install ISO: the live image was copied to the disk (unpackfsc) and the medium staged
# (shellprocess@copyboot). /usr/lib/delayos/delay-netinstall now downloads and installs, inside the
# new system, everything the small image leaves out, so that delay-postinstall finds the same system
# the full ISO installs. Its "PROGRESS <0..1> <text>" lines drive the progress bar and the status
# text; "ERROR <title>|<details>" ends the installation with that Korean message.
# GlobalStorage in: rootMountPoint, delayos_software (recommended | minimal, Software page).
import os
import subprocess

import libcalamares

TOOL = "/usr/lib/delayos/delay-netinstall"
_status = "인터넷에서 프로그램을 받는 중"


def pretty_name():
    return "인터넷에서 프로그램을 받아 설치하는 중"


def pretty_status_message():
    return _status


def _copy_resolver(root):
    """The new system's /etc/resolv.conf is a link into /run, which is an empty tmpfs in the chroot:
    give it the live session's resolver (127.0.0.53 of systemd-resolved works from the chroot too)."""
    try:
        with open("/etc/resolv.conf", encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return
    if "nameserver" not in text:
        return
    link = os.path.join(root, "etc/resolv.conf")
    dest = link
    if os.path.islink(link):
        target = os.readlink(link)
        if not target.startswith("/"):
            target = os.path.normpath(os.path.join("/etc", target))
        dest = os.path.join(root, target.lstrip("/"))
    try:
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        if not (os.path.exists(dest) and "nameserver" in open(dest, encoding="utf-8").read()):
            with open(dest, "w", encoding="utf-8") as f:
                f.write(text)
    except OSError as e:
        libcalamares.utils.warning("delayos_netinstall: resolver: %s" % e)


def run():
    global _status
    gs = libcalamares.globalstorage
    root = gs.value("rootMountPoint")
    if not root or not os.path.exists(os.path.join(root, TOOL.lstrip("/"))):
        return None
    _copy_resolver(root)
    software = "minimal" if gs.value("delayos_software") == "minimal" else "recommended"
    cmd = ["chroot", root, "/usr/bin/env", "DELAYOS_SOFTWARE=" + software, "bash", TOOL, "install"]
    err = None
    tail = []
    try:
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        for line in p.stdout:
            line = line.rstrip("\n")
            if line.startswith("PROGRESS "):
                parts = line.split(" ", 2)
                if len(parts) > 2:
                    _status = parts[2]      # read by pretty_status_message() when the progress is set
                try:
                    libcalamares.job.setprogress(float(parts[1]))
                except (ValueError, IndexError):
                    pass
            elif line.startswith("ERROR "):
                err = line[6:]
            else:
                tail = (tail + [line])[-20:]
                libcalamares.utils.debug("delay-netinstall: " + line)
        rc = p.wait()
    except Exception as e:  # noqa
        rc, err = 99, "설치 도우미를 실행하지 못했습니다|%s" % e
    if rc == 0:
        return None
    libcalamares.utils.warning("delay-netinstall exited with %d: %s / %s" % (rc, err, " | ".join(tail)))
    title, _, detail = (err or "인터넷에서 프로그램을 받지 못했습니다|").partition("|")
    if not detail:
        detail = ("설치 중 오류가 났습니다(코드 %d). 인터넷 연결을 확인한 뒤 설치를 다시 시작하세요. "
                  "기록: /var/log/delayos-netinstall.log (새 시스템)" % rc)
    return (title, detail)
