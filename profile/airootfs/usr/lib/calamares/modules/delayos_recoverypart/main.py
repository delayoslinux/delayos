#!/usr/bin/env python3
# 하는 일: 새 루트 파티션 끝에서 2 GiB를 떼어 숨은 복구 파티션을 만들고 복구 환경을 복사해요 (delay-deploy recovery create).
# 부르는 곳: Calamares 설치 단계 (settings.conf의 exec: delayos_biosgrub 다음, mount 전).
# DelayOS recovery partition: after Calamares created and formatted the DelayOS partitions and
# before they are mounted take 2 GiB from the end of the new,
# still empty btrfs root partition, make the hidden recovery partition there (ext4, label
# DELAYOS-RE) and copy the recovery environment (/usr/share/delayos/recovery/image) onto it.
# All work is done by /usr/local/bin/delay-deploy recovery create; docs/ko/recovery.md.
#
# Skipped (never an installation failure): disks under 64 GB, root not btrfs, LVM/RAID, a full MBR
# partition table, an ISO built without the recovery image. The installed system then has
# snapshots and "시동 복구" from the installation USB, but no "DelayOS 복구" boot entry.
#
# GlobalStorage out: delayos_recovery "1"/"0", delayos_recovery_note (Korean reason when skipped)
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
    return T("복구 파티션을 만드는 중", "Creating the recovery partition")


def _unobscure(s):
    return "".join(c if ord(c) <= 0x21 else chr(0x1001F - ord(c)) for c in s)


def _clear(pw, device):
    """The passphrase that opens `device`: the stored text un-obscured, or as stored (older Calamares)."""
    for cand in (_unobscure(pw), pw):
        try:
            r = subprocess.run(["cryptsetup", "open", "--test-passphrase", "--key-file", "-", device],
                               input=cand.encode("utf-8", "surrogatepass"), stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=120)
            if r.returncode == 0:
                libcalamares.utils.debug("delayos_recoverypart: passphrase %s" % ("un-obscured" if cand != pw else "as stored"))
                return cand
        except Exception:  # noqa
            pass
    return pw


def run():
    gs = libcalamares.globalstorage
    # 먼저 "0"(안 만듦)으로 적어 두고, 성공했을 때만 맨 아래에서 "1"로 바꿔요. delayos_factory가 이 값을 읽어요.
    gs.insert("delayos_recovery", "0")
    root = None
    for p in gs.value("partitions") or []:
        if p.get("mountPoint") == "/":
            root = p
    if not root or not root.get("device"):
        return None
    dev = root["device"]
    env = dict(os.environ)
    passfile = None
    mapper = root.get("luksMapperName")
    if mapper:
        # encrypted root: the file system is on the opened mapping; resizing it needs the passphrase
        dev = "/dev/mapper/" + mapper
        pw = root.get("luksPassphrase")
        if pw:
            # Calamares 3.4 stores it as typed in the partition entry, but obscured in its top-level
            # "luksPassphrase" (each character above U+0021 mirrored at 0x1001F): take whichever
            # form opens the volume, so a Calamares that obscures both keeps working.
            pw = _clear(pw, root["device"])
            os.makedirs("/run/delayos", 0o700, exist_ok=True)
            passfile = "/run/delayos/luks-pass"
            # 안전 확인: 암호가 든 파일이라 처음부터 root만 읽을 수 있게(0600) 만들어요.
            fd = os.open(passfile, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(fd, "w") as f:
                f.write(pw)
            env["DELAY_LUKS_PASSFILE"] = passfile
        else:
            libcalamares.utils.debug("delayos_recoverypart: no passphrase in the partition entry (%s)" % ", ".join(sorted(root.keys())))
    try:
        p = subprocess.run([TOOL, "recovery", "create", dev], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, errors="replace", timeout=900, env=env)
        out, rc = p.stdout or "", p.returncode
    except Exception as e:  # noqa
        out, rc = str(e), 1
    finally:
        # 안전 확인: 암호 파일은 성공하든 실패하든 꼭 지워요.
        if passfile:
            try:
                os.remove(passfile)
            except OSError:
                pass
    lines = [l.strip() for l in out.strip().splitlines() if l.strip()]
    for l in lines:
        if "cryptsetup" in l:
            libcalamares.utils.warning("delayos_recoverypart: " + l)
    if rc == 0:
        gs.insert("delayos_recovery", "1")
        libcalamares.utils.debug("delayos_recoverypart: " + (lines[-1] if lines else "ok"))
    else:
        note = lines[-1] if lines else "복구 파티션을 만들지 못했습니다."
        gs.insert("delayos_recovery_note", note)
        libcalamares.utils.warning("delayos_recoverypart skipped (rc=%d): %s" % (rc, " | ".join(lines[-4:])))
    return None
