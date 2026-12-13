# 하는 일: 접근성 설정을 읽고 바꿔요. 돋보기, 색 반전, 색 필터, 마우스 포인터 크기, 고정 키·필터 키·토글 키, 시각적 경고음.
# 부르는 곳: settings/qml/pages/Accessibility.qml ("sb.access.<함수>" 이름으로 불러요).
"""Accessibility: KWin effects (zoom, invert, colorblindnesscorrection: kwinrc [Plugins] + load/unload over
D-Bus, live), pointer size (kcminputrc [Mouse] cursorSize + KGlobalSettings notifyChange), keyboard aids and
the visible bell (kaccessrc, written with --notify: KWin's sticky/slow/bounce keys plugins watch the file)."""
import os
from syskit import sh, kread, have

EFFECTS = ("zoom", "invert", "colorblindnesscorrection")
# KWin's invert effect starts switched off at every login (its shortcut turns it on): this entry turns it on
INVERT_AUTOSTART = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"),
                                "autostart", "delay-invert.desktop")
INVOKE_INVERT = ["busctl", "--user", "call", "org.kde.kglobalaccel", "/component/kwin",
                 "org.kde.kglobalaccel.Component", "invokeShortcut", "s", "Invert"]
KEYS = {  # page key -> (kaccessrc group, key, default)
    "sticky": ("Keyboard", "StickyKeys", False),
    "gestures": ("Keyboard", "Gestures", False),
    "slow": ("Keyboard", "SlowKeys", False),
    "bounce": ("Keyboard", "BounceKeys", False),
    "toggle": ("Keyboard", "ToggleKeysBeep", False),
    "bell": ("Bell", "VisibleBell", False),
}
CURSOR_SIZES = (24, 32, 48, 64, 96)


def _b(file, group, key, default):
    return kread(file, group, key, "true" if default else "false").lower() == "true"


def state():
    try:
        mode = int(kread("kwinrc", "Effect-colorblindnesscorrection", "Mode", "0"))
    except ValueError:
        mode = 0
    try:
        cursor = int(kread("kcminputrc", "Mouse", "cursorSize", "24"))
    except ValueError:
        cursor = 24
    try:
        motion = float(kread("kdeglobals", "KDE", "AnimationDurationFactor", "0.25")) > 0
    except ValueError:
        motion = True
    r = {
        # zoom and invert are on by default in KWin (Win+= / Meta+Ctrl+I work without a setting);
        # "invert" here = the screen is inverted from login on (our autostart entry)
        "zoom": _b("kwinrc", "Plugins", "zoomEnabled", True),
        "invert": _b("kwinrc", "Plugins", "invertEnabled", True) and os.path.isfile(INVERT_AUTOSTART),
        "filter": _b("kwinrc", "Plugins", "colorblindnesscorrectionEnabled", False),
        "filterMode": mode if mode in (0, 1, 2) else 0,
        "cursor": cursor,
        "motion": motion,
        "orca": have("orca"),
    }
    for k, (g, key, d) in KEYS.items():
        r[k] = _b("kaccessrc", g, key, d)
    return r


def _effects(method, name):
    """isEffectLoaded / loadEffect answer a boolean ("b true"); the others only succeed or fail."""
    rc, o = sh(["busctl", "--user", "call", "org.kde.KWin", "/Effects", "org.kde.kwin.Effects", method, "s", name], 10)
    if method in ("isEffectLoaded", "loadEffect"):
        return rc == 0 and o.strip() == "b true"
    return rc == 0


def _kw(file, group, key, value, notify=True):
    # kwinrc is written without --notify: the effect is loaded or unloaded here, in a known order
    return sh(["kwriteconfig6"] + (["--notify"] if notify else []) + ["--file", file, "--group", group, "--key", key, value], 10)[0] == 0


def set_effect(name, on):
    """name: zoom | invert | colorblindnesscorrection. Saved for the next login and applied now."""
    if name not in EFFECTS:
        return {"ok": False}
    on = bool(on)
    if name == "invert":
        return _set_invert(on)
    if not _kw("kwinrc", "Plugins", name + "Enabled", "true" if on else "false", False):
        return {"ok": False}
    if on:
        ok = _effects("isEffectLoaded", name) or _effects("loadEffect", name)
    else:
        _effects("unloadEffect", name)
        ok = not _effects("isEffectLoaded", name)
    return {"ok": ok}


def _set_invert(on):
    # the effect itself stays enabled (KWin's default, so Meta+Ctrl+I keeps working); a freshly loaded
    # effect is not inverting: off = load it anew, on = load it anew and turn it on with its own shortcut action
    if not on:
        try:
            os.remove(INVERT_AUTOSTART)
        except OSError:
            pass
        _effects("unloadEffect", "invert")     # also ends an inversion made with Meta+Ctrl+I
        if _b("kwinrc", "Plugins", "invertEnabled", True):
            _effects("loadEffect", "invert")
        return {"ok": not os.path.exists(INVERT_AUTOSTART)}
    if not _kw("kwinrc", "Plugins", "invertEnabled", "true", False):
        return {"ok": False}
    _effects("unloadEffect", "invert")
    if not _effects("loadEffect", "invert"):
        return {"ok": False}
    if sh(INVOKE_INVERT, 10)[0] != 0:
        return {"ok": False}
    try:
        os.makedirs(os.path.dirname(INVERT_AUTOSTART), exist_ok=True)
        with open(INVERT_AUTOSTART + ".tmp", "w", encoding="utf-8") as f:
            f.write("[Desktop Entry]\nType=Application\nName=DelayOS colour inversion\n"
                    "Comment=Settings > Accessibility > Colour inversion: turns KWin's invert effect on at login\n"
                    "Exec=sh -c \"sleep 3; " + " ".join(INVOKE_INVERT) + "\"\n"
                    "NoDisplay=true\nX-KDE-autostart-phase=2\n")
        os.replace(INVERT_AUTOSTART + ".tmp", INVERT_AUTOSTART)
    except OSError:
        pass                                  # on now; only the next login would start without it
    return {"ok": True}


def set_filter_mode(mode):
    """0 protanopia (red weak), 1 deuteranopia (green weak), 2 tritanopia (blue-yellow)."""
    try:
        mode = int(mode)
    except (TypeError, ValueError):
        return {"ok": False}
    if mode not in (0, 1, 2) or not _kw("kwinrc", "Effect-colorblindnesscorrection", "Mode", str(mode), False):
        return {"ok": False}
    if _b("kwinrc", "Plugins", "colorblindnesscorrectionEnabled", False):
        _effects("reconfigureEffect", "colorblindnesscorrection")
    return {"ok": True}


def set_cursor_size(px):
    try:
        px = int(px)
    except (TypeError, ValueError):
        return {"ok": False}
    if px not in CURSOR_SIZES or not _kw("kcminputrc", "Mouse", "cursorSize", str(px)):
        return {"ok": False}
    # KWin and Plasma load the pointer again on KGlobalSettings' CursorChanged (5), as plasma-apply-cursortheme does
    sh(["busctl", "--user", "emit", "/KGlobalSettings", "org.kde.KGlobalSettings", "notifyChange", "ii", "5", "0"], 5)
    return {"ok": True}


def set_key(name, on):
    k = KEYS.get(name)
    if not k:
        return {"ok": False}
    g, key, _ = k
    if not _kw("kaccessrc", g, key, "true" if on else "false"):
        return {"ok": False}
    sh(["busctl", "--user", "call", "org.kde.KWin", "/KWin", "org.kde.KWin", "reconfigure"], 10)
    return {"ok": True}
