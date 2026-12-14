# 하는 일: 겉모습 설정을 읽고 바꿔요. 라이트/다크 모드, 강조색, 배경 화면, 독/작업 표시줄, 애니메이션 속도.
# 부르는 곳: settings/qml/components/Appearance.qml과 pages/Background.qml, Colours.qml, Personalisation.qml
#   ("sb.appearance.<함수>" 이름으로 불러요).
"""Personalisation: dark/light/auto, accent colour, wallpapers (day/night packages), dock vs taskbar."""
import json
import os
import re
import glob
from syskit import sh, out, kread, kwrite, read_accent

DARK_SCHEME = "DelayDark"
LIGHT_SCHEME = "DelayLight"
DEFAULT_ACCENT = "#4D6BFE"   # DelayUI Theme.accent; read_accent() is "" until the user picks a colour
DARK_LNF = "org.delayos.dark.desktop"
LIGHT_LNF = "org.delayos.light.desktop"
SCHEME_DIRS = [os.path.expanduser("~/.local/share/color-schemes"), "/usr/share/color-schemes"]
IMG_EXT = (".png", ".jpg", ".jpeg", ".webp", ".svg", ".avif", ".jxl")


def _t(key, d=""):
    return kread("delayosrc", "Appearance", key, d)


def state():
    scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME)
    mode = _t("Mode", "")
    if mode not in ("light", "dark", "auto"):
        mode = "light" if "light" in scheme.lower() else "dark"
    # delay-shell-layout owns these keys ("layout", "autohide"); "Layout" is what older builds of this page wrote
    layout = kread("delayosrc", "Shell", "layout", "") or kread("delayosrc", "Shell", "Layout", "taskbar")
    return {
        "mode": mode, "scheme": scheme, "accent": read_accent() or DEFAULT_ACCENT,
        "accentName": _t("AccentName", "블루"),
        "layout": layout if layout in ("split", "dock", "taskbar") else "taskbar",
        "autohide": kread("delayosrc", "Shell", "autohide", "false") == "true",
        "wallpaper": current_wallpaper() or _default_wallpaper(),
        "allapps": allapps_style(),
        "motion": motion_level(),
    }


# ---- 애니메이션 효과 (GitHub issue #1) -----------------------------------------------------------
# KDE's animation speed, kdeglobals [KDE] AnimationDurationFactor: KWin's window animations (open, close,
# minimise, maximise), Plasma and the DelayOS apps follow it. DelayOS default 0.25 (/etc/xdg/kdeglobals);
# 게임 모드 and 절전 set 0 for a while and put the user's own value back afterwards.
MOTION = {"on": "0.25", "fast": "0.125", "off": "0"}


def motion_level():
    try:
        f = float(kread("kdeglobals", "KDE", "AnimationDurationFactor", "0.25"))
    except ValueError:
        return "on"
    return "off" if f <= 0 else "fast" if f < 0.2 else "on"


def set_motion(level):
    v = MOTION.get(level)
    if v is None:
        return {"ok": False}
    # --notify: KWin and Plasma take the new speed at once (no new login)
    rc, _ = sh(["kwriteconfig6", "--notify", "--file", "kdeglobals", "--group", "KDE",
                "--key", "AnimationDurationFactor", v], 10)
    return {"ok": rc == 0}


def _scheme_path(name):
    for d in SCHEME_DIRS:
        p = os.path.join(d, name + ".colors")
        if os.path.isfile(p):
            return p
    return None


def _hex_rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


# 색 구성표 파일을 내 폴더로 복사하면서, 강조색이 들어가는 줄만 새 색으로 바꿔요.
def _write_scheme_accent(name, hexcol):
    """Copy the scheme to ~/.local/share/color-schemes with every accent role replaced."""
    # always from the scheme DelayOS ships: a copy made here before kept its old colours for good (the
    # copy in ~/.local wins over /usr/share), so a new DelayDark never reached anyone who had picked an accent
    # 원본은 항상 /usr/share 것을 써요. 내 폴더 복사본을 원본으로 쓰면 DelayOS가 색을 고쳐도 영영 안 바뀌어요.
    src = os.path.join(SCHEME_DIRS[1], name + ".colors")
    if not os.path.isfile(src):
        src = _scheme_path(name)
    if not src:
        return False
    r, g, b = _hex_rgb(hexcol)
    acc = "%d,%d,%d" % (r, g, b)
    dark = "light" not in name.lower()
    # the scheme's View background (DelayUI Theme.card): the soft selection sits on lists
    base = (42, 42, 46) if dark else (255, 255, 255)
    soft = "%d,%d,%d" % tuple(round(base[i] + ([r, g, b][i] - base[i]) * 0.22) for i in range(3))
    # links as DelayUI Theme.accentText: lightened on dark surfaces so the blue reads, the accent itself on light ones
    link = "%d,%d,%d" % tuple(min(255, round(c + (255 - c) * (0.32 if dark else 0))) for c in (r, g, b))
    with open(src, encoding="utf-8") as f:
        lines = f.read().splitlines()
    group = ""
    res = []
    for ln in lines:
        m = re.match(r"^\[(.*)\]$", ln)
        if m:
            group = m.group(1)
        elif "=" in ln:
            k = ln.split("=", 1)[0]
            if k in ("DecorationFocus", "DecorationHover"):
                ln = k + "=" + acc
            elif group.startswith("Colors:") and k == "ForegroundActive" and group != "Colors:Selection":
                ln = k + "=" + acc
            elif group.startswith("Colors:") and k == "ForegroundLink" and group != "Colors:Selection":
                ln = k + "=" + link
            elif group == "Colors:Selection" and k == "BackgroundNormal":
                ln = k + "=" + acc
            elif group == "Colors:Selection" and k == "BackgroundAlternate":
                ln = k + "=" + soft
        res.append(ln)
    os.makedirs(SCHEME_DIRS[0], exist_ok=True)
    dst = os.path.join(SCHEME_DIRS[0], name + ".colors")
    with open(dst + ".tmp", "w", encoding="utf-8") as f:
        f.write("\n".join(res) + "\n")
    os.replace(dst + ".tmp", dst)
    return True


def _apply_scheme(name, hexcol):
    _write_scheme_accent(DARK_SCHEME, hexcol)
    _write_scheme_accent(LIGHT_SCHEME, hexcol)
    if not _scheme_path(name):
        name = "BreezeLight" if "Light" in name else "BreezeDark"
    # plasma-apply-colorscheme ignores the scheme name when --accent-color is given (Plasma 6.5+),
    # so the scheme and the accent are applied with two calls
    if kread("kdeglobals", "General", "ColorScheme", "") != name:
        sh(["plasma-apply-colorscheme", name], 20)
    sh(["plasma-apply-colorscheme", "--accent-color", hexcol], 20)
    # make the accent explicit for everything that reads kdeglobals (DelayUI Theme, shell plasmoids, our apps)
    kwrite("kdeglobals", "General", "AccentColor", "%d,%d,%d" % _hex_rgb(hexcol))
    kwrite("kdeglobals", "General", "LastUsedCustomAccentColor", "%d,%d,%d" % _hex_rgb(hexcol))
    # plasmashell reloads its palette on plasma-apply-colorscheme's own notification, which reaches it
    # before the new colours are in kdeglobals: the dock / top bar then showed the previous accent
    # (always one change behind). Announce the palette once more now that everything is written.
    # 색을 다 쓴 뒤에 한 번 더 알려요. 안 그러면 독과 상단 바가 한 박자 늦은 색을 보여요.
    sh(["dbus-send", "--session", "--type=signal", "/KGlobalSettings",
        "org.kde.KGlobalSettings.notifyChange", "int32:0", "int32:0"], 5)
    return True


# DelayOS가 색 구성표를 고친 뒤 로그인할 때 한 번 불려요 (delay-shell-layout sync-look). 지금 모드와 강조색 그대로 다시 적용해요.
def reapply_scheme():
    """Apply the shipped DelayDark / DelayLight again with the current accent: kdeglobals keeps a copy of the
    colours from the last apply, so a changed scheme file shows only after this (delay-shell-layout sync-look,
    once per scheme revision). Another scheme the user picked is left alone."""
    scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME)
    if scheme not in (DARK_SCHEME, LIGHT_SCHEME):
        return {"ok": False}
    acc = read_accent() or DEFAULT_ACCENT
    if not re.match(r"^#?[0-9A-Fa-f]{6}$", acc):
        acc = DEFAULT_ACCENT
    if not acc.startswith("#"):
        acc = "#" + acc
    return {"ok": bool(_apply_scheme(scheme, acc.upper()))}


def set_accent(hexcol, name=""):
    hexcol = hexcol.upper()
    kwrite("delayosrc", "Appearance", "Accent", hexcol)
    if name:
        kwrite("delayosrc", "Appearance", "AccentName", name)
    scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME)
    if scheme not in (DARK_SCHEME, LIGHT_SCHEME):
        scheme = DARK_SCHEME
    _apply_scheme(scheme, hexcol)
    return {"ok": True}


def set_mode(mode):
    kwrite("delayosrc", "Appearance", "Mode", mode)
    acc = read_accent() or DEFAULT_ACCENT
    if mode == "auto":
        # Plasma 6.5+: automatic light/dark look-and-feel switching by sunset/sunrise
        kwrite("kdeglobals", "KDE", "AutomaticLookAndFeel", "true")
        kwrite("kdeglobals", "KDE", "DefaultLightLookAndFeel", LIGHT_LNF)
        kwrite("kdeglobals", "KDE", "DefaultDarkLookAndFeel", DARK_LNF)
        h = int(out(["date", "+%H"]) or 12)
        _apply_scheme(LIGHT_SCHEME if 7 <= h < 18 else DARK_SCHEME, acc)
    else:
        kwrite("kdeglobals", "KDE", "AutomaticLookAndFeel", "false")
        _apply_scheme(DARK_SCHEME if mode == "dark" else LIGHT_SCHEME, acc)
    # wallpaper packages with images_dark switch with the colour scheme automatically;
    # re-apply the current one so plain images get their day/night sibling as well
    cur = current_wallpaper()
    if cur:
        sh(["plasma-apply-wallpaperimage", cur], 20)
    return {"ok": True}


# ---- wallpapers ---------------------------------------------------------------
def _pick(folder):
    if not os.path.isdir(folder):
        return ""
    best, area = "", -1
    for f in os.listdir(folder):
        if not f.lower().endswith(IMG_EXT):
            continue
        m = re.match(r"(\d+)x(\d+)", f)
        a = int(m.group(1)) * int(m.group(2)) if m else 1
        if f.lower().endswith(".svg"):
            a = 10 ** 9
        if a > area:
            best, area = os.path.join(folder, f), a
    return best


# 주의(성능): 이걸 바꾸면 느려져요 — 미리 보기에는 1280px에 가까운 작은 그림을 골라요. 큰 원본은 읽는 데 오래 걸려요.
def _thumb(folder):
    """Smallest raster near 1280 px for fast thumbnails."""
    if not os.path.isdir(folder):
        return ""
    cands = []
    for f in os.listdir(folder):
        m = re.match(r"(\d+)x(\d+)", f)
        if m and f.lower().endswith(IMG_EXT):
            cands.append((abs(int(m.group(1)) - 1280), os.path.join(folder, f)))
    return sorted(cands)[0][1] if cands else _pick(folder)


def wallpapers():
    res = []
    dirs = [os.path.expanduser("~/.local/share/wallpapers"), "/usr/share/wallpapers"]
    seen = set()
    try:                       # the wallpaper's Korean name only in a Korean session
        from i18n import locale_code
        code = locale_code()
    except Exception:
        code = "en_US"
    for d in dirs:
        for pkg in sorted(glob.glob(d + "/*")):
            base = os.path.basename(pkg)
            if base in seen:
                continue
            if os.path.isdir(pkg):
                day = _thumb(pkg + "/contents/images")
                night = _thumb(pkg + "/contents/images_dark")
                if not day and not night:
                    continue
                name = base
                try:
                    with open(pkg + "/metadata.json", encoding="utf-8") as f:
                        kp = json.load(f).get("KPlugin", {})
                        name = (not code.startswith("en") and (kp.get("Name[%s]" % code) or kp.get("Name[%s]" % code.split("_")[0]))) or kp.get("Name") or base
                except Exception:
                    pass
                res.append({"id": pkg, "name": name, "day": day or night, "night": night or day,
                            "delay": base.lower().startswith("delay")})
            elif pkg.lower().endswith(IMG_EXT):
                res.append({"id": pkg, "name": os.path.splitext(base)[0], "day": pkg, "night": pkg, "delay": False})
            seen.add(base)
    res.sort(key=lambda w: (not w["delay"], ))
    return res


# 지금 배경은 Plasma 설정 파일을 직접 읽어서 알아내요(프로그램을 따로 띄우지 않아요).
def _default_wallpaper():
    # nothing chosen yet (fresh install): the shell draws DelayOrbit, so the page marks that one, not the first in the list
    for n in ("DelayOrbit", "DelaySignal"):
        for d in (os.path.expanduser("~/.local/share/wallpapers"), "/usr/share/wallpapers"):
            if os.path.isdir(os.path.join(d, n)):
                return os.path.join(d, n)
    return ""


def current_wallpaper():
    # the native shell draws the wallpaper of delayosrc [Appearance] Wallpaper (set_wallpaper); Plasma's file
    # still names the one from before the switch, so the Background page marked the wrong picture
    if os.path.exists(os.path.expanduser("~/.config/delayos/shell-native")):
        v = kread("delayosrc", "Appearance", "Wallpaper", "")
        if v:
            return v.replace("file://", "").rstrip("/")
    p = os.path.expanduser("~/.config/plasma-org.kde.plasma.desktop-appletsrc")
    try:
        with open(p, encoding="utf-8") as f:
            txt = f.read()
    except Exception:
        return ""
    m = re.findall(r"\[Wallpaper\]\[org\.kde\.image\]\[General\][^\[]*?\nImage=([^\n]+)", txt)
    if not m:
        return ""
    v = m[0].replace("file://", "").rstrip("/")
    if v and "/" not in v:  # Plasma 6 names a wallpaper package by its name (Image=DelayOrbit)
        for d in (os.path.expanduser("~/.local/share/wallpapers"), "/usr/share/wallpapers"):
            if os.path.isdir(os.path.join(d, v)):
                return os.path.join(d, v)
    return v


def set_wallpaper(path):
    kwrite("delayosrc", "Appearance", "Wallpaper", path)
    # the native shell (delay-shell-switch native) draws the wallpaper itself from the key above and has
    # no plasmashell to ask: plasma-apply-wallpaperimage would fail with "not activatable"
    if os.path.exists(os.path.expanduser("~/.config/delayos/shell-native")):
        return {"ok": True}
    rc, o = sh(["plasma-apply-wallpaperimage", path], 30)
    return {"ok": rc == 0}


# ---- dock / taskbar -------------------------------------------------------------
def set_layout(layout):
    # delay-shell-layout writes [Shell] layout, the key state() reads; the page wrote "Layout" too, which
    # state() then never read (and which stayed behind when the tool failed): dropped
    rc, _ = sh(["delay-shell-layout", layout], 30)
    return {"ok": rc == 0}


def set_autohide(on):
    # [Shell] autohide (written by delay-shell-layout) is what state() reads; "DockAutoHide" was read by nothing
    rc, _ = sh(["delay-shell-layout", "autohide", "on" if on else "off"], 30)
    return {"ok": rc == 0}


# ---- Start: how 모든 앱 opens ---------------------------------------------------
# "list": the Windows 11 style list inside Start; "grid": the full-screen app grid (the design before round 17).
# The user's choice: ~/.config/delayos/StartAllApps.qml; the system default (the Korean ISO writes "grid"):
# /etc/delayos/StartAllApps.qml; neither: "list". Read by org.delayos.start (main.qml).
ALLAPPS_USER = os.path.expanduser("~/.config/delayos/StartAllApps.qml")
ALLAPPS_SYSTEM = "/etc/delayos/StartAllApps.qml"


def _allapps_read(path):
    try:
        with open(path, encoding="utf-8") as f:
            m = re.search(r'style\s*:\s*"(list|grid)"', f.read())
        return m.group(1) if m else ""
    except OSError:
        return ""


def allapps_style():
    return _allapps_read(ALLAPPS_USER) or _allapps_read(ALLAPPS_SYSTEM) or "list"


# 시작 메뉴가 읽는 작은 QML 파일을 임시 파일로 쓴 뒤 이름을 바꿔 넣고, 열려 있는 시작 메뉴에도 바로 알려요.
def set_allapps(style):
    if style not in ("list", "grid"):
        return {"ok": False}
    os.makedirs(os.path.dirname(ALLAPPS_USER), exist_ok=True)
    tmp = ALLAPPS_USER + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write('import QtQml\nQtObject { property string style: "%s" }\n' % style)
    os.replace(tmp, ALLAPPS_USER)
    sh(["delay-shell", "query", "start-allapps", style], 10)
    return {"ok": True}
