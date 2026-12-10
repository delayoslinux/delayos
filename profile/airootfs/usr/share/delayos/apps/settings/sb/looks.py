# 하는 일: 글꼴(종류·크기·부드럽게 그리기·힌팅·DPI)과 마우스 포인터 모양·크기를 읽고 바꿔요. KDE의 kcm_fonts, kcm_cursortheme 창 대신이에요.
# 부르는 곳: settings/qml/pages/Fonts.qml, Cursors.qml ("sb.looks.<함수>" 이름으로 불러요).
"""Fonts and cursor themes: the keys kcm_fonts / kcm_cursortheme write, without their windows."""
import os
import struct
import threading
import zlib
from syskit import sh, kread

# role -> (config group, key, default) as kcm_fonts writes them in kdeglobals
ROLES = {
    "font": ("General", "font", "Inter,10"),
    "fixed": ("General", "fixed", "JetBrains Mono,10"),
    "smallestReadableFont": ("General", "smallestReadableFont", "Inter,8"),
    "toolBarFont": ("General", "toolBarFont", "Inter,10"),
    "menuFont": ("General", "menuFont", "Inter,10"),
    "activeFont": ("WM", "activeFont", "Inter,9"),
}
# Qt 6 QFont::toString() of a regular font: family,size,-1,5,400,0,0,0,0,0,0,0,0,0,0,1
QFONT_TAIL = ["-1", "5", "400", "0", "0", "0", "0", "0", "0", "0", "0", "0", "0", "1"]
SUBPIXEL = ("none", "rgb", "bgr")
HINTING = ("none", "slight", "medium", "full")
FC_CONF = os.path.expanduser("~/.config/fontconfig/fonts.conf")


def _kw(file, group, key, value):
    # --notify: KConfigWatcher users (plasma, kde-gtk-config) pick the change up at once
    return sh(["kwriteconfig6", "--notify", "--file", file, "--group", group, "--key", key, str(value)], 10)[0] == 0


def _notify_fonts():
    # what kcm_fonts sends: Qt apps with the KDE platform theme reload their fonts; KWin redraws the titles
    sh(["dbus-send", "--session", "--type=signal", "/KDEPlatformTheme", "org.kde.KDEPlatformTheme.refreshFonts"], 5)
    sh(["dbus-send", "--session", "--type=signal", "/KGlobalSettings",
        "org.kde.KGlobalSettings.notifyChange", "int32:1", "int32:0"], 5)
    sh(["dbus-send", "--session", "--type=signal", "/KWin", "org.kde.KWin.reloadConfig"], 5)


# ---- font families (fc-list is slow: once per process) ------------------------------------------
_fam = None
_fam_lock = threading.Lock()


def _fc(args):
    rc, o = sh(["fc-list", "--format", "%{family[0]}\\n"] + args, 30)
    return sorted(set(l.strip() for l in o.splitlines() if l.strip() and not l.startswith(".")), key=str.lower)


def families():
    global _fam
    with _fam_lock:
        if _fam is not None:
            return _fam
        from syskit import parallel
        all_, mono = parallel(lambda: _fc([":"]), lambda: _fc([":spacing=mono"]))
        res = {"all": all_, "mono": mono or all_}
        if all_:                       # a failed fc-list is asked again next time
            _fam = res
        return res


# ---- current state ----------------------------------------------------------------------------
def _parse_font(s, default):
    p = (s or default).split(",")
    fam = p[0].strip() or default.split(",")[0]
    try:
        size = float(p[1]) if len(p) > 1 and p[1] else 10.0
    except ValueError:
        size = 10.0
    if size <= 0:
        size = 10.0
    return fam, (int(size) if size == int(size) else size)


def _fc_render():
    """antialias / rgba / hintstyle from ~/.config/fontconfig/fonts.conf (what KXftConfig writes), or {}."""
    res = {}
    try:
        from xml.dom import minidom
        doc = minidom.parse(FC_CONF)
    except Exception:
        return res
    for m in doc.getElementsByTagName("match"):
        if m.getAttribute("target") != "font":
            continue
        for e in m.getElementsByTagName("edit"):
            n = e.getAttribute("name")
            vals = [c for c in e.childNodes if c.nodeType == c.ELEMENT_NODE]
            if not vals or not vals[0].firstChild:
                continue
            v = vals[0].firstChild.nodeValue.strip()
            if n == "antialias":
                res["antialias"] = v == "true"
            elif n == "rgba" and v in ("none", "rgb", "bgr", "vrgb", "vbgr"):
                res["subpixel"] = v
            elif n == "hintstyle" and v.startswith("hint"):
                res["hinting"] = v[4:]
    return res


def fonts():
    r = {}
    for role, (g, k, d) in ROLES.items():
        fam, size = _parse_font(kread("kdeglobals", g, k, ""), d)
        r[role] = {"family": fam, "size": size}
    fc = _fc_render()
    aa = kread("kdeglobals", "General", "XftAntialias", "")
    sp = kread("kdeglobals", "General", "XftSubPixel", "")
    hs = kread("kdeglobals", "General", "XftHintStyle", "")
    # no KDE value: what fontconfig renders with (Arch: grey antialiasing, slight hinting)
    r["antialias"] = (aa != "false") if aa else fc.get("antialias", True)
    r["subpixel"] = sp if sp in SUBPIXEL else fc.get("subpixel", "none")
    if r["subpixel"] not in SUBPIXEL:
        r["subpixel"] = "rgb" if r["subpixel"] == "vrgb" else "bgr" if r["subpixel"] == "vbgr" else "none"
    h = hs[4:] if hs.startswith("hint") else fc.get("hinting", "slight")
    r["hinting"] = h if h in HINTING else "slight"
    try:
        r["dpi"] = int(kread("kcmfonts", "General", "forceFontDPI", "0") or 0)
    except ValueError:
        r["dpi"] = 0
    return r


# ---- changes -------------------------------------------------------------------------------
def set_font(role, family, size):
    if role not in ROLES or not family or "," in family:
        return {"ok": False}
    try:
        size = float(size)
    except (TypeError, ValueError):
        return {"ok": False}
    if not 4 <= size <= 72:
        return {"ok": False}
    g, k, d = ROLES[role]
    p = (kread("kdeglobals", g, k, "") or d).split(",")
    # keep weight / style of the saved font, drop its style name (the new family may not have it)
    tail = p[2:16] if len(p) >= 16 else QFONT_TAIL
    val = ",".join([family, ("%d" % size) if size == int(size) else ("%g" % size)] + tail)
    if not _kw("kdeglobals", g, k, val):
        return {"ok": False}
    _notify_fonts()
    return {"ok": True}


def _write_fc(antialias, subpixel, hinting):
    """Same <match target="font"> edits KXftConfig (kcm_fonts) keeps in ~/.config/fontconfig/fonts.conf,
    so GTK and other fontconfig apps follow; other content of the file is kept."""
    from xml.dom import minidom
    ours = ("antialias", "hinting", "hintstyle", "rgba")
    doc = None
    try:
        doc = minidom.parse(FC_CONF)
        root = doc.documentElement
        if root.tagName != "fontconfig":
            doc = None
    except Exception:
        doc = None
    if doc is None:
        doc = minidom.parseString('<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd"><fontconfig/>')
        root = doc.documentElement
    for m in list(root.getElementsByTagName("match")):
        if m.parentNode is not root or m.getAttribute("target") != "font":
            continue
        edits = [c for c in m.childNodes if c.nodeType == c.ELEMENT_NODE]
        if edits and all(c.tagName == "edit" and c.getAttribute("name") in ours for c in edits):
            root.removeChild(m)

    def add(name, kind, value):
        m = doc.createElement("match")
        m.setAttribute("target", "font")
        e = doc.createElement("edit")
        e.setAttribute("name", name)
        e.setAttribute("mode", "assign")
        v = doc.createElement(kind)
        v.appendChild(doc.createTextNode(value))
        e.appendChild(v)
        m.appendChild(e)
        root.appendChild(m)
    add("antialias", "bool", "true" if antialias else "false")
    add("hinting", "bool", "false" if hinting == "none" else "true")
    add("hintstyle", "const", "hint" + hinting)
    add("rgba", "const", subpixel)
    os.makedirs(os.path.dirname(FC_CONF), exist_ok=True)
    tmp = FC_CONF + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(doc.toprettyxml(indent=" ") if not os.path.isfile(FC_CONF) else doc.toxml())
    os.replace(tmp, FC_CONF)


def set_render(what, value):
    cur = fonts()
    aa, sp, hs = cur["antialias"], cur["subpixel"], cur["hinting"]
    if what == "antialias":
        aa = bool(value)
    elif what == "subpixel" and value in SUBPIXEL:
        sp = value
    elif what == "hinting" and value in HINTING:
        hs = value
    else:
        return {"ok": False}
    ok = _kw("kdeglobals", "General", "XftAntialias", "true" if aa else "false")
    ok = _kw("kdeglobals", "General", "XftSubPixel", sp) and ok
    ok = _kw("kdeglobals", "General", "XftHintStyle", "hint" + hs) and ok
    try:
        _write_fc(aa, sp, hs)
    except Exception:
        ok = False
    _notify_fonts()
    return {"ok": ok}


def set_dpi(dpi):
    try:
        dpi = int(dpi)
    except (TypeError, ValueError):
        return {"ok": False}
    if dpi != 0 and not 50 <= dpi <= 400:
        return {"ok": False}
    ok = _kw("kcmfonts", "General", "forceFontDPI", dpi)
    if os.environ.get("XDG_SESSION_TYPE") == "wayland":
        _kw("kcmfonts", "General", "forceFontDPIWayland", dpi)    # the key older Plasma read on Wayland
    return {"ok": ok}


# ---- cursor themes -----------------------------------------------------------------------
ICON_DIRS = [os.path.expanduser("~/.local/share/icons"), os.path.expanduser("~/.icons"), "/usr/share/icons"]
PREVIEW_DIR = os.path.expanduser("~/.cache/delayos/cursor-preview")


def _theme_name(path, fallback):
    try:
        from i18n import locale_code
        code = locale_code()
    except Exception:
        code = "ko_KR"
    keys = ["Name[%s]" % code, "Name[%s]" % code.split("_")[0], "Name"]
    found = {}
    try:
        grp = ""
        with open(os.path.join(path, "index.theme"), encoding="utf-8", errors="replace") as f:
            for ln in f:
                ln = ln.strip()
                if ln.startswith("["):
                    grp = ln
                elif grp == "[Icon Theme]" and "=" in ln:
                    k, v = ln.split("=", 1)
                    if k.strip() in keys:
                        found[k.strip()] = v.strip()
    except OSError:
        pass
    for k in keys:
        if found.get(k):
            return found[k]
    return fallback


def _png(w, h, rgba):
    def chunk(t, d):
        c = t + d
        return struct.pack(">I", len(d)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def _xcursor_png(src, want=32):
    """The image nearest `want` px of an Xcursor file as PNG bytes, or None."""
    with open(src, "rb") as f:
        data = f.read()
    if data[:4] != b"Xcur":
        return None
    hsize, _, ntoc = struct.unpack_from("<III", data, 4)
    best = None
    for i in range(ntoc):
        typ, sub, pos = struct.unpack_from("<III", data, hsize + i * 12)
        if typ == 0xFFFD0002 and (best is None or abs(sub - want) < abs(best[0] - want)):
            best = (sub, pos)
    if not best:
        return None
    _, _, _, _, w, h = struct.unpack_from("<IIIIII", data, best[1])
    off = best[1] + 36
    if w * h == 0 or w > 512 or h > 512 or off + w * h * 4 > len(data):
        return None
    px = bytearray(w * h * 4)
    for i in range(w * h):
        b, g, r, a = data[off + i * 4:off + i * 4 + 4]       # premultiplied ARGB, little endian
        if a:
            r, g, b = min(255, r * 255 // a), min(255, g * 255 // a), min(255, b * 255 // a)
        px[i * 4:i * 4 + 4] = bytes((r, g, b, a))
    return _png(w, h, bytes(px))


def _preview(theme_id, path):
    src = os.path.join(path, "cursors", "left_ptr")
    if not os.path.exists(src):
        src = os.path.join(path, "cursors", "default")
    try:
        mt = int(os.stat(src).st_mtime)
    except OSError:
        return ""
    dst = os.path.join(PREVIEW_DIR, "%s-%d.png" % (theme_id, mt))
    if os.path.isfile(dst):
        return dst
    try:
        png = _xcursor_png(src)
        if not png:
            return ""
        os.makedirs(PREVIEW_DIR, exist_ok=True)
        for old in os.listdir(PREVIEW_DIR):       # an older preview of the same theme
            if old.startswith(theme_id + "-") and old[len(theme_id) + 1:-4].isdigit():
                try:
                    os.remove(os.path.join(PREVIEW_DIR, old))
                except OSError:
                    pass
        with open(dst + ".tmp", "wb") as f:
            f.write(png)
        os.replace(dst + ".tmp", dst)
        return dst
    except Exception:
        return ""


def cursors():
    cur = kread("kcminputrc", "Mouse", "cursorTheme", "breeze_cursors") or "breeze_cursors"
    try:
        size = int(kread("kcminputrc", "Mouse", "cursorSize", "24") or 24)
    except ValueError:
        size = 24
    seen, themes = set(), []
    for d in ICON_DIRS:
        try:
            names = os.listdir(d)
        except OSError:
            continue
        for n in names:
            p = os.path.join(d, n)
            if n in seen or n == "default" or not os.path.isdir(os.path.join(p, "cursors")):
                continue
            seen.add(n)
            themes.append({"id": n, "name": _theme_name(p, n), "path": p})
    from syskit import parallel
    previews = parallel(*[(lambda t=t: _preview(t["id"], t["path"])) for t in themes]) if themes else []
    for t, pv in zip(themes, previews):
        t["preview"] = pv
        del t["path"]
    themes.sort(key=lambda t: (t["id"] != cur, t["name"].lower()))
    return {"current": cur, "size": size, "themes": themes}


def set_cursor(theme, size):
    try:
        size = int(size)
    except (TypeError, ValueError):
        return {"ok": False}
    if not theme or "/" in theme or not 8 <= size <= 256:
        return {"ok": False}
    if not any(os.path.isdir(os.path.join(d, theme, "cursors")) for d in ICON_DIRS):
        return {"ok": False}
    # plasma-apply-cursortheme has no size option (12-11: "--size N" was ignored and the size never saved):
    # the size is written to kcminputrc and announced with KGlobalSettings' CursorChanged first, then the theme
    if str(kread("kcminputrc", "Mouse", "cursorSize", "24")) != str(size):
        rc, _ = sh(["kwriteconfig6", "--file", "kcminputrc", "--group", "Mouse", "--key", "cursorSize", "--notify", str(size)], 10)
        if rc != 0:
            return {"ok": False}
        sh(["busctl", "--user", "emit", "/KGlobalSettings", "org.kde.KGlobalSettings", "notifyChange", "ii", "5", "0"], 5)
    rc, _ = sh(["plasma-apply-cursortheme", theme], 20)
    # plasma-apply-cursortheme exits 0 also when the theme is already set; check what is saved
    ok = (rc == 0 or kread("kcminputrc", "Mouse", "cursorTheme", "") == theme) \
        and str(kread("kcminputrc", "Mouse", "cursorSize", "")) == str(size)
    return {"ok": ok}
