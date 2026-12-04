"""DelayOS Store backend: AppStream index (Flathub + official Arch repos), search, install/remove with progress.

Sources
  flathub : system Flatpak remote "flathub"; metadata from its AppStream (flatpak update --appstream),
            installs through libflatpak (gi) transactions for real progress, CLI fallback.
  repo    : official repositories; metadata from archlinux-appstream-data (/usr/share/swcatalog),
            installs through pkexec /usr/lib/delayos/delay-sys-helper (pacman).
The parsed index is cached as JSON in ~/.cache/delayos/store/ and rebuilt when the AppStream files change.
"""
import glob
import gzip
import json
import os
import re
import subprocess
import threading
import time
import xml.etree.ElementTree as ET

from syskit import sh, out, HELPER, flatpak_apps, pacman_names

CACHE = os.path.expanduser("~/.cache/delayos/store")
LANG = "ko"
SWCAT = "/usr/share/swcatalog"
INDEX_V = 4          # format of the cached index; raise it when _parse() changes what it stores
_lock = threading.Lock()
_index = {"apps": {}, "ready": False, "built": 0}

# curated (popularity is not in AppStream); flatpak id or repo pkg
ESSENTIALS = [
    ("com.google.Chrome", "flathub", "Google의 웹 브라우저"),
    ("org.mozilla.firefox", "flathub", "빠르고 개인 정보를 보호하는 웹 브라우저"),
    ("com.discordapp.Discord", "flathub", "음성, 영상, 텍스트 채팅"),
    ("steam", "repo", "게임 구매 및 플레이"),
    ("org.videolan.VLC", "flathub", "모든 동영상과 음악 파일 재생"),
    ("com.spotify.Client", "flathub", "음악과 팟캐스트"),
    ("org.libreoffice.LibreOffice", "flathub", "오피스 제품군"),
    ("com.obsproject.Studio", "flathub", "화면 녹화 및 방송"),
    ("net.lutris.Lutris", "flathub", "모든 게임을 한곳에서"),
    ("com.heroicgameslauncher.hgl", "flathub", "Epic, GOG, Amazon 게임 실행기"),
    ("org.gimp.GIMP", "flathub", "사진 편집 및 이미지 제작"),
    ("org.kde.krita", "flathub", "디지털 페인팅, 창작의 자유"),
]
TRENDING = ["com.usebottles.bottles", "io.github.ilya_zlobintsev.LACT", "net.davidotek.pupgui2", "com.vysp3r.ProtonPlus",
            "org.prismlauncher.PrismLauncher", "io.github.flattool.Warehouse", "com.github.tchx84.Flatseal",
            "org.signal.Signal", "md.obsidian.Obsidian", "com.visualstudio.code", "org.blender.Blender", "org.kde.kdenlive"]
POPULAR_BY_CAT = {
    "Game": ["com.valvesoftware.Steam", "net.lutris.Lutris", "com.heroicgameslauncher.hgl", "org.prismlauncher.PrismLauncher",
             "net.veloren.airshipper", "org.libretro.RetroArch", "net.pcsx2.PCSX2", "org.DolphinEmu.dolphin-emu"],
    "Graphics": ["org.gimp.GIMP", "org.kde.krita", "org.inkscape.Inkscape", "org.blender.Blender", "com.github.PintaProject.Pinta"],
    "AudioVideo": ["org.videolan.VLC", "com.spotify.Client", "com.obsproject.Studio", "org.kde.kdenlive", "org.audacityteam.Audacity",
                   "io.mpv.Mpv", "com.github.wwmm.easyeffects"],
    "Office": ["org.libreoffice.LibreOffice", "org.onlyoffice.desktopeditors", "md.obsidian.Obsidian", "org.mozilla.thunderbird"],
    "Network": ["com.google.Chrome", "org.mozilla.firefox", "com.discordapp.Discord", "org.telegram.desktop", "com.brave.Browser",
                "org.qbittorrent.qBittorrent"],
    "Development": ["com.visualstudio.code", "com.jetbrains.IntelliJ-IDEA-Community", "org.gnome.Builder", "io.podman_desktop.PodmanDesktop"],
    "Education": ["org.kde.marble", "net.ankiweb.Anki", "org.geogebra.GeoGebra", "org.stellarium.Stellarium"],
    "Utility": ["com.github.tchx84.Flatseal", "io.github.flattool.Warehouse", "com.usebottles.bottles", "org.kde.kcalc"],
}
# Flathub apps that DelayOS ships (or its welcome wizard installs) as a native package which Arch's
# AppStream data does not know: flatpak id (lower case) -> (package, desktop file id). Without this
# the Store offered "설치" for the Chrome that is already there and installed a second copy.
NATIVE = {
    "com.google.chrome": ("google-chrome", "google-chrome"),
}


CATEGORIES = [  # chip id, label, appstream categories
    ("popular", "인기", None), ("trending", "트렌딩", None), ("Game", "게임", ["Game"]), ("Office", "오피스", ["Office"]),
    ("Graphics", "사진 및 디자인", ["Graphics", "Photography"]), ("AudioVideo", "음악 및 동영상", ["AudioVideo", "Audio", "Video"]),
    ("Network", "인터넷", ["Network", "WebBrowser", "Chat"]), ("Education", "교육", ["Education", "Science"]),
    ("Development", "코딩", ["Development", "IDE"]), ("Utility", "도구", ["Utility", "System"]),
]


def _loc(el, tag):
    """Text of <tag> preferring xml:lang=ko, then untranslated."""
    best, base = None, None
    for c in el.findall(tag):
        lang = c.get("{http://www.w3.org/XML/1998/namespace}lang")
        if lang in (LANG, LANG + "_KR"):
            best = c
        elif lang is None and base is None:
            base = c
    c = best if best is not None else base
    return c, (c.text or "").strip() if c is not None else ""


def _desc(el):
    best, base = None, None
    for d in el.findall("description"):
        lang = d.get("{http://www.w3.org/XML/1998/namespace}lang")
        if lang in (LANG, LANG + "_KR"):
            best = d
        elif lang is None and base is None:
            base = d
    d = best if best is not None else base
    if d is None:
        # translated paragraphs inside one <description>
        return ""
    parts = []
    text = lambda e: " ".join("".join(e.itertext()).split())    # the XML's own line breaks and indentation are not layout
    for c in d:
        lang = c.get("{http://www.w3.org/XML/1998/namespace}lang")
        if lang not in (None, LANG):
            continue
        if c.tag == "p":
            parts.append(text(c))
        elif c.tag in ("ul", "ol"):
            for li in c:
                if li.get("{http://www.w3.org/XML/1998/namespace}lang") in (None, LANG):
                    parts.append("• " + text(li))
    return "\n".join(p for p in parts if p)


def _shots(el):
    res = []
    for s in el.findall("screenshots/screenshot"):
        imgs = s.findall("image")
        pick = None
        for im in imgs:
            w = int(im.get("width") or 0)
            if im.get("type") == "thumbnail" and 500 <= w <= 1300:
                pick = im
                break
        if pick is None:
            src = [im for im in imgs if im.get("type") in (None, "source")]
            pick = src[0] if src else (imgs[0] if imgs else None)
        if pick is not None and pick.text:
            res.append(pick.text.strip())
        if len(res) >= 6:
            break
    return res


def _parse(path, source, icon_dirs):
    apps = {}
    op = gzip.open if path.endswith(".gz") else open
    try:
        f = op(path, "rb")
    except Exception:
        return apps
    with f:
        for ev, el in ET.iterparse(f, events=("end",)):
            if el.tag != "component":
                continue
            typ = el.get("type", "")
            if typ not in ("desktop-application", "desktop", "console-application", "web-application"):
                el.clear()
                continue
            cid = (el.findtext("id") or "").strip()
            if cid.endswith(".desktop"):
                cid = cid[:-8]
            _, name = _loc(el, "name")
            if not cid or not name:
                el.clear()
                continue
            _, summary = _loc(el, "summary")
            # the name is translated too; the first <name> is not always the untranslated one ("Команда GIMP")
            dev_el = el.find("developer")
            dev = (_loc(dev_el, "name")[1] if dev_el is not None else "") or _loc(el, "developer_name")[1]
            cats = [c.text for c in el.findall("categories/category") if c.text]
            icon = ""
            for ic in el.findall("icon"):
                if ic.get("type") == "cached" and ic.text:
                    w = ic.get("width") or "64"
                    for d in icon_dirs:
                        for size in ("128x128", w + "x" + w, "64x64"):
                            p = os.path.join(d, size, ic.text.strip())
                            if os.path.exists(p):
                                icon = p
                                break
                        if icon:
                            break
                elif ic.get("type") == "remote" and ic.text and not icon:
                    icon = ic.text.strip()
                elif ic.get("type") == "stock" and ic.text and not icon:
                    icon = ic.text.strip()
                if icon and icon.startswith("/"):
                    break
            kw = " ".join(k.text or "" for k in el.findall("keywords/keyword"))
            ref = el.findtext("bundle") or ""
            pkg = el.findtext("pkgname") or ""
            urls = {u.get("type"): (u.text or "").strip() for u in el.findall("url")}
            rel = el.find("releases/release")
            # what "열기" starts for the repository package: its desktop file is often not named like the
            # AppStream id (org.videolan.vlc -> vlc.desktop, com.valvesoftware.Steam -> steam.desktop)
            desk = ""
            for la in el.findall("launchable"):
                if la.get("type") == "desktop-id" and la.text:
                    desk = la.text.strip()
                    desk = desk[:-8] if desk.endswith(".desktop") else desk
                    break
            app = {
                "desktop": desk, "bin": (el.findtext("provides/binary") or "").strip() if typ == "console-application" else "",
                "id": cid, "name": name, "summary": summary, "dev": dev.strip(), "cats": cats,
                "icon": icon, "kw": kw, "source": source,
                "pkg": pkg if source == "repo" else (ref.split("/")[1] if ref.count("/") >= 2 else cid),
                "desc": _desc(el), "shots": _shots(el), "license": el.findtext("project_license") or "",
                "home": urls.get("homepage", ""), "version": rel.get("version", "") if rel is not None else "",
                "verified": False,
            }
            for cv in el.findall("custom/value"):
                if cv.get("key") == "flathub::verification::verified" and cv.text == "true":
                    app["verified"] = True
            if source == "repo" and not pkg:
                el.clear()
                continue
            apps[cid.lower()] = app
            el.clear()
    return apps


def _flathub_dir():
    for base in ("/var/lib/flatpak/appstream/flathub", os.path.expanduser("~/.local/share/flatpak/appstream/flathub")):
        d = os.path.join(base, os.uname().machine, "active")
        if os.path.isdir(d):
            return d
    return ""


def refresh_appstream(timeout=300):
    """Download Flathub AppStream (polkit allows this for active local users). Returns True if present.
    Not tried at all without a default route (flatpak would only wait for its own time-outs)."""
    if not _flathub_dir() or time.time() - os.path.getmtime(_flathub_dir()) > 3 * 86400:
        if online()["online"]:
            sh(["flatpak", "update", "--appstream", "flathub", "--noninteractive"], timeout)
    return bool(_flathub_dir())


def _sources_sig():
    files = []
    d = _flathub_dir()
    if d:
        files += glob.glob(d + "/appstream.xml*")
    files += glob.glob(SWCAT + "/xml/*.xml.gz")
    return [(f, int(os.path.getmtime(f))) for f in sorted(files)]


def _refresh_later():
    """The cached index is in use. Without this the Flathub catalog was never fetched again: a first start
    without network left the Store without Flathub for good, and a fetched catalog never got newer.
    Once per run, in the background: fetch it when missing or older than three days, rebuild if it changed."""
    if _index.get("refreshing"):
        return
    _index["refreshing"] = True

    def work():
        sig = _sources_sig()
        refresh_appstream()
        if _sources_sig() != sig:
            build_index(force=True)
    threading.Thread(target=work, daemon=True).start()


def build_index(force=False):
    with _lock:
        if _index["ready"] and not force:
            return status()
        os.makedirs(CACHE, exist_ok=True)
        cache = os.path.join(CACHE, "index.json")
        sig = _sources_sig()
        if not force and os.path.exists(cache):
            try:
                with open(cache, encoding="utf-8") as f:
                    c = json.load(f)
                if c.get("sig") == [list(x) for x in sig] and c.get("v") == INDEX_V:
                    _index["apps"] = c["apps"]
                    _index["ready"] = True
                    _refresh_later()
                    return status()
            except Exception:
                pass
        # First start (no index yet): the window waits for this, so the catalog download gets 25 s here.
        # With a network that swallows packets it used to hold the Store (and this lock) for 300 s; the
        # index is then built from what is on disk and the background refresh below fetches the rest.
        refresh_appstream(25)
        _refresh_later()
        apps = {}
        # repo first, flathub overrides metadata but we keep the repo package as an alternative source
        for x in sorted(glob.glob(SWCAT + "/xml/*.xml.gz")):
            repo_name = os.path.basename(x).split(".")[0]
            apps.update(_parse(x, "repo", [SWCAT + "/icons/archlinux-arch-" + repo_name]))
        d = _flathub_dir()
        if d:
            fx = (glob.glob(d + "/appstream.xml.gz") or glob.glob(d + "/appstream.xml"))
            if fx:
                fl = _parse(fx[0], "flathub", [d + "/icons"])
                for k, a in fl.items():
                    if k in apps:
                        a["alt"] = {"source": "repo", "pkg": apps[k]["pkg"], "desktop": apps[k]["desktop"], "bin": apps[k]["bin"]}
                        if not a["icon"].startswith("/") and apps[k]["icon"].startswith("/"):
                            a["icon"] = apps[k]["icon"]
                    apps[k] = a
        _index["apps"] = apps
        _index["ready"] = True
        try:
            with open(cache + ".tmp", "w", encoding="utf-8") as f:
                json.dump({"v": INDEX_V, "sig": [list(x) for x in _sources_sig()], "apps": apps}, f, ensure_ascii=False)
            os.replace(cache + ".tmp", cache)
        except Exception:
            pass
        return status()


def status():
    return {"ready": _index["ready"], "count": len(_index["apps"]), "flathub": bool(_flathub_dir()),
            "repo": bool(glob.glob(SWCAT + "/xml/*.xml.gz"))}


def _lite(a, inst=None):
    if a is None:
        return None
    r = {k: a.get(k) for k in ("id", "name", "summary", "dev", "icon", "source", "pkg", "verified")}
    if inst is not None:
        r["installed"] = _is_installed(a, inst)
        _native(a, inst, r)
    return r


_PKG_MAPS = [None, {}, {}]      # [the index dict they were made from, package -> app, alt package -> app]


def _pkg_maps():
    """Package name -> app and alternative (repo) package -> app, made once per index. _get() walked all
    the several thousand apps up to twice for every id that is not an AppStream id (repo package names
    in the home rows, the 116 Mac-app candidates): in a worker, but holding the GIL while the window starts."""
    apps = _index["apps"]
    m = _PKG_MAPS
    if m[0] is not apps:
        by_pkg, by_alt = {}, {}
        for x in apps.values():
            by_pkg.setdefault(x["pkg"].lower(), x)          # the first in index order, as the walk found it
            by_alt.setdefault((x.get("alt") or {}).get("pkg", "").lower(), x)
        m[:] = [apps, by_pkg, by_alt]
    return m[1], m[2]


def _get(app_id):
    a = _index["apps"].get(app_id.lower())
    if a:
        return a
    q = app_id.lower()
    by_pkg, by_alt = _pkg_maps()
    # by package name (repo) or flatpak ref name, then the repository package of an app whose Flathub entry
    # replaced it ("steam")
    return by_pkg.get(q) or by_alt.get(q)


# ---- installed state ------------------------------------------------------------------
_inst_lock = threading.Lock()
_inst_last = {"started": 0.0, "value": None}


def _jobs_done():
    """How many installer jobs (syskit/installer.py, same process) have ended; 0 without an installer."""
    import sys
    return getattr(sys.modules.get("installer"), "JOBS_DONE", 0)


def installed_set():
    # When the Store opens, home() and installed_ids() ask at the same moment from two worker threads; each
    # ran `flatpak list` and `pacman -Qq` (40-60 ms together). The second caller now waits for the first
    # and takes its answer. Only an answer whose query started under 0.25 s ago is shared, and never one
    # read before the last install / removal ended: a query that ran while the job was finishing was handed
    # to the refresh after it (the removed app stayed "설치됨").
    gen = _jobs_done()
    with _inst_lock:
        if (_inst_last["value"] is not None and _inst_last.get("gen") == gen
                and time.monotonic() - _inst_last["started"] < 0.25):
            return _inst_last["value"]
        started = time.monotonic()
        # read from the two package databases on disk (syskit), no flatpak or pacman process: 1 to 2 ms
        fl = {a.lower() for a in flatpak_apps()}
        pk = pacman_names()
        res = {"flatpak": fl, "repo": pk}
        _inst_last.update(started=started, value=res, gen=gen)
        return res


def _native(a, inst, r):
    """The native package stands in for the Flathub app (open, remove) when only that one is installed."""
    nat = NATIVE.get(a["id"].lower())
    if nat and nat[0] in inst["repo"] and a["pkg"].lower() not in inst["flatpak"]:
        r["source"], r["pkg"] = "repo", nat[0]


def _is_installed(a, inst):
    if a["source"] == "flathub" and a["pkg"].lower() in inst["flatpak"]:
        return True
    if a["source"] == "repo" and a["pkg"] in inst["repo"]:
        return True
    alt = a.get("alt")
    if alt and alt["pkg"] in inst["repo"]:
        return True
    nat = NATIVE.get(a["id"].lower())
    if nat and nat[0] in inst["repo"]:
        return True
    return False


def installed_ids():
    inst = installed_set()
    return {"flatpak": sorted(inst["flatpak"]), "repo": sorted(inst["repo"])}


# ---- queries ------------------------------------------------------------------------------
def online():
    """{"online": bool}: is there a default route (IPv4 or IPv6)? Reads /proc, sends nothing."""
    try:
        with open("/proc/net/route") as f:
            for line in f.readlines()[1:]:
                p = line.split()
                if len(p) > 3 and p[1] == "00000000" and int(p[3], 16) & 1:
                    return {"online": True}
    except (OSError, ValueError):
        pass
    try:
        with open("/proc/net/ipv6_route") as f:
            for line in f:
                p = line.split()
                if len(p) > 9 and p[0] == "0" * 32 and p[1] == "00" and p[9] != "lo" and int(p[8], 16) & 1:
                    return {"online": True}
    except (OSError, ValueError):
        pass
    return {"online": False}


def home():
    build_index()
    inst = installed_set()
    ess = []
    for aid, src, desc in ESSENTIALS:
        a = _get(aid)
        if a is None:
            a = {"id": aid, "name": aid.split(".")[-1].capitalize(), "summary": desc, "dev": "", "icon": aid, "source": src, "pkg": aid, "verified": False}
        x = _lite(a, inst)
        if src == "repo":  # prefer the official package (e.g. Steam)
            x["source"], x["pkg"] = "repo", aid
            x["installed"] = aid in inst["repo"]
        x["summary"] = desc
        ess.append(x)
    rows = []
    for cid, label, cats in CATEGORIES[2:6]:
        lst = [_lite(a, inst) for a in map(_get, POPULAR_BY_CAT.get(cid, [])) if a]
        if len(lst) < 4:
            have = {y["id"] for y in lst}
            lst += [x for x in category(cid, 8)["apps"] if x["id"] not in have]
        rows.append({"id": cid, "label": label, "apps": lst[:4]})
    return {"essentials": ess, "rows": rows, "categories": [{"id": c[0], "label": c[1]} for c in CATEGORIES], "status": status()}


def category(cid, limit=400):
    build_index()
    inst = installed_set()
    if cid == "popular":
        ids = [e[0] for e in ESSENTIALS] + [i for v in POPULAR_BY_CAT.values() for i in v]
        lst = [_get(i) for i in dict.fromkeys(ids)]
        lst = list({a["id"]: a for a in lst if a}.values())     # "steam" and com.valvesoftware.Steam are one app
    elif cid == "trending":
        lst = [_get(i) for i in TRENDING]
    else:
        cats = dict((c[0], c[2]) for c in CATEGORIES).get(cid) or [cid]
        # ids as the index spells them (AppStream drops a trailing ".desktop": org.telegram.desktop -> org.telegram)
        pop = [a["id"] for a in (_get(i) for i in POPULAR_BY_CAT.get(cid, [])) if a]
        lst = [a for a in _index["apps"].values() if any(c in a["cats"] for c in cats)]
        lst.sort(key=lambda a: (a["id"] not in pop, pop.index(a["id"]) if a["id"] in pop else 0,
                                not a.get("verified"), a["source"] != "flathub", a["name"].lower()))
    lst = [a for a in lst if a]
    return {"id": cid, "apps": [_lite(a, inst) for a in lst[:limit]]}


_SEARCH_ROWS = [None, []]       # [the index dict, [(name, id, keywords, summary) lowercased + the app]]


def _search_rows():
    """The lowercased search fields of every app, made once per index (search() lowercased four strings of
    each of the several thousand apps at every query)."""
    apps = _index["apps"]
    m = _SEARCH_ROWS
    if m[0] is not apps:
        m[:] = [apps, [(a["name"].lower(), a["id"].lower(), (a.get("kw") or "").lower(),
                        (a.get("summary") or "").lower(), a) for a in apps.values()]]
    return m[1]


def search(q, limit=60):
    build_index()
    q = q.strip().lower()
    if not q:
        return []
    inst = installed_set()
    scored = []
    for n, lid, kw, summ, a in _search_rows():
        if n == q:
            s = 0
        elif n.startswith(q):
            s = 1
        elif q in n:
            s = 2
        elif q in lid or q in kw:
            s = 3
        elif q in summ:
            s = 4
        else:
            continue
        scored.append((s, not a.get("verified"), a["source"] != "flathub", len(n), a))
    scored.sort(key=lambda t: t[:4])
    return [_lite(t[4], inst) for t in scored[:limit]]


def details(app_id):
    build_index()
    a = _get(app_id)
    if not a:
        return {"error": "not found"}
    inst = installed_set()
    d = dict(a)
    d["installed"] = _is_installed(a, inst)
    _native(a, inst, d)
    d["catLabels"] = [c[1] for c in CATEGORIES[2:] if c[2] and any(x in a["cats"] for x in c[2])]
    return d


def installed_apps():
    build_index()
    inst = installed_set()
    res = []
    from pkgs import PROTECTED
    for a in _index["apps"].values():
        if _is_installed(a, inst):
            x = _lite(a, inst)
            if not (a["source"] == "flathub" and a["pkg"].lower() in inst["flatpak"]):
                nat = NATIVE.get(a["id"].lower())
                x["source"], x["pkg"] = "repo", nat[0] if nat and nat[0] in inst["repo"] else (a.get("alt") or {}).get("pkg", a["pkg"])
            x["removable"] = not (x["source"] == "repo" and PROTECTED.match(x["pkg"]))
            res.append(x)
    res.sort(key=lambda x: x["name"].lower())
    return res


def updates():
    # A list that could not be fetched (offline, Flathub not answering) is not "no updates": 설치됨 said
    # "모든 앱이 최신 상태입니다" then. {"error": ...} instead; the page says that the check failed.
    rc, o = sh(["flatpak", "remote-ls", "--updates", "--app", "--columns=application,version"], 120)
    if rc != 0:
        return {"error": "offline"}
    res = []
    for l in o.splitlines():
        p = l.split("\t")
        if p and p[0]:
            a = _get(p[0])
            res.append({"id": p[0], "name": a["name"] if a else p[0], "icon": a["icon"] if a else "", "version": p[1] if len(p) > 1 else ""})
    return res


def launch_argv(app_id, source, pkg):
    inst = installed_set()
    if source == "flathub" and pkg.lower() in inst["flatpak"]:
        return ["flatpak", "run", pkg]
    a = _get(app_id)
    did = (a["id"] if a else app_id)
    if a:   # the installed copy is the repository package: start its own desktop file (see _parse)
        rep = a if a["source"] == "repo" else (a.get("alt") or {})
        if not rep.get("desktop") and rep.get("bin"):
            return ["konsole", "--hold", "-e", rep["bin"]]      # command-line program
        did = rep.get("desktop") or did
    nat = NATIVE.get((a["id"] if a else app_id).lower())
    if nat and nat[0] in inst["repo"]:
        did = nat[1]
    return ["gtk-launch", did]


def install_argv(source, pkg):
    if source == "flathub":
        return ["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", pkg]
    return ["pkexec", HELPER, "install", pkg]


def remove_argv(source, pkg):
    if source == "flathub":
        return ["flatpak", "uninstall", "-y", "--noninteractive", "--system", pkg]
    return ["pkexec", HELPER, "remove", pkg]


# ---- Windows games (delay-winboot, docs/ko/windows-switch.md) ---------------------------------
def wingames():
    """Data of the "Windows 게임" page: curated anti-cheat games and launchers that DelayOS can install
    into the real Windows of this PC. available is False without a Windows install + its helper.
    Cheap (cached inventory only, no root)."""
    import sys
    if "/usr/share/delayos/winboot" not in sys.path:
        sys.path.append("/usr/share/delayos/winboot")
    import wbgames
    return wbgames.store_view()


def edition():
    """Full or Minimal installation (delay-edition status; /var/lib/delay/edition is written by the installer)."""
    try:
        with open("/var/lib/delay/edition") as f:
            return {"edition": "minimal" if f.read().strip() == "minimal" else "full"}
    except OSError:
        return {"edition": "full"}
