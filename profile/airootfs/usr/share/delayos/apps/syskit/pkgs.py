# 하는 일: 설치된 앱 목록, 제거 명령, 업데이트 확인, 기본 앱과 시작 프로그램을 다뤄요.
# 부르는 곳: 설정 페이지 Installed/DefaultApps/Startup/Update.qml, welcome/qml/main.qml (sys.call로 불러요).
"""Installed apps (pacman + flatpak), uninstall command lines, update checks, default/startup apps."""
import glob
import os
import re
from syskit import sh, out, parallel, HELPER

try:                           # Name/Comment in the UI language: Name[ko] only in a Korean session (i18n.py)
    from i18n import locale_code as _lc
    _LC = _lc()
except Exception:
    _LC = "en_US"


def _loc(e, key, d=""):
    if not _LC.startswith("en"):
        for k in ("%s[%s]" % (key, _LC), "%s[%s]" % (key, _LC.split("_")[0])):
            if e.get(k):
                return e[k]
    return e.get(key, d)

APP_DIRS = ["/usr/share/applications", "/var/lib/flatpak/exports/share/applications",
            os.path.expanduser("~/.local/share/flatpak/exports/share/applications"),
            os.path.expanduser("~/.local/share/applications")]
# never offer to remove these (desktop/core)
PROTECTED = re.compile(r"^(plasma-|kwin|systemd|linux|glibc|pacman|filesystem|sddm|kde-|kio|dolphin|konsole|"
                       r"xdg-|qt6-|python|bash|coreutils|mesa|pipewire|networkmanager|delayos(?!-delaystrap))")   # DelayStrap: a Store app, removable


def _desktop(path):
    # 주의(성능): 이걸 바꾸면 느려져요 — configparser 대신 공용 desktopdb.parse_desktop으로 읽어요. 앱 파일 150개쯤을 읽는 "설치된 앱" 목록이 그만큼 빨리 채워져요
    # The [Desktop Entry] keys through desktopdb.parse_desktop (apps/common, on sys.path since syskit was
    # imported) instead of a configparser object per file: configparser builds every section and every one
    # of the ~280 translated lines of a KDE .desktop file through regular expressions. Expected: the
    # .desktop scan of 설치된 앱 (about 150 files) several times faster, and no configparser import on that
    # page. The same keys are read; a file without a [Desktop Entry] group is still left out.
    from desktopdb import parse_desktop
    e = parse_desktop(path)
    if not e:
        return None
    if e.get("Type", "Application") != "Application" or e.get("NoDisplay", "false") == "true" or e.get("Hidden", "false") == "true":
        return None
    name = _loc(e, "Name") or os.path.basename(path)
    return {"name": name, "icon": e.get("Icon", ""), "exec": e.get("Exec", ""), "comment": _loc(e, "Comment"),
            "file": path, "id": os.path.basename(path)[:-8], "categories": e.get("Categories", "")}


def _human(n):
    n = float(n)
    for u in ("B", "KB", "MB", "GB"):
        if n < 1024:
            return "%.0f %s" % (n, u) if u in ("B", "KB") else "%.1f %s" % (n, u)
        n /= 1024
    return "%.1f TB" % n


def _size_to_bytes(s):
    m = re.match(r"([\d.,]+)\s*([KMGT]?i?B)", s.strip())
    if not m:
        return 0
    v = float(m.group(1).replace(",", "."))
    mul = {"B": 1, "KiB": 1024, "KB": 1000, "MiB": 1024 ** 2, "MB": 1000 ** 2, "GiB": 1024 ** 3, "GB": 1000 ** 3, "TiB": 1024 ** 4}
    return int(v * mul.get(m.group(2), 1))


def _desktop_apps():
    """The apps of the menu (.desktop files, the first one of an id wins), with their source; no process."""
    apps, seen = [], set()
    home = os.path.expanduser("~")
    for d in APP_DIRS:
        for f in sorted(glob.glob(d + "/*.desktop")):
            a = _desktop(f)
            if not a or a["id"] in seen:
                continue
            seen.add(a["id"])
            a["source"] = "flatpak" if "/flatpak/" in f else ("user" if f.startswith(home) else "pacman")
            apps.append(a)
    return apps


def installed_apps():
    # 주의(성능): 이걸 바꾸면 느려져요 — flatpak 목록, .desktop 읽기, pacman 호출을 동시에 돌려요.
    # the flatpak list runs beside the .desktop scan and the two pacman calls below (none needs its answer)
    from concurrent.futures import ThreadPoolExecutor
    ex = ThreadPoolExecutor(max_workers=1)
    flist = ex.submit(out, ["flatpak", "list", "--app", "--columns=application,size,version,installation"], 20)
    apps = _desktop_apps()
    # owners for pacman apps (one call)
    sysfiles = [a["file"] for a in apps if a["source"] == "pacman"]
    owners = {}
    if sysfiles:
        # LC_ALL=C를 빼면 안 돼요. 출력의 영어 단어로 값을 찾아서, 한국어 출력이면 아무것도 못 찾아요.
        # (LC_ALL=C: both answers are read by their English words; on a Korean system no pacman app had a
        # package, a size or a 제거 button)
        rc, o = sh(["pacman", "-Qo"] + sysfiles, 20, {"LC_ALL": "C"})
        for l in o.splitlines():
            m = re.match(r"(.+?) is owned by (\S+) (\S+)", l)
            if m:
                owners[m.group(1)] = (m.group(2), m.group(3))
    pk = sorted({v[0] for v in owners.values()})
    sizes = {}
    if pk:
        rc, o = sh(["pacman", "-Qi"] + pk, 20, {"LC_ALL": "C"})
        name = None
        for l in o.splitlines():
            if l.startswith("Name"):
                name = l.split(":", 1)[1].strip()
            elif l.startswith("Installed Size") and name:
                sizes[name] = _size_to_bytes(l.split(":", 1)[1])
    fsz = {}
    for l in flist.result().splitlines():
        p = l.split("\t")
        if len(p) >= 2:
            fsz[p[0]] = (_size_to_bytes(p[1].replace("\xa0", " ")), p[2] if len(p) > 2 else "", p[3] if len(p) > 3 else "system")
    ex.shutdown(wait=False)
    for a in apps:
        if a["source"] == "flatpak":
            s = fsz.get(a["id"], (0, "", "system"))
            a.update({"pkg": a["id"], "bytes": s[0], "version": s[1], "scope": s[2], "removable": True})
        elif a["file"] in owners:
            pkg, ver = owners[a["file"]]
            a.update({"pkg": pkg, "version": ver, "bytes": sizes.get(pkg, 0), "removable": not PROTECTED.match(pkg)})
        else:
            # a launcher in the home folder (AppImage, wine shortcut …): its .desktop file is what 제거 takes away
            a.update({"pkg": a["file"] if a["source"] == "user" else "", "version": "", "bytes": 0, "removable": a["source"] == "user"})
        a["size"] = _human(a["bytes"]) if a["bytes"] else ""
    apps.sort(key=lambda a: a["name"].lower())
    return apps


def uninstall_argv(source, pkg, scope="system"):
    """Command line QML spawns (so it can stream progress)."""
    if source == "flatpak":
        return ["flatpak", "uninstall", "-y", "--noninteractive", "--" + ("user" if scope == "user" else "system"), pkg]
    if source == "user":
        # own launcher: to the trash (no password; was `pkexec helper remove ""`, which always failed)
        home = os.path.realpath(os.path.expanduser("~")) + "/"
        f = os.path.realpath(pkg or "")
        if not (f.startswith(home) and f.endswith(".desktop") and os.path.isfile(f)):
            return ["false"]
        return ["sh", "-c", 'gio trash -- "$1" 2>/dev/null || rm -f -- "$1" || exit 1; update-desktop-database -q "$(dirname "$1")" 2>/dev/null; exit 0', "sh", f]
    return ["pkexec", HELPER, "remove", pkg]


def check_updates():
    res = {"pacman": [], "flatpak": [], "checked": True}
    if os.access("/usr/bin/checkupdates", os.X_OK):
        rc, o = sh(["checkupdates", "--nocolor"], 120)
        if rc not in (0, 2):        # 0 = updates, 2 = none; anything else (offline, timeout) is not "up to date"
            return {"error": "offline"}
    else:
        rc, o = sh(["pacman", "-Qu"], 30)
    for l in o.splitlines():
        p = l.split()
        if len(p) >= 4 and p[2] == "->":
            res["pacman"].append({"name": p[0], "from": p[1], "to": p[3]})
    for l in out(["flatpak", "remote-ls", "--updates", "--columns=application,version,name"], 120).splitlines():
        p = l.split("\t")
        if p and p[0]:
            res["flatpak"].append({"name": p[2] if len(p) > 2 and p[2] else p[0], "id": p[0], "to": p[1] if len(p) > 1 else ""})
    res["count"] = len(res["pacman"]) + len(res["flatpak"])
    # kernel packages only (linux, linux-lts, linux-zen, linux-delayos …), not linux-firmware / linux-api-headers
    res["kernel"] = any(re.fullmatch(r"linux(-[a-z0-9]+)*", u["name"]) and not u["name"].startswith(("linux-firmware", "linux-api"))
                        and not u["name"].endswith("-headers") for u in res["pacman"])
    return res


# ---- default & startup apps ---------------------------------------------------------
BROWSERS = ["firefox", "org.mozilla.firefox", "chromium", "google-chrome", "com.google.Chrome", "brave-browser",
            "com.brave.Browser", "vivaldi-stable", "microsoft-edge", "com.microsoft.Edge", "zen", "app.zen_browser.zen",
            "librewolf", "io.gitlab.librewolf-community", "org.kde.falkon"]


def defaults():
    # 주의(성능): 이걸 바꾸면 느려져요 — 이 페이지는 .desktop 파일만 읽어요. installed_apps()를 쓰면 pacman과 flatpak까지 돌아요.
    # Only the .desktop files are needed (id, name, icon, categories): installed_apps() also ran pacman -Qo over
    # every app, pacman -Qi and flatpak list for sizes this page never shows. xdg-settings (a shell script)
    # runs beside the scan.
    cur, apps = parallel(lambda: out(["xdg-settings", "get", "default-web-browser"]), _desktop_apps)
    choices = []
    for a in sorted(apps, key=lambda a: a["name"].lower()):
        if a["id"] in BROWSERS or "WebBrowser" in a["categories"]:
            choices.append({"id": a["id"] + ".desktop", "name": a["name"], "icon": a["icon"]})
    return {"browser": cur, "browsers": choices}


def set_browser(desktop_id):
    rc, _ = sh(["xdg-settings", "set", "default-web-browser", desktop_id])
    sh(["xdg-mime", "default", desktop_id, "x-scheme-handler/http", "x-scheme-handler/https", "text/html"])
    return {"ok": rc == 0}


def startup():
    import configparser
    res = []
    user = os.path.expanduser("~/.config/autostart")
    seen = set()
    for d in (user, "/etc/xdg/autostart"):
        for f in sorted(glob.glob(d + "/*.desktop")):
            b = os.path.basename(f)
            if b in seen:
                continue
            seen.add(b)
            cp = configparser.RawConfigParser(strict=False, interpolation=None)
            cp.optionxform = str
            try:
                cp.read(f, encoding="utf-8")
                e = cp["Desktop Entry"]
            except Exception:
                continue
            onlyin = e.get("OnlyShowIn", "")
            if onlyin and "KDE" not in onlyin:
                continue
            if e.get("NoDisplay", "false") == "true" and d != user:
                continue
            if "X-KDE-autostart-condition" in e or e.get("X-KDE-autostart-phase"):
                continue
            res.append({"file": b, "name": _loc(e, "Name", b), "icon": e.get("Icon", ""),
                        "comment": _loc(e, "Comment"),
                        # the same keys as 작업 관리자 › 시작 앱 reads (and both remove when switching)
                        "enabled": e.get("Hidden", "false").lower() != "true" and e.get("X-KDE-autostart-enabled", "true") != "false"
                        and e.get("X-GNOME-Autostart-enabled", "true") != "false"})
    return res


def set_startup(fname, on):
    user = os.path.expanduser("~/.config/autostart")
    os.makedirs(user, exist_ok=True)
    dst = os.path.join(user, fname)
    if not os.path.exists(dst):
        src = os.path.join("/etc/xdg/autostart", fname)
        with open(src, encoding="utf-8") as f:
            txt = f.read()
        with open(dst, "w", encoding="utf-8") as f:
            f.write(txt)
    with open(dst, encoding="utf-8") as f:
        lines = [l for l in f.read().splitlines()
                 if not l.startswith(("Hidden=", "X-KDE-autostart-enabled=", "X-GNOME-Autostart-enabled="))]
    out_l, done = [], False
    for l in lines:
        out_l.append(l)
        if l.strip() == "[Desktop Entry]" and not done:
            out_l.append("Hidden=" + ("false" if on else "true"))
            done = True
    with open(dst, "w", encoding="utf-8") as f:
        f.write("\n".join(out_l) + "\n")
    return {"ok": True}


def online():
    """True when the internet answers within 2 s (a TCP connection to Flathub), for the first-start wizard."""
    import socket
    try:
        with socket.create_connection(("dl.flathub.org", 443), timeout=2):
            return True
    except OSError:
        return False


# ---- app support chosen in the first-start window (delay-welcome, 2026-12-09) ---------------------------------
# What the system runs besides its own apps: Windows (Wine, Delay Engine), Android (Waydroid), apps of other Linux
# systems (Distrobox + Podman) and Mac (the Store's "use this instead" page). The choice is [AppChoice] in
# delayosrc; the Store shows only the chosen sections and the Start menu only the chosen apps. A key that is not
# there yet counts as chosen (systems from before this window keep everything they had).
SUPPORT_KEYS = ("Windows", "Android", "Linux", "Mac")
SUPPORT_PKGS = {"Windows": ["wine-staging", "wine-mono", "wine-gecko", "winetricks"],
                "Android": ["waydroid", "waydroid-helper", "waydroid-script-git", "python-pyclip"],
                "Linux": ["distrobox", "podman", "fuse-overlayfs"]}
# the Start menu entries of a support (hidden through a copy in ~/.local/share/applications with NoDisplay=true)
SUPPORT_APPS = {"Android": ["org.delayos.AndroidApps.desktop"]}


def support():
    """{Windows: {chosen, installed: [names], missing: [names]}, ...} for the first-start window."""
    import kcfg
    allp = [p for v in SUPPORT_PKGS.values() for p in v]
    rc, o = sh(["pacman", "-Qq"] + allp, 10)
    have = set(o.split())
    res = {}
    for k in SUPPORT_KEYS:
        pk = SUPPORT_PKGS.get(k, [])
        res[k] = {"chosen": kcfg.read("delayosrc", "AppChoice", k, "") != "false",
                  "asked": kcfg.read("delayosrc", "AppChoice", k, "") != "",
                  "installed": [p for p in pk if p in have],
                  # the main package decides whether the support is there (the helpers are optional)
                  "present": bool(pk) and pk[0] in have}
    return res


def set_support(choice):
    """Write the choice ({Windows: bool, ...}) and show / hide the Start menu entries of each support."""
    import configparser
    appdir = os.path.expanduser("~/.local/share/applications")
    for k in SUPPORT_KEYS:
        on = bool(choice.get(k, True))
        sh(["kwriteconfig6", "--file", "delayosrc", "--group", "AppChoice", "--key", k, "true" if on else "false"])
        for app in SUPPORT_APPS.get(k, []):
            mine = os.path.join(appdir, app)
            if on:
                # only the copy this function made (it says so) goes; one the person made stays
                try:
                    with open(mine, encoding="utf-8") as f:
                        if "X-DelayOS-HiddenBy=delay-welcome" in f.read():
                            os.remove(mine)
                except OSError:
                    pass
                continue
            src = os.path.join("/usr/share/applications", app)
            cp = configparser.RawConfigParser(strict=False, interpolation=None)
            cp.optionxform = str
            try:
                cp.read(src, encoding="utf-8")
            except (OSError, configparser.Error):
                continue
            if not cp.has_section("Desktop Entry"):
                continue
            cp.set("Desktop Entry", "NoDisplay", "true")
            cp.set("Desktop Entry", "X-DelayOS-HiddenBy", "delay-welcome")
            try:
                os.makedirs(appdir, exist_ok=True)
                with open(mine, "w", encoding="utf-8") as f:
                    cp.write(f, space_around_delimiters=False)
            except OSError:
                pass
    sh(["kbuildsycoca6"], 60)
    return {"ok": True}


def support_add(kind):
    """A support installed somewhere else (Settings > 앱 호환성) after 앱 지원 left it out: chosen again, so that
    the Store shows its section and the Start menu its entries. Nothing changes where it was never left out."""
    import kcfg
    if kind not in SUPPORT_KEYS or kcfg.read("delayosrc", "AppChoice", kind, "") != "false":
        return {"ok": True}
    choice = {k: kcfg.read("delayosrc", "AppChoice", k, "") != "false" for k in SUPPORT_KEYS}
    choice[kind] = True
    return set_support(choice)
