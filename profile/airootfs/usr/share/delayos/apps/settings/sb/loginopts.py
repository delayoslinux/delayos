# 하는 일: 로그인 옵션이에요. 내 암호 바꾸기, 자동 로그인 켜기/끄기, 화면 잠금(시간, 깨어날 때 잠그기)을 읽고 바꿔요.
# 부르는 곳: settings/qml/pages/LoginOptions.qml ("sb.loginopts.<함수>" 이름으로 불러요).
"""Login options: own password (passwd over a pty: PAM checks the current one, no root), SDDM autologin
(pkexec delay-sys-helper autologin on|off) and the screen locker (kscreenlockerrc [Daemon]).
Passwords are never logged, printed or returned."""
import glob
import os
import pwd
from syskit import sh, kread

HELPER = "/usr/lib/delayos/delay-sys-helper"
MINE = "/etc/sddm.conf.d/15-delay-autologin.conf"
NOPASS = "/etc/sddm.conf.d/20-delay-nopass.conf"


def _sddm_autologin():
    """[Autologin] User as SDDM sees it (later files win) and the file it came from."""
    files = sorted(glob.glob("/usr/lib/sddm/sddm.conf.d/*.conf")) + sorted(glob.glob("/etc/sddm.conf.d/*.conf"))
    files.append("/etc/sddm.conf")
    user, src = "", ""
    for f in files:
        try:
            with open(f, encoding="utf-8", errors="replace") as fh:
                inside = False
                for line in fh:
                    line = line.strip()
                    if line.startswith("["):
                        inside = line == "[Autologin]"
                    elif inside and line.startswith("User="):
                        user, src = line[5:].strip(), f
        except OSError:
            continue
    return user, src


def _lockb(key, default):
    return kread("kscreenlockerrc", "Daemon", key, "true" if default else "false").lower() != "false"


def _locki(key, default):
    try:
        return int(kread("kscreenlockerrc", "Daemon", key, str(default)))
    except ValueError:
        return default


def state():
    me = pwd.getpwuid(os.getuid()).pw_name
    user, src = _sddm_autologin()
    live = os.path.isdir("/run/archiso")
    return {
        "user": me,
        "live": live,
        "autologin": user == me,
        "autoOther": user if user and user != me else "",
        # delay-nopass-login: an account without a password logs in by itself (taken back at the next
        # start once it has a password); its file is not ours to remove
        "autoNoPass": src == NOPASS,
        "noPass": kread("kscreenlockerrc", "Daemon", "DelayNoPass", "false").lower() == "true",
        "autolock": _lockb("Autolock", True),
        "timeout": _locki("Timeout", 5),
        "grace": _locki("LockGrace", 5),
        "resume": _lockb("LockOnResume", True),
    }


def set_autologin(on):
    rc, _ = sh(["pkexec", HELPER, "autologin", "on" if on else "off"], 600)
    return {"ok": rc == 0, "cancelled": rc in (126, 127)}


LOCK_KEYS = {"autolock": ("Autolock", "b"), "resume": ("LockOnResume", "b"),
             "timeout": ("Timeout", "i"), "grace": ("LockGrace", "i")}


def set_lock(key, value):
    k = LOCK_KEYS.get(key)
    if not k:
        return {"ok": False}
    name, typ = k
    if typ == "b":
        v = "true" if value else "false"
    else:
        try:
            n = int(value)
        except (TypeError, ValueError):
            return {"ok": False}
        if not (0 <= n <= (1440 if key == "timeout" else 3600)) or (key == "timeout" and n < 1):
            return {"ok": False}
        v = str(n)
    rc, _ = sh(["kwriteconfig6", "--notify", "--file", "kscreenlockerrc", "--group", "Daemon", "--key", name, v], 10)
    if rc != 0:
        return {"ok": False}
    # the lock daemon (ksmserver's kscreenlocker) reads its settings again, as the KDE page does after saving
    sh(["busctl", "--user", "call", "org.freedesktop.ScreenSaver", "/ScreenSaver", "org.kde.screensaver", "configure"], 5)
    return {"ok": True}


def _bad(text, news):
    """passwd/PAM's answer (LC_ALL=C) -> a reason key. Never the raw text: the pty may hold echoed input.
    Refused before the new password was asked: the current one was wrong (PAM checks it first). After it,
    passwd's own closing lines ("passwd: ... error", "passwd: password unchanged") say nothing: only PAM's."""
    if news == 0:
        return "wait" if "must wait" in text.lower() else "wrong"
    t = "\n".join(l for l in text.lower().splitlines() if not l.strip().startswith("passwd:"))
    if "must wait" in t:
        return "wait"
    if "too short" in t or "longer password" in t or "shorter than" in t:
        return "short"
    if "unchanged" in t or "similar" in t or "same as the old" in t or "case changes" in t or "rotated" in t:
        return "same"
    if "bad password" in t or "too simple" in t or "palindrome" in t or "dictionary" in t or "simplistic" in t:
        return "weak"
    return "fail"


def change_password(cur, new):
    """passwd for the own account in a pseudo terminal: PAM asks for the current password (none when the
    account has none) and the new one twice. Returns {ok} or {ok: False, msg: wrong|short|same|weak|wait|fail}."""
    import select
    import subprocess
    import time
    cur = cur if isinstance(cur, str) else ""
    if not isinstance(new, str) or not new or len(new) > 512 or len(cur) > 512 \
            or any(c in s for s in (cur, new) for c in "\r\n\x00"):
        return {"ok": False, "msg": "invalid"}
    try:
        master, slave = os.openpty()
    except OSError:
        return {"ok": False, "msg": "fail"}
    env = dict(os.environ, LC_ALL="C", LANG="C", LANGUAGE="")
    try:
        p = subprocess.Popen(["passwd"], stdin=slave, stdout=slave, stderr=slave, env=env,
                             start_new_session=True, close_fds=True)
    except OSError:
        os.close(master)
        os.close(slave)
        return {"ok": False, "msg": "fail"}
    os.close(slave)
    buf, pos, news, curs, retry = "", 0, 0, 0, False
    end = time.monotonic() + 30
    try:
        while time.monotonic() < end:
            r, _, _ = select.select([master], [], [], 0.2)
            if r:
                try:
                    chunk = os.read(master, 4096)
                except OSError:          # EIO: passwd ended and closed the terminal
                    chunk = b""
                if not chunk:
                    if p.poll() is not None:
                        break
                    time.sleep(0.05)
                    continue
                buf += chunk.decode("utf-8", "replace")
                tail = buf[pos:].rstrip()
                if not tail.endswith(":"):
                    continue
                last = tail.splitlines()[-1].lower() if tail.splitlines() else ""
                pos = len(buf)
                if "password" not in last:
                    continue
                if "new" in last or "retype" in last:
                    if news >= 2:          # asked again: the new one was refused (PAM retry)
                        retry = True
                        break
                    news += 1
                    os.write(master, (new + "\n").encode())
                else:                      # "Current password:", "(current) UNIX password:"
                    if curs >= 1:          # asked again: never loop on a wrong one
                        break
                    curs += 1
                    os.write(master, (cur + "\n").encode())
            elif p.poll() is not None:
                break
    finally:
        if p.poll() is None:
            p.kill()
        try:
            p.wait(5)
        except Exception:
            pass
        os.close(master)
    if p.returncode == 0 and not retry:
        # the account has a password now: the page asks for it at the next change, and the lock screen too
        # (delay-nopass-login sets the marker again from the real state at the next start)
        if kread("kscreenlockerrc", "Daemon", "DelayNoPass", "false").lower() == "true":
            sh(["kwriteconfig6", "--file", "kscreenlockerrc", "--group", "Daemon", "--key", "DelayNoPass", "--notify", "false"], 10)
        _wallet_follow()
        return {"ok": True}
    msg = _bad(buf, news)
    if retry and msg == "fail":
        msg = "weak"
    return {"ok": False, "msg": msg}


def _wallet_follow():
    """kwallet-pam opens the wallet with the login password: let KWallet ask for its new password, as
    KDE's account page does (its own dialog, started without waiting)."""
    if not os.path.exists(os.path.expanduser("~/.local/share/kwalletd/kdewallet.kwl")):
        return
    import subprocess
    try:
        subprocess.Popen(["busctl", "--user", "call", "--timeout=600", "org.kde.kwalletd6", "/modules/kwalletd6",
                          "org.kde.KWallet", "changePassword", "sxs", "kdewallet", "0", "delay-settings"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    except OSError:
        pass
