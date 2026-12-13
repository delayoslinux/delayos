# 하는 일: 시작 프로그램에 앱이나 스크립트를 넣고 빼요. 앱은 그 .desktop 파일을 ~/.config/autostart로 복사하고,
# 스크립트는 Exec=<스크립트>인 .desktop 파일을 새로 만들어요. 이 페이지가 넣은 것에는 X-DelayOS-Added=true 표시를 남겨요.
# (12-10: KDE의 kcm_autostart 창 대신)
# 부르는 곳: settings/qml/pages/StartupAdd.qml이 win.call("sb.autostartadd.…")로 불러요.
"""Startup: add an app or a script to ~/.config/autostart, list and remove what was added here."""
import configparser
import glob
import os
import re

MARK = "X-DelayOS-Added"


def _dir():
    return os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "autostart")


def _entry(path):
    cp = configparser.RawConfigParser(strict=False, interpolation=None)
    cp.optionxform = str
    try:
        cp.read(path, encoding="utf-8")
        return cp["Desktop Entry"]
    except Exception:
        return None


def apps():
    """The apps of the menu (name, icon, id, desktop file), and whether each is in the startup list already."""
    from pkgs import _desktop_apps
    have = set(os.path.basename(f) for f in glob.glob(_dir() + "/*.desktop"))
    res = [{"id": a["id"], "name": a["name"], "icon": a["icon"], "comment": a["comment"], "file": a["file"],
            "added": os.path.basename(a["file"]) in have}
           for a in _desktop_apps()]
    res.sort(key=lambda a: a["name"].lower())
    return res


def _write(path, lines):
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(tmp, path)


def add_app(src):
    """Copy an app's .desktop file into the startup list (on, marked as added here)."""
    src = str(src)
    if not src.endswith(".desktop") or not os.path.isfile(src):
        return {"ok": False, "msg": "missing"}
    d = _dir()
    os.makedirs(d, exist_ok=True)
    try:
        with open(src, encoding="utf-8") as f:
            lines = f.read().splitlines()
    except (OSError, UnicodeDecodeError):
        return {"ok": False, "msg": "unreadable"}
    res, group = [], ""
    for l in lines:
        s = l.strip()
        if s.startswith("[") and s.endswith("]"):
            group = s
            res.append(l)
            if s == "[Desktop Entry]":
                res += ["Hidden=false", MARK + "=true"]
            continue
        # keys that would keep it from starting (or hide it from the 시작 프로그램 list)
        if group == "[Desktop Entry]" and re.match(r"(Hidden|NoDisplay|X-KDE-autostart-enabled|X-GNOME-Autostart-enabled|"
                                                   r"X-KDE-autostart-condition|X-KDE-autostart-phase|OnlyShowIn|NotShowIn|"
                                                   r"DBusActivatable|" + MARK + r")\s*=", s):
            continue
        res.append(l)
    _write(os.path.join(d, os.path.basename(src)), res)
    return {"ok": True}


def _quote(p):
    """A path as one Exec argument (desktop entry spec: double quotes, \\ " ` $ escaped, % doubled; the file
    stores each backslash twice)."""
    q = re.sub(r'([\\"`$])', r"\\\1", p).replace("%", "%%")
    return '"' + q.replace("\\", "\\\\") + '"'


def add_script(path):
    """A startup entry that runs a script (or any program file) at login."""
    path = os.path.realpath(os.path.expanduser(str(path).strip()))
    if not os.path.isfile(path):
        return {"ok": False, "msg": "missing"}
    if "\n" in path or "\r" in path:
        return {"ok": False, "msg": "name"}
    low = path.lower()
    if os.access(path, os.X_OK):
        exe = _quote(path)
    elif low.endswith((".sh", ".bash")):
        exe = "/bin/bash " + _quote(path)
    elif low.endswith(".py"):
        exe = "/usr/bin/python3 " + _quote(path)
    else:
        return {"ok": False, "msg": "noexec"}
    d = _dir()
    os.makedirs(d, exist_ok=True)
    base = os.path.basename(path)
    slug = re.sub(r"[^A-Za-z0-9._-]+", "_", base).strip("._") or "script"
    dst = os.path.join(d, "delayos-script-%s.desktop" % slug)
    n = 2
    while os.path.exists(dst):
        e = _entry(dst)
        if e is not None and e.get(MARK) == "true" and e.get("X-DelayOS-Script") == path:
            break                          # the same script again: rewrite its entry
        dst = os.path.join(d, "delayos-script-%s-%d.desktop" % (slug, n))
        n += 1
    _write(dst, ["[Desktop Entry]", "Type=Application", "Name=" + base.replace("\n", " "),
                 "Comment=" + path, "Exec=" + exe, "Icon=application-x-shellscript", "Terminal=false",
                 "Hidden=false", MARK + "=true", "X-DelayOS-Script=" + path])
    return {"ok": True}


def added():
    """The entries this page added: file, name, icon, script (True for a script entry)."""
    res = []
    for f in sorted(glob.glob(_dir() + "/*.desktop")):
        e = _entry(f)
        if e is None or e.get(MARK) != "true":
            continue
        scr = e.get("X-DelayOS-Script", "")
        res.append({"file": os.path.basename(f), "name": e.get("Name", os.path.basename(f)), "icon": e.get("Icon", ""),
                    "script": bool(scr), "path": scr})
    res.sort(key=lambda a: a["name"].lower())
    return res


def remove(fname):
    """Remove an entry this page added (only those: the system ones are turned off on the 시작 프로그램 page)."""
    fname = os.path.basename(str(fname))
    p = os.path.join(_dir(), fname)
    e = _entry(p) if fname.endswith(".desktop") and os.path.isfile(p) else None
    if e is None or e.get(MARK) != "true":
        return {"ok": False}
    try:
        os.remove(p)
    except OSError:
        return {"ok": False}
    return {"ok": True}
