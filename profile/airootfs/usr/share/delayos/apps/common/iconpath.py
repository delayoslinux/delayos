# 하는 일: 아이콘 이름을 실제 파일 경로로 바꿔 주는 코드예요. Qt 없이 파이썬만 써서 다른 스레드에서도 안전해요.
# 부르는 곳: common/delayapp.py의 icon_resolver, syskit/syskit.py.
"""Thread-safe icon-theme lookup (pure Python): name -> file path. Used by delayapp.icon_resolver (QML iconResolver)."""
import functools
import os
import time

ICON_DIRS = [os.path.expanduser("~/.local/share/icons"), os.path.expanduser("~/.icons"),
             "/usr/local/share/icons", "/usr/share/icons",
             # Flatpak apps export their icons here (hicolor): without these, Flathub apps had the generic icon
             os.path.expanduser("~/.local/share/flatpak/exports/share/icons"), "/var/lib/flatpak/exports/share/icons"]
EXTS = (".svg", ".png", ".svgz", ".xpm")


def _theme_name():
    cfg = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.expanduser("~/.config")), "kdeglobals")
    for path in (cfg, "/etc/xdg/kdeglobals"):
        section = ""
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                for line in f:
                    line = line.strip()
                    if line.startswith("["):
                        section = line
                    elif section == "[Icons]" and line.startswith("Theme="):
                        return line.split("=", 1)[1].strip()
        except OSError:
            continue
    return "breeze"


def _inherits(theme):
    for base in ICON_DIRS:
        idx = os.path.join(base, theme, "index.theme")
        if os.path.exists(idx):
            try:
                with open(idx, encoding="utf-8", errors="replace") as f:
                    for line in f:
                        if line.startswith("Inherits="):
                            return [t.strip() for t in line.split("=", 1)[1].split(",") if t.strip()]
            except OSError:
                pass
    return []


@functools.lru_cache(maxsize=1)
def _chain():
    out, todo = [], [_theme_name()]
    while todo:
        t = todo.pop(0)
        if t in out:
            continue
        out.append(t)
        todo.extend(_inherits(t))
    for t in ("breeze", "breeze-dark", "hicolor"):
        if t not in out:
            out.append(t)
    return out


# 주의(성능): 이걸 바꾸면 느려져요 — os.walk 대신 scandir로 직접 돌아요. os.walk는 첫 찾기에 0.6~0.8초가 걸렸어요.
def _icon_dirs(root, out):
    """Append every directory under `root` that holds icons, in os.walk order (top-down, no symlinked
    directories), where "holds icons" means an icon among its first 50 files.

    Same result as walking with os.walk, without its stat() per symbolic link: Breeze and hicolor are
    mostly links (icon aliases), and classifying ~25 000 of them took 0.6-0.8 s on the first lookup,
    during which the app's icons stayed empty. A name with an icon extension is a file whatever it
    links to, so only the few other links are looked at."""
    files, has, subs = 0, False, []
    try:
        with os.scandir(root) as it:
            for e in it:
                if e.name.endswith(EXTS):
                    if files < 50:
                        has = True
                    files += 1
                elif e.is_dir(follow_symlinks=False):
                    subs.append(e.path)
                elif not (e.is_symlink() and e.is_dir()):      # a link to a directory is not descended into
                    files += 1
    except OSError:
        return
    if has:
        out.append(root)
    for s in subs:
        _icon_dirs(s, out)


@functools.lru_cache(maxsize=64)
def _theme_dirs(theme):
    dirs = []
    for base in ICON_DIRS:
        root = os.path.join(base, theme)
        if not os.path.isdir(root):
            continue
        _icon_dirs(root, dirs)
    # prefer scalable and bigger sizes
    def rank(d):
        s = d.lower()
        if "scalable" in s:
            return 0
        for n in ("256", "128", "96", "64", "48", "32", "24", "22", "16"):
            if "/" + n in s:
                return 1 + ("256 128 96 64 48 32 24 22 16".split().index(n))
        return 20
    dirs.sort(key=rank)
    return dirs


# 주의(성능): 이걸 바꾸면 느려져요 — 찾은 것과 못 찾은 것을 기억해 둬요. 없으면 아이콘마다 폴더를 다시 뒤져요.
_HIT = {}                   # name -> path (dict get/set are atomic: safe from the image threads)
_MISS = {}                  # name -> time of the last miss: an app installed later is found again (30 s)
_DIRS = [time.monotonic()]  # when the theme folder lists were last read


def find_icon(name):
    p = _HIT.get(name)
    if p is not None:
        return p
    t = _MISS.get(name)
    if t is not None and time.monotonic() - t < 30:
        return ""
    if t is not None and time.monotonic() - _DIRS[0] > 30:
        _DIRS[0] = time.monotonic()
        _theme_dirs.cache_clear()       # a size folder the new app brought (at most every 30 s)
    p = _find_icon(name)
    if p:
        _HIT[name] = p
        _MISS.pop(name, None)
    else:
        _MISS[name] = time.monotonic()
    return p


def _find_icon(name):
    if not name:
        return ""
    if name.startswith("/"):
        return name if os.path.exists(name) else ""
    for theme in _chain():
        for d in _theme_dirs(theme):
            for ext in EXTS:
                p = os.path.join(d, name + ext)
                if os.path.exists(p):
                    return p
    for ext in EXTS:
        p = os.path.join("/usr/share/pixmaps", name + ext)
        if os.path.exists(p):
            return p
    return ""
