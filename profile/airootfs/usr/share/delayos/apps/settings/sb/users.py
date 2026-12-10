# 하는 일: 이 PC의 사용자 계정 목록을 읽고, 계정 추가, 계정 유형(관리자/표준), 이름, 다른 사람의 암호, 계정 삭제를 맡아요.
# 부르는 곳: settings/qml/pages/Users.qml ("sb.users.<함수>" 이름으로 불러요).
"""Other users (설정 › 계정 › 다른 사용자). Reading needs no privileges: passwd and group (pwd, grp), logind's
state files (/run/systemd/users/<uid>) and AccountsService over D-Bus (password set or not, login picture).
Every change is one path only: pkexec delay-sys-helper user-add|user-type|user-name|user-password|user-delete
(useradd, gpasswd, usermod, chpasswd, userdel; polkit asks for an administrator). The helper checks every
argument again; the checks here only answer sooner, without a password prompt.
Passwords go to the helper on stdin: never an argument, never logged, printed or returned."""
import grp
import os
import pwd
import re
import time
from syskit import sh, parallel

HELPER = "/usr/lib/delayos/delay-sys-helper"
AS = "org.freedesktop.Accounts"
NAME_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,30}$")          # a new login name (the installer's rule)
OLD_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}$")           # an existing one
# the helper's exit codes (126 / 127 are pkexec's: dismissed or not authorized)
CODES = {2: "invalid", 3: "unsupported", 4: "busy", 5: "taken", 6: "lastadmin", 7: "self", 8: "password",
         9: "home", 11: "homeleft"}
# AccountsService notices a changed /etc/shadow a moment later: what this page just set wins for a few seconds
_PW = {}


def _live():
    return os.path.isdir("/run/archiso")


def _humans():
    """Accounts of people: uid 1000..59999 with a login shell (the helper's rule), by uid, each name once."""
    seen, res = set(), []
    for p in pwd.getpwall():
        if not (1000 <= p.pw_uid < 60000) or p.pw_name in seen:
            continue
        if os.path.basename(p.pw_shell or "") in ("nologin", "false", ""):
            continue
        seen.add(p.pw_name)
        res.append(p)
    res.sort(key=lambda p: p.pw_uid)
    return res


def _wheel():
    try:
        g = grp.getgrnam("wheel")
        return g.gr_gid, set(g.gr_mem)
    except KeyError:
        return -1, set()


def _is_admin(p, wheel):
    gid, members = wheel
    return p.pw_name in members or p.pw_gid == gid


def _session(uid):
    """logind's view of the user, without a process: "" (not signed in), "active" or "closing"
    (signed out, programs still running). A lingering user manager alone is not a session."""
    try:
        with open("/run/systemd/users/%d" % uid, encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("STATE="):
                    s = line[6:].strip()
                    if s in ("active", "online", "opening"):
                        return "active"
                    return "closing" if s == "closing" else ""
    except OSError:
        pass
    return ""


def _acct(uid):
    """(password state, picture file) from AccountsService: "set", "none", "locked" or "unknown"."""
    rc, _ = sh(["busctl", "--system", "call", AS, "/org/freedesktop/Accounts", AS, "FindUserById", "x", str(uid)], 5)
    if rc != 0:
        return "unknown", ""
    rc, o = sh(["busctl", "--system", "get-property", AS, "/org/freedesktop/Accounts/User%d" % uid, AS + ".User",
                "PasswordMode", "Locked", "IconFile"], 5)
    lines = o.splitlines()
    if rc != 0 or len(lines) < 3:
        return "unknown", ""
    mode = lines[0].split()[-1] if lines[0].split() else ""
    locked = lines[1].strip().endswith("true")
    icon = lines[2].strip()[1:].strip().strip('"') if lines[2].startswith("s") else ""
    pw = "none" if mode == "2" else "locked" if locked else "set" if mode in ("0", "1") else "unknown"
    return pw, icon


def _avatar(p, icon):
    """A picture this user can read: AccountsService's copy first (another user's ~/.face is not readable)."""
    cands = ["/var/lib/AccountsService/icons/" + p.pw_name, icon]
    if p.pw_uid == os.getuid():
        cands = [os.path.join(p.pw_dir, ".face.icon"), os.path.join(p.pw_dir, ".face")] + cands
    for c in cands:
        if c and c.startswith("/") and os.path.isfile(c) and os.access(c, os.R_OK):
            try:
                return c, int(os.stat(c).st_mtime_ns // 1000000)
            except OSError:
                continue
    return "", 0


def state():
    myuid = os.getuid()
    people = _humans()
    wheel = _wheel()
    info = parallel(*[(lambda u=p.pw_uid: _acct(u)) for p in people]) if people else []
    now = time.monotonic()
    me, users, admins = {}, [], 0
    for p, (pw, icon) in zip(people, info):
        o = _PW.get(p.pw_name)
        if o:
            if o[1] > now:
                pw = o[0]
            else:
                _PW.pop(p.pw_name, None)
        admin = _is_admin(p, wheel)
        admins += 1 if admin else 0
        avatar, rev = _avatar(p, icon)
        d = {"user": p.pw_name, "uid": p.pw_uid, "name": (p.pw_gecos or "").split(",")[0] or p.pw_name,
             "admin": admin, "pw": pw, "session": _session(p.pw_uid), "avatar": avatar, "avatarRev": rev,
             "home": p.pw_dir,
             # the helper only deletes a home folder that is /home/<name>
             "homeStd": p.pw_dir == "/home/" + p.pw_name and os.path.isdir(p.pw_dir) and not os.path.islink(p.pw_dir)}
        if p.pw_uid == myuid:
            me = d
        else:
            users.append(d)
    if not me:            # the own account is not one of the listed ones (a system shell, uid outside the range)
        try:
            u = pwd.getpwuid(myuid)
            me = {"user": u.pw_name, "uid": myuid, "name": (u.pw_gecos or "").split(",")[0] or u.pw_name,
                  "admin": _is_admin(u, wheel), "pw": "unknown", "session": "active", "avatar": "", "avatarRev": 0,
                  "home": u.pw_dir, "homeStd": False, "unlisted": True}
        except KeyError:
            me = {"user": "", "uid": myuid, "name": "", "admin": False, "unlisted": True}
    return {"me": me, "users": users, "admins": admins, "live": _live()}


def _run(args, secret=None):
    """pkexec delay-sys-helper <args>; `secret` (a password) is written to its stdin as one line.
    Returns {ok, msg, cancelled}. Nothing of the helper's output is kept."""
    import subprocess
    kw = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL, "timeout": 600}
    try:
        if secret is None:
            kw["stdin"] = subprocess.DEVNULL
        else:
            kw["input"] = (secret + "\n").encode("utf-8")
        rc = subprocess.run(["pkexec", HELPER] + args, **kw).returncode
    except Exception:
        rc = 1
    if rc == 0:
        return {"ok": True}
    if rc == 11:          # user-delete: the account is gone, its home folder could not be removed
        return {"ok": True, "warn": "homeleft"}
    return {"ok": False, "msg": CODES.get(rc, "fail"), "cancelled": rc in (126, 127)}


def _no(msg):
    return {"ok": False, "msg": msg, "cancelled": False}


def _find(login):
    """The listed account with this login name, or None."""
    if not isinstance(login, str) or not OLD_RE.match(login):
        return None
    for p in _humans():
        if p.pw_name == login:
            return p
    return None


def _real_ok(real):
    """The helper's rule for a full name: 1..120 bytes, no control characters, none of : , = and no leading "-"."""
    if not isinstance(real, str) or not real or real != real.strip() or real.startswith("-"):
        return False
    if len(real.encode("utf-8", "replace")) > 120:
        return False
    return not any(ord(c) < 32 or ord(c) == 127 or c in ":,=" for c in real)


def _pw_ok(pw):
    if not isinstance(pw, str) or not pw:
        return False
    if len(pw.encode("utf-8", "replace")) > 512:
        return False
    return not any(ord(c) < 32 or ord(c) == 127 for c in pw)


def _last_admin(p):
    """True when p is an administrator and the only one."""
    wheel = _wheel()
    if not _is_admin(p, wheel):
        return False
    return sum(1 for q in _humans() if _is_admin(q, wheel)) <= 1


def add_user(login, real, admin, password, nopass):
    """A new account. nopass: without a password (password is ignored); else password must not be empty."""
    if _live():
        return _no("live")
    if not isinstance(login, str) or not NAME_RE.match(login):
        return _no("name")
    real = real.strip() if isinstance(real, str) else ""
    real = real or login
    if not _real_ok(real):
        return _no("realname")
    try:
        pwd.getpwnam(login)
        return _no("taken")
    except KeyError:
        pass
    try:
        grp.getgrnam(login)
        return _no("taken")          # "games", "git", "video" ...: taken by the system
    except KeyError:
        pass
    if os.path.lexists("/home/" + login):
        return _no("home")
    if not nopass and not _pw_ok(password):
        return _no("password")
    r = _run(["user-add", login, "admin" if admin else "standard", "nopass" if nopass else "password", real],
             None if nopass else password)
    if r.get("ok"):
        _PW[login] = ("none" if nopass else "set", time.monotonic() + 15)
    return r


def set_admin(login, admin):
    """Administrator (wheel) or standard user. The last administrator stays one (also the own account)."""
    if _live():
        return _no("live")
    p = _find(login)
    if p is None:
        return _no("invalid")
    if not admin and _last_admin(p):
        return _no("lastadmin")
    return _run(["user-type", login, "admin" if admin else "standard"])


def set_realname(login, real):
    if _live():
        return _no("live")
    real = real.strip() if isinstance(real, str) else ""
    if _find(login) is None:
        return _no("invalid")
    if not _real_ok(real):
        return _no("realname")
    return _run(["user-name", login, real])


def set_password(login, password):
    """A new password for another account (the own one: 로그인 옵션, which asks for the current password)."""
    if _live():
        return _no("live")
    p = _find(login)
    if p is None:
        return _no("invalid")
    if p.pw_uid == os.getuid():
        return _no("self")
    if not _pw_ok(password):
        return _no("password")
    r = _run(["user-password", login], password)
    if r.get("ok"):
        _PW[login] = ("set", time.monotonic() + 15)
    return r


def delete_user(login, remove_home):
    """Delete another account; its home folder is kept unless remove_home. Never the own account, the last
    administrator, or an account that is signed in (the helper also refuses while it has running programs)."""
    if _live():
        return _no("live")
    p = _find(login)
    if p is None:
        return _no("invalid")
    if p.pw_uid == os.getuid():
        return _no("self")
    if _last_admin(p):
        return _no("lastadmin")
    if _session(p.pw_uid):
        return _no("busy")
    r = _run(["user-delete", login, "remove" if remove_home else "keep"])
    if r.get("ok"):
        _PW.pop(login, None)
    return r
