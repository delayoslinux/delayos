# 하는 일: 스토어의 뒤쪽 일을 해요. 앱 목록(Flathub + 저장소)을 만들고, 검색하고, 설치됐는지 알려 줘요.
# 부르는 곳: store/qml/*.qml 이 sys.call("storeback.함수이름")으로 불러요 (delay-store).
#   macapps/macback.py, macapps/qml/main.qml, welcome/qml/main.qml 도 써요.
"""DelayOS Store backend: AppStream index (Flathub + official Arch repos), search, install/remove with progress.

Sources
  flathub : system Flatpak remote "flathub"; metadata from its AppStream (flatpak update --appstream),
            installs through libflatpak (gi) transactions for real progress, CLI fallback.
  repo    : official repositories; metadata from archlinux-appstream-data (/usr/share/swcatalog),
            installs through pkexec /usr/lib/delayos/delay-sys-helper (pacman).
The parsed index is cached as JSON in ~/.cache/delayos/store/ and rebuilt when the AppStream files change.
"""
import glob
import json
import os
import re
import sys
import threading
import time

from syskit import sh, flatpak_apps, pacman_names
if "/usr/share/delayos/apps/common" not in sys.path:
    sys.path.append("/usr/share/delayos/apps/common")
from i18n import tr, KOREAN     # noqa: E402

CACHE = os.path.expanduser("~/.cache/delayos/store")
LANG = "ko" if KOREAN else "en"      # AppStream texts: Korean in a Korean session, else the untranslated (English) one. TODO for more UI languages: i18n.locale_code() and its chain
SWCAT = "/usr/share/swcatalog"
INDEX_V = 4          # format of the cached index; raise it when _parse() changes what it stores
_lock = threading.Lock()
_index = {"apps": {}, "ready": False, "built": 0}

# The curated catalogue (popularity, sizes, Korean/English summaries, vendor installers for Windows-only apps)
# and the home page's "추천 앱" bundle are data files: /usr/share/delayos/store/catalog.json and recommended.json.
# The installer may rewrite recommended.json; both are read at run time.
STORE_DATA = "/usr/share/delayos/store"
CATALOG = os.environ.get("DELAY_STORE_CATALOG", STORE_DATA + "/catalog.json")
RECOMMENDED = os.environ.get("DELAY_STORE_RECOMMENDED", STORE_DATA + "/recommended.json")
TRENDING = ["com.usebottles.bottles", "io.github.ilya_zlobintsev.LACT", "net.davidotek.pupgui2", "com.vysp3r.ProtonPlus",
            "org.prismlauncher.PrismLauncher", "io.github.flattool.Warehouse", "com.github.tchx84.Flatseal",
            "org.signal.Signal", "md.obsidian.Obsidian", "com.visualstudio.code", "org.blender.Blender", "org.kde.kdenlive"]
# apps whose icons the home banner draws on its floating tiles (Hero.qml iconApps)
HERO_IDS = ["com.valvesoftware.Steam", "com.discordapp.Discord", "org.libreoffice.LibreOffice", "org.gimp.GIMP",
            "org.mozilla.firefox", "com.google.Chrome", "org.telegram.desktop", "com.spotify.Client"]
# catalogue source -> what the installer and the QML call it
_SRC = {"flathub": "flathub", "flatpak": "flathub", "repo": "repo", "delayos": "repo", "engine": "engine", "web": "web"}
_ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._+-]{0,127}$")
_PKG_RE = re.compile(r"^[a-z0-9@_+][a-z0-9@._+-]*( [a-z0-9@_+][a-z0-9@._+-]*)*$")
_FP_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_.-]{2,120}$")
_URL_RE = re.compile(r"^https://[A-Za-z0-9.-]+(/[A-Za-z0-9/_.~%?=&+:-]*)?$")
# Flathub apps that DelayOS ships (or its welcome wizard installs) as a native package which Arch's
# AppStream data does not know: flatpak id (lower case) -> (package, desktop file id). Without this
# the Store offered "설치" for the Chrome that is already there and installed a second copy.
NATIVE = {
    "com.google.chrome": ("google-chrome", "google-chrome"),
    # the welcome wizard installs Firefox from the repo (and the first round-18 images shipped it): shown as installed,
    # opened and removed as that package instead of a second copy from Flathub
    "org.mozilla.firefox": ("firefox", "firefox"),
}


CATEGORIES = [  # id (the catalogue's "category"), label, appstream categories
    ("popular", tr("인기"), None), ("Browsers", tr("브라우저"), ["WebBrowser"]), ("Chat", tr("채팅"), ["Chat", "InstantMessaging"]),
    ("Media", tr("음악과 동영상"), ["AudioVideo", "Audio", "Video"]), ("Office", tr("오피스"), ["Office"]),
    ("Creative", tr("사진과 디자인"), ["Graphics", "Photography"]), ("Development", tr("개발"), ["Development", "IDE"]),
    ("Hardware", tr("하드웨어"), ["HardwareSettings", "Monitor"]),
    ("Utilities", tr("도구"), ["Utility", "System"]), ("Gaming", tr("게임 도구"), ["Game"]), ("Education", tr("교육"), ["Education", "Science"]),
]
OLD_CATS = {"Game": "Gaming", "Graphics": "Creative", "AudioVideo": "Media", "Network": "Browsers", "Utility": "Utilities"}


# ---- catalogue (catalog.json) and the recommended bundle (recommended.json) ---------------------------------
def _read_json(path):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def catalog_doc():
    d = _read_json(CATALOG)
    if not isinstance(d, dict) or not isinstance(d.get("apps"), list):
        d = {"apps": [], "categories": []}
    return d


def _txt(v):
    """{"en": ..., "ko": ...} -> the UI language's text (Korean in a Korean session, English otherwise)"""
    if isinstance(v, dict):
        return str(v.get(LANG) or v.get("en") or v.get("ko") or "")
    return v if isinstance(v, str) else ""


def _txt_all(v):
    return " ".join(str(x) for x in v.values()) if isinstance(v, dict) else (v if isinstance(v, str) else "")


# 어려운 부분: 목록 파일의 id·패키지 이름·주소를 여기서 검사해요. 통과한 값만 설치 명령에 들어가요.
def _entry(e, apps, by_pkg):
    """A catalogue / recommended entry -> (app dict as the index keeps them, the index app it replaces or None).
    The AppStream data of the same app (description, screenshots, local icon) is kept; source and package
    come from the entry. Everything that reaches an argv is checked here."""
    if not isinstance(e, dict):
        return None, None
    aid = str(e.get("id") or "")
    src = _SRC.get(e.get("source"))
    if not _ID_RE.match(aid) or not src:
        return None, None
    pkg = " ".join(str(e.get("pkg") or "").split())
    url = str(e.get("url") or "")
    if src == "flathub":
        pkg = pkg or aid
        if not _FP_RE.match(pkg):
            return None, None
    elif src == "repo":
        if not _PKG_RE.match(pkg):
            return None, None
    elif not _URL_RE.match(url):
        return None, None
    first = pkg.split()[0] if pkg else ""
    base = apps.get(aid.lower()) or (by_pkg.get(first.lower()) if first else None)
    a = dict(base) if base else {"desktop": "", "bin": "", "dev": "", "cats": [], "kw": "", "desc": "", "shots": [], "license": "",
                                 "home": "", "version": "", "verified": False, "icon": "", "summary": ""}
    if base and base["source"] != src:
        alt = base.get("alt") or {}
        # the other source stays known: installed through it, the app counts as installed and opens from there
        a["alt"] = {"source": base["source"], "pkg": base["pkg"], "desktop": base.get("desktop", ""), "bin": base.get("bin", "")}
        a["desktop"], a["bin"] = (alt.get("desktop", ""), alt.get("bin", "")) if alt.get("source") == src else ("", "")
    a.update(id=aid, name=str(e.get("name") or a.get("name") or aid), source=src, pkg=first, pkgs=pkg, url=url, catalog=True)
    summ = _txt(e.get("summary"))
    if summ:
        a["summary"] = summ
    if not a.get("desc"):
        a["desc"] = a.get("summary") or ""
    icon = str(e.get("icon") or "")
    if icon and not str(a.get("icon") or "").startswith("/"):
        a["icon"] = icon
    # (an entry without these keeps what the app already had: recommended.json names only id, source, package)
    a["ccat"] = str(e.get("category") or a.get("ccat") or "")
    a["popular"] = bool(e.get("popular", a.get("popular", False)))
    try:
        a["size"] = max(0, int(e.get("size", a.get("size", 0)) or 0))
    except (TypeError, ValueError):
        a["size"] = 0
    if e.get("desktop") and not a.get("desktop"):
        a["desktop"] = str(e["desktop"])
    if e.get("bin") and not a.get("bin"):
        a["bin"] = str(e["bin"])
    a["cli"] = bool(e.get("cli", a.get("cli", False)))
    a["kw"] = " ".join(x for x in (a.get("kw") or "", _txt_all(e.get("summary")), a["name"]) if x)
    return a, base


def _lang_extra(e):
    """recommended.json "langPkgs": {"ko": "libreoffice-fresh-ko"} -> the packages for the UI language ("" for none)"""
    lp = e.get("langPkgs")
    if not isinstance(lp, dict):
        return ""
    from i18n import locale_code
    code = "ko" if KOREAN else locale_code().split("_")[0].lower()
    v = lp.get(code)
    return " ".join(str(v).split()) if isinstance(v, str) and _PKG_RE.match(" ".join(str(v).split()) or "-") else ""


def _rec_norm(e, apps):
    """A recommended.json entry with its source resolved: "aur" becomes the repository package when a sync
    repository (DelayOS's own included) has it, else the app's Flathub version; still "aur" when neither exists."""
    if not isinstance(e, dict):
        return None
    e = dict(e)
    pkg = " ".join(str(e.get("pkg") or "").split())
    if e.get("source") == "aur":
        if pkg and _PKG_RE.match(pkg) and sh(["pacman", "-Si", pkg.split()[0]], 20)[0] == 0:
            e["source"] = "repo"
        else:
            fl = apps.get(str(e.get("id") or "").lower())
            alt = (fl or {}).get("alt") or {}
            if fl and fl["source"] == "flathub":
                e["source"], e["pkg"] = "flathub", fl["pkg"]
            elif alt.get("source") == "flathub":
                e["source"], e["pkg"] = "flathub", alt["pkg"]
    if e.get("source") in ("repo", "delayos"):
        extra = _lang_extra(e)
        if extra:
            e["pkg"] = pkg + " " + extra
    return e


def _has_nvidia():
    """A display controller (PCI class 0x03xxxx) from NVIDIA (vendor 0x10de): read from sysfs, no lspci."""
    for d in glob.glob("/sys/bus/pci/devices/*"):
        try:
            with open(d + "/vendor") as f:
                if f.read().strip().lower() != "0x10de":
                    continue
            with open(d + "/class") as f:
                if f.read().strip().lower().startswith("0x03"):
                    return True
        except OSError:
            continue
    return False


def _apply_catalog(apps):
    """Merge the catalogue and the recommended apps into the index (in place); returns the catalogue ids in order."""
    by_pkg = {}
    for x in apps.values():
        by_pkg.setdefault(x["pkg"].lower(), x)
    order = []
    entries = list(catalog_doc().get("apps", []))
    rec = _read_json(RECOMMENDED)
    rec = rec.get("apps") if isinstance(rec, dict) else None
    ids = {str(e.get("id") or "").lower() for e in entries if isinstance(e, dict)}
    for e in rec if isinstance(rec, list) else []:
        if isinstance(e, dict) and str(e.get("id") or "").lower() not in ids:
            entries.append(_rec_norm(e, apps))      # a recommended app the catalogue does not list: one entry as well
    for e in entries:
        if isinstance(e, dict) and e.get("requires") == "nvidia" and not _has_nvidia():
            continue        # nvidia-settings: only on a PC with an NVIDIA graphics card
        try:
            a, base = _entry(e, apps, by_pkg)
        except Exception:      # noqa: one bad entry never takes the Store down
            continue
        if not a:
            continue
        if base and base["id"].lower() != a["id"].lower():
            apps.pop(base["id"].lower(), None)
        apps[a["id"].lower()] = a
        order.append(a["id"].lower())
    return order


def _cat_apps():
    """The catalogue apps in the catalogue's order"""
    apps = _index["apps"]
    return [apps[k] for k in _index.get("order", []) if k in apps]


def _cat_label(cid):
    return dict((c[0], c[1]) for c in CATEGORIES).get(cid, cid)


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
    # only here (the index is rebuilt when the AppStream files changed): not imported at every start of the Store
    # 주의(성능): 이걸 바꾸면 느려져요 — gzip·XML 모듈을 파일 맨 위에서 불러오면 스토어를 켤 때마다 시간이 들어요
    import gzip
    import xml.etree.ElementTree as ET
    apps = {}
    op = gzip.open if path.endswith(".gz") else open
    try:
        f = op(path, "rb")
    except Exception:
        return apps
    with f:
        # a half-downloaded or damaged AppStream file (EOFError, BadGzipFile, ParseError) ends the list instead of the whole index build
        def _safe(it):
            try:
                yield from it
            except Exception:
                return
        for ev, el in _safe(ET.iterparse(f, events=("end",))):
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
    d = _flathub_dir()
    if not d or time.time() - os.path.getmtime(d) > 3 * 86400:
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
                if c.get("sig") == [list(x) for x in sig] and c.get("v") == INDEX_V and c.get("lang", "ko") == LANG:
                    _index["order"] = _apply_catalog(c["apps"])
                    _index["apps"] = c["apps"]
                    _index["ready"] = True
                    _refresh_later()
                    return status()
            except Exception:
                pass
        # First start (no index yet): the window waits for this, so the catalog download gets 25 s here.
        # With a network that swallows packets it used to hold the Store (and this lock) for 300 s; the
        # index is then built from what is on disk and the background refresh below fetches the rest.
        # 주의(성능): 이걸 바꾸면 느려져요 — 맨 처음 켤 때 창이 이 내려받기를 기다려서 25초까지만 기다리게 했어요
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
        # the cache holds the AppStream data only; the catalogue is merged in at every start (it may change)
        try:
            with open(cache + ".tmp", "w", encoding="utf-8") as f:
                json.dump({"v": INDEX_V, "lang": LANG, "sig": [list(x) for x in _sources_sig()], "apps": apps}, f, ensure_ascii=False)
            os.replace(cache + ".tmp", cache)
        except Exception:
            pass
        _index["order"] = _apply_catalog(apps)
        _index["apps"] = apps
        _index["ready"] = True
        return status()


def status():
    return {"ready": _index["ready"], "count": len(_index["apps"]), "flathub": bool(_flathub_dir()),
            "repo": bool(glob.glob(SWCAT + "/xml/*.xml.gz"))}


def _lite(a, inst=None):
    if a is None:
        return None
    r = {k: a.get(k) for k in ("id", "name", "summary", "dev", "icon", "source", "pkg", "verified", "size", "pkgs", "url", "ccat", "cli")}
    if inst is not None:
        r["installed"] = _is_installed(a, inst)
        _native(a, inst, r)
    return r


_PKG_MAPS = [None, {}, {}]      # [the index dict they were made from, package -> app, alt package -> app]


# 주의(성능): 이걸 바꾸면 느려져요 — 이 표가 없으면 앱 하나를 찾을 때마다 수천 개를 처음부터 훑어요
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
    return getattr(sys.modules.get("installer"), "JOBS_DONE", 0)


# 주의(성능): 이걸 바꾸면 느려져요 — 동시에 온 두 질문이 디스크를 한 번만 읽도록 0.25초 동안 답을 나눠 써요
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
    if a["source"] in ("engine", "web"):        # a Windows installer / a web page: nothing the Store can see
        return False
    if a["source"] == "flathub" and a["pkg"].lower() in inst["flatpak"]:
        return True
    if a["source"] == "repo" and a["pkg"] in inst["repo"]:
        return True
    alt = a.get("alt")
    if alt and (alt["pkg"].lower() in inst["flatpak"] if alt.get("source") == "flathub" else alt["pkg"] in inst["repo"]):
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
    """Home page: "전 세계에서 많이 쓰는 앱" (the catalogue's popular apps), a few category rows, the category
    tiles and the icons the home banner draws."""
    build_index()
    inst = installed_set()
    cat = _cat_apps()
    popular = [_lite(a, inst) for a in cat if a.get("popular")]
    rows = []
    for cid in ("Browsers", "Chat", "Media", "Creative", "Gaming", "Development"):
        lst = [_lite(a, inst) for a in cat if a.get("ccat") == cid][:6]
        if lst:
            rows.append({"id": cid, "label": _cat_label(cid), "apps": lst})
    icons = {}
    for k in HERO_IDS:
        a = _get(k)
        icons[k] = a.get("icon", "") if a else ""
    return {"popular": popular, "essentials": popular, "rows": rows, "icons": icons,
            "categories": [{"id": c[0], "label": c[1]} for c in CATEGORIES], "status": status()}


def category(cid, limit=400):
    build_index()
    inst = installed_set()
    cid = OLD_CATS.get(cid, cid)
    cat = _cat_apps()
    if cid == "popular":
        lst = [a for a in cat if a.get("popular")] + [a for a in cat if not a.get("popular")]
    elif cid == "trending":
        lst = [_get(i) for i in TRENDING]
    elif cid == "Windows":      # Windows-only apps: the vendor's installer runs in the Delay Engine
        lst = [a for a in cat if a["source"] == "engine"]
    else:
        cats = dict((c[0], c[2]) for c in CATEGORIES).get(cid) or [cid]
        first = [a for a in cat if a.get("ccat") == cid]
        rest = [a for a in _index["apps"].values() if not a.get("catalog") and any(c in a["cats"] for c in cats)]
        rest.sort(key=lambda a: (not a.get("verified"), a["source"] != "flathub", a["name"].lower()))
        lst = first + rest
    lst = [a for a in lst if a]
    return {"id": cid, "apps": [_lite(a, inst) for a in lst[:limit]]}


def recommended():
    """Home page "추천 앱" bundle: recommended.json, each app with its resolved source, packages (the UI
    language's extra packages included) and whether it is installed. source "aur" here means: no repository
    and no Flathub version, the QML offers it in a terminal (yay)."""
    build_index()
    inst = installed_set()
    d = _read_json(RECOMMENDED)
    items = d.get("apps") if isinstance(d, dict) else None
    res = []
    for e in items if isinstance(items, list) else []:
        n = _rec_norm(e, _index["apps"])
        if not n:
            continue
        a, _ = _entry(n, _index["apps"], _pkg_maps()[0])
        if a:
            x = _lite(a, inst)
            x["installed"] = _is_installed(a, inst)
            res.append(x)
            continue
        pkg = " ".join(str(n.get("pkg") or "").split())
        if n.get("source") == "aur" and _ID_RE.match(str(n.get("id") or "")) and _PKG_RE.match(pkg or "-"):
            base = _get(n["id"]) or {}
            res.append({"id": n["id"], "name": str(n.get("name") or n["id"]), "summary": base.get("summary", ""),
                        "icon": base.get("icon", ""), "source": "aur", "pkg": pkg.split()[0], "pkgs": pkg,
                        "installed": pkg.split()[0] in inst["repo"], "size": 0})
    return {"apps": res}


def engine_plan(app_id):
    """A Windows-only app of the catalogue: where its official installer is saved (the Downloads folder) and
    the curl command that fetches it from the vendor's own address. The QML runs it (sys.spawn, progress
    from curl's bar) and then opens the file with delay-open (Delay Engine)."""
    build_index()
    a = _get(app_id)
    if not a or a.get("source") != "engine" or not _URL_RE.match(a.get("url") or ""):
        return {"error": "not a Delay Engine app"}
    from userdirs import user_dir
    d = user_dir("DOWNLOAD")
    name = re.sub(r"[^A-Za-z0-9._-]", "_", a["url"].split("?")[0].rsplit("/", 1)[-1]) or "setup.exe"
    if not name.lower().endswith((".exe", ".msi")):
        name += ".exe"
    try:
        os.makedirs(d, exist_ok=True)
    except OSError:
        return {"error": "no download folder"}
    dest = os.path.join(d, name)
    return {"dest": dest, "argv": ["curl", "-fL", "--retry", "2", "--connect-timeout", "20", "-#", "-o", dest, a["url"]]}


_SEARCH_ROWS = [None, []]       # [the index dict, [(name, id, keywords, summary) lowercased + the app]]


# 주의(성능): 이걸 바꾸면 느려져요 — 없으면 검색할 때마다 앱 수천 개의 글자를 소문자로 다시 바꿔요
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
    d["catLabels"] = [c[1] for c in CATEGORIES[1:] if c[0] == a.get("ccat") or (c[2] and any(x in a["cats"] for x in c[2]))]
    d.setdefault("size", 0)
    return d


def installed_apps():
    build_index()
    inst = installed_set()
    res = []
    from pkgs import PROTECTED
    for a in _index["apps"].values():
        if _is_installed(a, inst):
            x = _lite(a, inst)
            alt = a.get("alt") or {}
            if a["source"] == "repo" and a["pkg"] in inst["repo"]:
                pass
            elif a["source"] != "flathub" and alt.get("source") == "flathub" and alt["pkg"].lower() in inst["flatpak"]:
                x["source"], x["pkg"] = "flathub", alt["pkg"]       # a catalogue repo app installed from Flathub
            elif not (a["source"] == "flathub" and a["pkg"].lower() in inst["flatpak"]):
                nat = NATIVE.get(a["id"].lower())
                x["source"], x["pkg"] = "repo", nat[0] if nat and nat[0] in inst["repo"] else alt.get("pkg", a["pkg"])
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
    alt = (a or {}).get("alt") or {}
    if alt.get("source") == "flathub" and alt["pkg"].lower() in inst["flatpak"] and not (source == "repo" and pkg in inst["repo"]):
        return ["flatpak", "run", alt["pkg"]]       # a catalogue repo app whose Flathub version is the installed one
    did = (a["id"] if a else app_id)
    if a:   # the installed copy is the repository package: start its own desktop file (see _parse)
        rep = a if a["source"] == "repo" else alt
        if not rep.get("desktop") and rep.get("bin"):
            return ["konsole", "--hold", "-e", rep["bin"]]      # command-line program
        did = rep.get("desktop") or did
    nat = NATIVE.get((a["id"] if a else app_id).lower())
    if nat and nat[0] in inst["repo"]:
        did = nat[1]
    return ["gtk-launch", did]


PROTON_TOOLS = ("/usr/share/steam/compatibilitytools.d/proton-delayos/proton",
                "/usr/share/steam/compatibilitytools.d/proton-cachyos/proton")


def proton_present():
    """Proton for Steam's Windows games (proton-delayos, an older proton-cachyos) or umu-launcher (CPUs without x86-64-v3)."""
    import shutil
    return any(os.path.exists(p) for p in PROTON_TOOLS) or bool(shutil.which("umu-run"))


def linux_support_present():
    """Whether "Linux 앱 지원" (apps of other Linux systems, linuxapps.py) is installed."""
    import shutil
    return bool(shutil.which("distrobox") and shutil.which("podman"))


def edition():
    """Full or Lite installation (delay-edition status; /var/lib/delay/edition is written by the installer; an older
    "minimal" is Lite), and whether Proton and Linux app support are there (the Store's Lite hints). Cheap: files only."""
    ed = "full"
    try:
        with open("/var/lib/delay/edition") as f:
            if f.read().strip() in ("lite", "minimal"):
                ed = "lite"
    except OSError:
        pass
    return {"edition": ed, "proton": proton_present(), "linux": linux_support_present()}
