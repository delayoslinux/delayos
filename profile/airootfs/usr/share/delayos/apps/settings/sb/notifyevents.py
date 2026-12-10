# 하는 일: 시스템 이벤트 알림(배터리 부족, 장치 연결 등)을 앱별로 보여 주고, 이벤트마다 팝업·소리를 켜고 꺼요.
# 부르는 곳: settings/qml/pages/NotifyEvents.qml ("sb.notifyevents.<함수>" 이름으로 불러요).
"""KNotification events: /usr/share/knotifications6/<app>.notifyrc lists an app's events ([Global] Name / IconName,
[Event/<id>] Name, Action=Popup|Sound|..., Sound=<file>). A user's choice goes to ~/.config/<app>.notifyrc
[Event/<id>] Action=... exactly as KDE's KNotifyConfig writes it (actions joined by "|", other actions kept);
KNotification reads that file over the system one. The parsed system files are kept while their mtime stays."""
import os
import re
import threading

from syskit import sh

SYS_DIR = "/usr/share/knotifications6"
_APP_RE = re.compile(r"^[A-Za-z0-9._+-]+$")

try:                           # names in the UI language (Name[ko] in a Korean session)
    from i18n import locale_code as _lc
    _LC = _lc()
except Exception:
    _LC = "en_US"

_lock = threading.Lock()
_parsed = {}                   # path -> (mtime_ns, groups)


def _cfg_home():
    return os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")


def _parse(path):
    """{group: {key: value}} of a KConfig file (one level of groups is all notifyrc files use)"""
    res, g = {}, None
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for l in f:
                s = l.strip()
                if not s or s.startswith("#"):
                    continue
                if s.startswith("[") and s.endswith("]"):
                    g = s[1:-1]
                    res.setdefault(g, {})
                elif g is not None and "=" in s:
                    k, v = s.split("=", 1)
                    res[g][k.strip()] = v.strip()
    except OSError:
        return {}
    return res


def _sys(path):
    try:
        mt = os.stat(path).st_mtime_ns
    except OSError:
        return {}
    with _lock:
        hit = _parsed.get(path)
        if hit and hit[0] == mt:
            return hit[1]
    gs = _parse(path)
    with _lock:
        _parsed[path] = (mt, gs)
    return gs


def _loc(d, key):
    if not _LC.startswith("en"):
        for k in ("%s[%s]" % (key, _LC), "%s[%s]" % (key, _LC.split("_")[0])):
            if d.get(k):
                return d[k]
    return d.get(key, "")


def _actions(v):
    return [a for a in (v or "").split("|") if a]


def apps():
    """[{id, name, icon, count}] of every app with a notifyrc that has at least one event"""
    try:
        names = os.listdir(SYS_DIR)
    except OSError:
        return []
    res = []
    for fn in names:
        if not fn.endswith(".notifyrc"):
            continue
        gs = _sys(os.path.join(SYS_DIR, fn))
        n = sum(1 for g in gs if g.startswith("Event/"))
        if not n:
            continue
        gl = gs.get("Global", {})
        app = fn[:-9]
        res.append({"id": app, "name": _loc(gl, "Name") or _loc(gl, "Comment") or app,
                    "comment": _loc(gl, "Comment") if _loc(gl, "Name") else "",
                    "icon": gl.get("IconName", ""), "count": n})
    res.sort(key=lambda a: a["name"].lower())
    return res


def _user_path(app):
    return os.path.join(_cfg_home(), app + ".notifyrc")


def events(app):
    """[{id, name, comment, popup, sound, soundFile, changed}] of one app; the user's file over the system one"""
    app = str(app)
    if not _APP_RE.match(app):
        return []
    sysg = _sys(os.path.join(SYS_DIR, app + ".notifyrc"))
    user = _parse(_user_path(app))
    res = []
    for g, d in sysg.items():
        if not g.startswith("Event/"):
            continue
        u = user.get(g, {})
        act = _actions(u["Action"] if "Action" in u else d.get("Action", ""))
        snd = u.get("Sound") or d.get("Sound", "")
        res.append({"id": g[6:], "name": _loc(d, "Name") or _loc(d, "Comment") or g[6:],
                    "comment": _loc(d, "Comment") if _loc(d, "Name") else "",
                    "popup": "Popup" in act, "sound": "Sound" in act and bool(snd),
                    "soundFile": os.path.basename(snd).rsplit(".", 1)[0] if snd else "",
                    "hasSound": bool(snd), "changed": "Action" in u})
    return res


def _reparse(app):
    """KNotification in running apps re-reads the file on this signal (KNotifyConfig sends the same)"""
    sh(["dbus-send", "--session", "--type=signal", "/Config", "org.kde.knotification.reparseConfiguration",
        "string:" + app], 5)


def _write(app, group, key, value):
    """kwriteconfig6, as KConfig writes it (escaping, the rest of the file kept); value None deletes the key"""
    args = ["kwriteconfig6", "--file", app + ".notifyrc", "--group", group, "--key", key]
    args += ["--delete"] if value is None else [value]
    return sh(args, 10)[0] == 0


def set_event(app, event, kind, on):
    """kind: popup | sound. The event's other actions (Taskbar, TTS, Logfile, Execute) are kept."""
    app, event, kind = str(app), str(event), str(kind)
    if not _APP_RE.match(app) or kind not in ("popup", "sound"):
        return {"ok": False, "error": "invalid"}
    sysg = _sys(os.path.join(SYS_DIR, app + ".notifyrc"))
    g = "Event/" + event
    if g not in sysg:
        return {"ok": False, "error": "unknown"}
    u = _parse(_user_path(app)).get(g, {})
    act = _actions(u["Action"] if "Action" in u else sysg[g].get("Action", ""))
    name = "Popup" if kind == "popup" else "Sound"
    if kind == "sound" and on and not (u.get("Sound") or sysg[g].get("Sound")):
        return {"ok": False, "error": "noSound"}
    act = [a for a in act if a != name] + ([name] if on else [])
    if not _write(app, g, "Action", "|".join(act)):
        return {"ok": False, "error": "write"}
    _reparse(app)
    ev = next((e for e in events(app) if e["id"] == event), None)
    return {"ok": bool(ev) and ev[kind] == bool(on), "event": ev}


def reset(app):
    """back to the app's own settings: the Action keys of the user's file go"""
    app = str(app)
    if not _APP_RE.match(app):
        return {"ok": False, "error": "invalid"}
    p = _user_path(app)
    user = _parse(p)
    ok = True
    for g in user:
        if g.startswith("Event/") and "Action" in user[g]:
            ok = _write(app, g, "Action", None) and ok
    _reparse(app)
    return {"ok": ok}
