# 하는 일: 파일 형식(MIME)별 기본 앱을 읽고 바꿔요. 형식마다 열 수 있는 앱 목록, 지금 기본 앱, 확장자로 형식 찾기.
# 부르는 곳: settings/qml/pages/FileTypes.qml ("sb.filetypes.<함수>" 이름으로 불러요).
"""Default apps per file type: ~/.config/mimeapps.list [Default Applications] (+ [Added Associations]),
the same file and keys KDE's file association window writes.

Handlers come from every .desktop file's MimeType= (aliases folded into the canonical type, shared-mime-info
`aliases`), descriptions from /usr/share/mime/<type>.xml (comment in the UI language), extensions from `globs2`.
All of it is built once and kept while the application dirs and the mime database are unchanged (one stat each)."""
import os
import re
import threading

from syskit import sh

MIME_DIR = "/usr/share/mime"
_MIME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*/[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*$")
_ID_RE = re.compile(r"^[A-Za-z0-9._+-]+\.desktop$")

try:                           # descriptions in the UI language (comment xml:lang="ko" in a Korean session)
    from i18n import locale_code as _lc
    _LC = _lc()
except Exception:
    _LC = "en_US"

# shown first (Windows' 기본 앱 lists the common ones at the top): (group, mime)
COMMON = [
    ("photo", "image/jpeg"), ("photo", "image/png"), ("photo", "image/webp"), ("photo", "image/gif"),
    ("video", "video/mp4"), ("video", "video/x-matroska"), ("video", "video/webm"),
    ("music", "audio/mpeg"), ("music", "audio/flac"), ("music", "audio/ogg"),
    ("doc", "application/pdf"), ("doc", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"),
    ("doc", "text/plain"),
    ("archive", "application/zip"), ("archive", "application/x-7z-compressed"),
    ("web", "text/html"),
]

_lock = threading.Lock()
_cache = {"key": None, "db": None}


def _cfg_home():
    return os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")


def _data_home():
    return os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")


def _app_dirs():
    from desktopdb import DIRS
    return DIRS


def _stamp():
    """mtimes of the application dirs and the mime database: the cache key (a few stats, no listing)"""
    k = []
    for d in list(_app_dirs()) + [MIME_DIR]:
        try:
            k.append(os.stat(d).st_mtime_ns)
        except OSError:
            k.append(0)
    return tuple(k)


def _read_lines(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError:
        return []


def _aliases():
    al = {}
    for l in _read_lines(os.path.join(MIME_DIR, "aliases")):
        p = l.split()
        if len(p) == 2:
            al[p[0]] = p[1]
    return al


def _globs():
    """mime -> ["jpg", "jpeg"] (heaviest first) and ext -> (weight, mime), from globs2 ("weight:mime:glob")"""
    by_mime, by_ext = {}, {}
    for l in _read_lines(os.path.join(MIME_DIR, "globs2")):
        if not l or l.startswith("#"):
            continue
        p = l.split(":")
        if len(p) < 3:
            continue
        try:
            w = int(p[0])
        except ValueError:
            w = 50
        mime, g = p[1], p[2]
        if not g.startswith("*.") or any(c in g[2:] for c in "*?["):
            continue
        ext = g[2:].lower()
        lst = by_mime.setdefault(mime, [])
        if ext not in lst:
            lst.append(ext)
        if ext not in by_ext or w > by_ext[ext][0]:
            by_ext[ext] = (w, mime)
    return by_mime, by_ext


_C_RE = re.compile(r'<comment(?:\s+xml:lang="([^"]+)")?\s*>([^<]*)</comment>')
_GI_RE = re.compile(r'<generic-icon\s+name="([^"]+)"')
_I_RE = re.compile(r'<icon\s+name="([^"]+)"')


def _mime_info(mime):
    """(description, icon) from /usr/share/mime/<type>.xml"""
    try:
        with open(os.path.join(MIME_DIR, mime + ".xml"), encoding="utf-8", errors="replace") as f:
            txt = f.read()
    except OSError:
        return "", ""
    want = [_LC, _LC.split("_")[0]] if not _LC.startswith("en") else []
    found, plain = {}, ""
    for lang, text in _C_RE.findall(txt):
        if not lang:
            plain = plain or text
        else:
            found.setdefault(lang, text)
    desc = next((found[w] for w in want if w in found), plain)
    m = _I_RE.search(txt) or _GI_RE.search(txt)
    return desc.strip(), (m.group(1) if m else "")


def _icon_names():
    """names in the Breeze mimetypes icons (one listing), to fall back to a generic icon for a type it lacks"""
    for d in ("/usr/share/icons/breeze/mimetypes/32", "/usr/share/icons/breeze/mimetypes/64"):
        try:
            return set(n.rsplit(".", 1)[0] for n in os.listdir(d))
        except OSError:
            continue
    return None


def _build():
    from desktopdb import parse_desktop, name_of
    aliases = _aliases()
    apps, handlers = {}, {}
    seen = set()
    for d in _app_dirs():
        try:
            names = sorted(os.listdir(d))
        except OSError:
            continue
        for fn in names:
            if not fn.endswith(".desktop") or fn in seen:
                continue
            seen.add(fn)                     # the first dir wins (user files over system ones), as XDG says
            e = parse_desktop(os.path.join(d, fn))
            if not e or e.get("Type", "Application") != "Application" or e.get("Hidden") == "true":
                continue
            mt = e.get("MimeType", "")      # (an app without it is still kept: mimeapps.list may name it)
            try:
                pref = int(e.get("InitialPreference") or e.get("X-KDE-InitialPreference") or 0)
            except ValueError:
                pref = 0
            apps[fn] = {"n": name_of(e) or fn[:-8], "i": e.get("Icon", ""), "p": pref, "h": e.get("NoDisplay") == "true"}
            for m in mt.split(";"):
                m = aliases.get(m.strip(), m.strip())
                if m and not m.startswith("x-scheme-handler/") and _MIME_RE.match(m):
                    lst = handlers.setdefault(m, [])
                    if fn not in lst:
                        lst.append(fn)
    exts, by_ext = _globs()
    icons = _icon_names()
    info = {}
    for m in set(handlers) | set(aliases.get(c[1], c[1]) for c in COMMON):
        desc, ic = _mime_info(m)
        name = m.replace("/", "-")
        if icons is not None:
            gen = m.split("/")[0] + "-x-generic"
            ic = next((x for x in (ic, name, gen, "unknown") if x and x in icons), "unknown")
        else:
            ic = ic or name
        info[m] = {"d": desc or m, "e": exts.get(m, [])[:6], "ic": ic}
    return {"apps": apps, "handlers": handlers, "info": info, "aliases": aliases, "by_ext": by_ext}


def _db():
    k = _stamp()
    with _lock:
        if _cache["key"] != k or _cache["db"] is None:
            _cache["db"] = _build()            # a new dict: a caller still reading the old one is not disturbed
            _cache["key"] = k
        return _cache["db"]


# ---- mimeapps.list ------------------------------------------------------------------------------------
def _mimeapps_files():
    """XDG precedence: config home, config dirs, data home, data dirs; desktop-specific (kde-) before plain"""
    desk = [x.lower() for x in os.environ.get("XDG_CURRENT_DESKTOP", "KDE").split(":") if x]
    def pair(d):
        return [os.path.join(d, x + "-mimeapps.list") for x in desk] + [os.path.join(d, "mimeapps.list")]
    files = pair(_cfg_home())
    for d in (os.environ.get("XDG_CONFIG_DIRS") or "/etc/xdg").split(":"):
        files += pair(d)
    files += pair(os.path.join(_data_home(), "applications"))
    for d in (os.environ.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share").split(":"):
        files += pair(os.path.join(d, "applications"))
    return files


def _parse_groups(path):
    g, res = None, {}
    for l in _read_lines(path):
        s = l.strip()
        if s.startswith("[") and s.endswith("]"):
            g = s[1:-1]
            res.setdefault(g, {})
        elif g and "=" in s and not s.startswith("#"):
            k, v = s.split("=", 1)
            res[g][k.strip()] = [x for x in v.strip().split(";") if x]
    return res


def _defaults(db):
    """mime -> current default desktop id (the first file that names an installed one), else the user's/system's
    first added association, else the handler with the highest InitialPreference (what KDE's KService picks)"""
    al, apps = db["aliases"], db["apps"]
    defs, added, removed = {}, {}, {}
    for f in _mimeapps_files():
        gs = _parse_groups(f)
        for m, ids in gs.get("Removed Associations", {}).items():
            removed.setdefault(al.get(m, m), set()).update(ids)
        for m, ids in gs.get("Default Applications", {}).items():
            m = al.get(m, m)
            if m not in defs:
                hit = next((i for i in ids if i in apps and i not in removed.get(m, ())), None)
                if hit:
                    defs[m] = hit
        for m, ids in gs.get("Added Associations", {}).items():
            m = al.get(m, m)
            for i in ids:
                if i in apps and i not in removed.get(m, ()):
                    added.setdefault(m, [])
                    if i not in added[m]:
                        added[m].append(i)
    return defs, added, removed


def _handlers(db, added, removed, m):
    lst = [i for i in added.get(m, [])] + [i for i in db["handlers"].get(m, []) if i not in added.get(m, [])]
    return [i for i in lst if i not in removed.get(m, ())]


def _current(db, defs, added, removed, m):
    if m in defs:
        return defs[m]
    if added.get(m):
        return added[m][0]
    hs = db["handlers"].get(m, [])
    hs = [i for i in hs if i not in removed.get(m, ())]
    return max(hs, key=lambda i: db["apps"][i]["p"]) if hs else ""


def _item(db, m, defs, added, removed, group=""):
    inf = db["info"].get(m) or {"d": m, "e": [], "ic": "unknown"}
    hs = _handlers(db, added, removed, m)
    cur = _current(db, defs, added, removed, m)
    hs = [i for i in hs if not db["apps"][i]["h"]]        # NoDisplay helpers only when they are the default
    if cur and cur not in hs:
        hs = [cur] + hs
    return {"m": m, "d": inf["d"], "e": inf["e"], "ic": inf["ic"], "g": group, "a": hs, "def": cur}


def list_types():
    """{common: [item], all: [item], apps: {id: {n, i}}}; item: m (mime), d (description), e (extensions),
    ic (icon), g (group of a common one), a (desktop ids that open it), def (current default id)"""
    db = _db()
    defs, added, removed = _defaults(db)
    common = [_item(db, db["aliases"].get(m, m), defs, added, removed, g) for g, m in COMMON]
    cm = set(c["m"] for c in common)
    allt = [_item(db, m, defs, added, removed) for m in db["handlers"] if m not in cm]
    allt = [x for x in allt if x["a"]]
    allt.sort(key=lambda x: (x["d"].lower(), x["m"]))
    used = set()
    for x in common + allt:
        used.update(x["a"])
    apps = {i: {"n": db["apps"][i]["n"], "i": db["apps"][i]["i"]} for i in used if i in db["apps"]}
    return {"common": common, "all": allt, "apps": apps}


def by_ext(ext):
    """'.xyz' / 'xyz' -> the type's item (from the mime database's globs, else Python's mimetypes); none: {}"""
    ext = str(ext or "").strip().lstrip("*").lstrip(".").lower()
    if not ext or len(ext) > 32 or "/" in ext:
        return {}
    db = _db()
    hit = db["by_ext"].get(ext)
    m = hit[1] if hit else ""
    if not m:
        import mimetypes
        m = mimetypes.guess_type("x." + ext, strict=False)[0] or ""
    if not m:
        return {}
    m = db["aliases"].get(m, m)
    defs, added, removed = _defaults(db)
    it = _item(db, m, defs, added, removed)
    if m not in db["info"]:
        desc, _ = _mime_info(m)
        it["d"] = desc or m
    it["names"] = {i: {"n": db["apps"][i]["n"], "i": db["apps"][i]["i"]} for i in it["a"] if i in db["apps"]}
    return it


def _set_keys(path, group, changes):
    """changes: key -> value (None removes the key); the rest of the file is kept as it is"""
    lines = _read_lines(path)
    out, g, done, start = [], None, set(), None
    for l in lines:
        s = l.strip()
        if s.startswith("[") and s.endswith("]"):
            if g == group:
                for k, v in changes.items():                 # keys the group did not have yet
                    if k not in done and v is not None:
                        out.append("%s=%s" % (k, v)); done.add(k)
            g = s[1:-1]
            if g == group:
                start = len(out)
            out.append(l)
            continue
        if g == group and "=" in s and not s.startswith("#"):
            k = s.split("=", 1)[0].strip()
            if k in changes:
                if k not in done and changes[k] is not None:
                    out.append("%s=%s" % (k, changes[k]))
                done.add(k)
                continue
        out.append(l)
    if g == group:
        for k, v in changes.items():
            if k not in done and v is not None:
                out.append("%s=%s" % (k, v)); done.add(k)
    if start is None and any(v is not None for v in changes.values()):
        while out and not out[-1].strip():
            out.pop()
        if out:
            out.append("")
        out.append("[%s]" % group)
        out += ["%s=%s" % (k, v) for k, v in changes.items() if v is not None]
    # a group left empty is kept: KDE does the same
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".delay-tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    os.replace(tmp, path)


def set_default(mime, app_id):
    """mime's default app: [Default Applications] mime=<id>; and <id> first in [Added Associations] (as KDE writes
    it). A desktop-specific user file (kde-mimeapps.list) that names the type would win, so the key goes there."""
    mime, app_id = str(mime), str(app_id)
    if not _MIME_RE.match(mime) or not _ID_RE.match(app_id):
        return {"ok": False, "error": "invalid"}
    db = _db()
    mime = db["aliases"].get(mime, mime)
    if app_id not in db["apps"]:
        return {"ok": False, "error": "unknown"}
    home = _cfg_home()
    path = os.path.join(home, "mimeapps.list")
    try:
        gs = _parse_groups(path)
        add = [app_id] + [i for i in gs.get("Added Associations", {}).get(mime, []) if i != app_id]
        _set_keys(path, "Added Associations", {mime: ";".join(add) + ";"})
        _set_keys(path, "Default Applications", {mime: app_id})
        rem = gs.get("Removed Associations", {}).get(mime)
        if rem and app_id in rem:
            left = [i for i in rem if i != app_id]
            _set_keys(path, "Removed Associations", {mime: (";".join(left) + ";") if left else None})
        for x in os.environ.get("XDG_CURRENT_DESKTOP", "KDE").split(":"):
            dp = os.path.join(home, x.lower() + "-mimeapps.list")
            if x and mime in _parse_groups(dp).get("Default Applications", {}):
                _set_keys(dp, "Default Applications", {mime: app_id})
    except OSError:
        return {"ok": False, "error": "write"}
    _rebuild_sycoca()
    defs, added, removed = _defaults(db)
    cur = _current(db, defs, added, removed, mime)
    return {"ok": cur == app_id, "def": cur}


def _rebuild_sycoca():
    """KDE apps (Dolphin's 열기) read the associations through KService's cache: refresh it in the background,
    as KDE's window does after saving (incremental, it does not hold up the answer)"""
    import subprocess
    try:
        subprocess.Popen(["kbuildsycoca6"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True)
    except Exception:
        pass


def query(mime):
    """the default the system really uses (xdg-mime), for checking"""
    if not _MIME_RE.match(str(mime)):
        return ""
    return sh(["xdg-mime", "query", "default", str(mime)], 10)[1].strip()
