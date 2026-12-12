#!/usr/bin/env python3
# 하는 일: Secure Boot를 켠 채 설치했으면 새 시스템도 서명된 부팅 체인으로 뜨게 해요 (delay-winsetup sb-install).
# 부르는 곳: Calamares 설치 단계 (settings.conf의 exec: bootloader 뒤, delayos_factory 전).
# DelayOS Secure Boot chain for the new system (docs/ko/secure-boot.md). When the PC was started with
# Secure Boot ON (signed live medium), "delay-winsetup sb-install" makes the new system start through
# the same signed chain, so it boots without switching Secure Boot off; with Secure Boot off it does
# nothing. A failure never fails the DelayOS installation.
# (Round 17: the hidden Windows for kernel anti-cheat games that this module used to set up was removed
# together with "Windows 전환"; the module keeps its name so existing installer configs stay valid.)
import os
import subprocess

import libcalamares

TOOL = "/usr/local/bin/delay-winsetup"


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
    return T("Secure Boot 부팅을 준비하는 중", "Preparing Secure Boot startup")


def pretty_status_message():
    return T("Secure Boot 부팅을 준비하는 중", "Preparing Secure Boot startup")


def run():
    root = libcalamares.globalstorage.value("rootMountPoint")
    try:
        r = subprocess.run([TOOL, "sb-install", "--root", root], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, errors="replace", timeout=300)
        libcalamares.utils.debug("delay-winsetup sb-install: " + r.stdout.strip()[-400:])
    except Exception as e:  # noqa
        libcalamares.utils.warning("delay-winsetup sb-install failed: %s" % e)
    # 실패해도 None을 돌려줘서 DelayOS 설치는 계속돼요.
    return None
