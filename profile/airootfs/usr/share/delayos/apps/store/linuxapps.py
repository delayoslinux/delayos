# 하는 일: Debian·Ubuntu·Fedora 앱을 "Linux 앱 지원"(Distrobox + Podman) 안에 설치하고 지우고, 시작 메뉴에 넣어요.
# 부르는 곳: store/qml/LinuxPage.qml 이 sys.call("linuxapps.함수이름")으로,
#   /usr/bin/delay-linuxapp 이 linuxapps.main()으로 불러요.
"""Store page "다른 리눅스 앱": apps of Debian, Ubuntu and Fedora in a Distrobox container (Podman), standard library only.

Used by the Store (qml/LinuxPage.qml, through sys.call) and by /usr/bin/delay-linuxapp (the same code from a terminal,
and for .deb / .rpm files). Details: docs/ko/android-linux-apps.md

  create    first use of a distribution: `distrobox create` (image from the registry), first start of the container
  install   package manager inside the container, then every new desktop entry is exported with distrobox-export
            to the Start menu; the entry runs `delay-linuxapp run`, which stops the container again when the
            last app of it has been closed (a running container is 20 to 60 MB of conmon, a stopped one costs nothing)
  remove    package + exported entries + icons; the container and its image go with the last app
  nothing runs at boot and no Podman process is started to show the page: the page reads its own state file
"""
import glob
import json
import os
import re
import shlex
import signal
import subprocess
import sys
import threading
import time

if "/usr/share/delayos/apps/common" not in sys.path:
    sys.path.append("/usr/share/delayos/apps/common")
from i18n import tr     # noqa: E402

HOME = os.path.expanduser("~")
STATE = os.path.join(HOME, ".local/share/delayos/linuxapps.json")
APPS = os.path.join(HOME, ".local/share/applications")
ICONS = os.path.join(HOME, ".local/share/icons/delayos-linuxapps")
LOG = os.path.join(HOME, ".cache/delayos/linuxapps.log")
FONTS = "/usr/local/share/fonts/delayos-host"        # the host's /usr/share/fonts, read-only (Korean fonts for the apps)

DISTROS = {
    "debian": {"label": "Debian", "image": "docker.io/library/debian:stable", "box": "delay-debian", "pm": "apt"},
    "ubuntu": {"label": "Ubuntu", "image": "docker.io/library/ubuntu:24.04", "box": "delay-ubuntu", "pm": "apt"},
    "fedora": {"label": "Fedora", "image": "registry.fedoraproject.org/fedora:latest", "box": "delay-fedora", "pm": "dnf"},
}

# (package, name, 한국어 설명, distributions without it)
CURATED = [
    ("gimp", "GIMP", tr("사진 편집과 이미지 제작"), ()),
    ("inkscape", "Inkscape", tr("벡터 그래픽 편집기"), ()),
    ("krita", "Krita", tr("디지털 페인팅 프로그램"), ()),
    ("darktable", "darktable", tr("RAW 사진 현상과 관리"), ()),
    ("audacity", "Audacity", tr("소리 녹음과 편집"), ()),
    ("kdenlive", "Kdenlive", tr("동영상 편집기"), ()),
    ("vlc", "VLC", tr("모든 동영상과 음악 재생"), ("fedora",)),
    ("handbrake", "HandBrake", tr("동영상 변환"), ("fedora",)),
    ("obs-studio", "OBS Studio", tr("화면 녹화와 방송"), ("fedora",)),
    ("blender", "Blender", tr("3D 모델링과 애니메이션"), ()),
    ("libreoffice", "LibreOffice", tr("문서, 표, 프레젠테이션"), ()),
    ("evince", tr("문서 보기(Evince)"), tr("PDF 문서 보기"), ()),
    ("okular", "Okular", tr("PDF와 전자책 보기"), ()),
    ("xournalpp", "Xournal++", tr("손글씨 필기와 PDF 주석"), ()),
    ("scribus", "Scribus", tr("출판 편집 디자인"), ()),
    ("filezilla", "FileZilla", tr("FTP 파일 전송"), ()),
    ("transmission-gtk", "Transmission", tr("토렌트 내려받기"), ()),
    ("remmina", "Remmina", tr("원격 데스크톱 접속"), ()),
    ("meld", "Meld", tr("파일 비교와 병합"), ()),
    ("geany", "Geany", tr("가벼운 코드 편집기"), ()),
    ("mousepad", "Mousepad", tr("간단한 텍스트 편집기"), ()),
    ("galculator", "Galculator", tr("작은 계산기"), ()),
    ("gnome-calculator", tr("GNOME 계산기"), tr("과학 계산기"), ()),
    ("sqlitebrowser", "DB Browser for SQLite", tr("SQLite 데이터베이스 보기"), ()),
    ("gwenview", "Gwenview", tr("이미지 보기"), ()),
    ("rhythmbox", "Rhythmbox", tr("음악 재생과 관리"), ()),
    ("shotwell", "Shotwell", tr("사진 관리"), ()),
    ("kicad", "KiCad", tr("전자 회로 설계"), ()),
    ("gnucash", "GnuCash", tr("가계부와 회계"), ()),
    ("pinta", "Pinta", tr("간단한 그림판"), ("fedora",)),
]


def _log(text):
    try:
        os.makedirs(os.path.dirname(LOG), exist_ok=True)
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(text.rstrip("\n") + "\n")
    except OSError:
        pass


def say(pct, text):
    print("@@ %d %s" % (pct, text), flush=True)


def run(cmd, timeout=60, **kw):
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout, **kw)
        return p.returncode, p.stdout
    except Exception as e:
        return 127, str(e)


def stream(cmd, on_line, timeout=3600):
    """Run cmd, hand every output line to on_line (and the log). Returns (returncode, last non-empty lines)."""
    last = []
    try:
        # own process group: on a time-out distrobox and the podman / package manager under it go together
        # (podman kept the pipe open, so killing distrobox alone left the read below waiting)
        p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             errors="replace", bufsize=1, process_group=0)
    except OSError as e:
        return 127, [str(e)]

    def kill():
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except OSError:
            pass
    # The time-out was checked only when a line arrived: a command that hung without output (a stalled image
    # download, a package manager waiting on a lock) was never stopped. A timer kills it whatever it prints.
    timer = threading.Timer(timeout, kill)
    timer.daemon = True
    timer.start()
    try:
        for line in p.stdout:
            line = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", line).rstrip()
            if not line:
                continue
            _log(line)
            last = (last + [line])[-6:]
            on_line(line)
    except BaseException:
        kill()                      # Ctrl+C in delay-linuxapp: the own process group does not get the terminal's signal
        raise
    finally:
        timer.cancel()
    return p.wait(), last


# ---- state ----------------------------------------------------------------------------------------------
def load():
    try:
        with open(STATE, encoding="utf-8") as f:
            s = json.load(f)
            return s if isinstance(s, dict) else {}
    except Exception:
        return {}


def save(s):
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    with open(STATE + ".tmp", "w", encoding="utf-8") as f:
        json.dump(s, f, ensure_ascii=False, indent=1)
    os.replace(STATE + ".tmp", STATE)


def _tools():
    import shutil
    return bool(shutil.which("distrobox") and shutil.which("podman"))


# 주의(성능): 이걸 바꾸면 느려져요 — podman을 실행하지 않고 파일만 읽어요 (실행하면 느리고 프로세스가 남아요)
def _box_names():
    """Container names from Podman's own record on disk (no podman process: asking it would start its pause process)."""
    names = set()
    for f in glob.glob(os.path.join(HOME, ".local/share/containers/storage/*-containers/containers.json")):
        try:
            with open(f, encoding="utf-8") as fh:
                for c in json.load(fh) or []:
                    names.update(c.get("names") or [])
        except Exception:
            pass
    return names


def status():
    """Cheap (no process): which distributions have a container and which apps are installed through them."""
    s = load()
    boxes = _box_names()
    res = {"tools": _tools(), "distros": []}
    for k, d in DISTROS.items():
        apps = s.get(k, {}).get("apps", {})
        res["distros"].append({"id": k, "label": d["label"], "box": d["box"], "exists": d["box"] in boxes,
                               "apps": [dict(pkg=p, **{x: v for x, v in a.items() if x in ("name", "files", "when")}) for p, a in apps.items()]})
    return res


def catalog(distro):
    d = DISTROS.get(distro)
    if not d:
        return []
    have = load().get(distro, {}).get("apps", {})
    return [{"pkg": p, "name": n, "summary": t, "installed": p in have, "source": "curated"}
            for p, n, t, no in CURATED if distro not in no]


# ---- search ---------------------------------------------------------------------------------------------
def _get_json(url, timeout=8):
    # 주의(성능): 이걸 바꾸면 느려져요 — 네트워크 모듈은 검색할 때만 불러와요 (설치·제거 때는 필요 없어요)
    import urllib.request       # only for the search (http.client and ssl are not loaded for install / remove)
    req = urllib.request.Request(url, headers={"User-Agent": "DelayOS-Store", "Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.load(r)


def search(distro, q):
    """Curated apps that match, then package names of the distribution's own index (Debian: sources.debian.org,
    Ubuntu: Launchpad, Fedora: mdapi), at most 24 rows. Offline: the curated rows only."""
    q = (q or "").strip().lower()
    if not q or distro not in DISTROS:
        return []
    have = load().get(distro, {}).get("apps", {})
    res = [c for c in catalog(distro) if q in c["pkg"] or q in c["name"].lower() or q in c["summary"].lower()]
    seen = {c["pkg"] for c in res}
    from urllib.parse import quote
    qq = quote(q, safe="")
    names = []
    try:
        if distro == "debian":
            r = _get_json("https://sources.debian.org/api/search/%s/?suite=stable" % qq)["results"]
            names = ([r["exact"]["name"]] if r.get("exact") else []) + [x["name"] for x in r.get("other", [])]
        elif distro == "ubuntu":
            r = _get_json("https://api.launchpad.net/devel/ubuntu/+archive/primary?ws.op=getPublishedSources&source_name=%s"
                          "&exact_match=false&status=Published&distro_series=https://api.launchpad.net/devel/ubuntu/noble&ws.size=24" % qq)
            names = [x["source_package_name"] for x in r.get("entries", [])]
        else:
            r = _get_json("https://mdapi.fedoraproject.org/rawhide/pkg/%s" % qq)
            res.append({"pkg": q, "name": q, "summary": r.get("summary", ""), "installed": q in have, "source": "web"})
            seen.add(q)
    except Exception:
        pass
    for n in names:
        if n not in seen and re.fullmatch(r"[a-z0-9][a-z0-9+.\-]*", n):
            seen.add(n)
            res.append({"pkg": n, "name": n, "summary": tr("%s 패키지") % DISTROS[distro]["label"], "installed": n in have, "source": "web"})
    return res[:24]


# ---- disk usage -----------------------------------------------------------------------------------------
def usage():
    """Disk used by the containers and their images (podman is only asked when a container exists)."""
    boxes = _box_names()
    out = {"total": 0, "distros": []}
    if not boxes or not _tools():
        return out
    rc, o = run(["podman", "ps", "-a", "--size", "--format", "json"], 30)
    ctr = {}
    try:
        for c in json.loads(o):
            n = (c.get("Names") or [""])[0]
            sz = c.get("Size") or {}
            ctr[n] = int(sz.get("rwSize") or 0)
    except Exception:
        pass
    rc, o = run(["podman", "images", "--format", "json"], 30)
    img = {}
    try:
        for i in json.loads(o):
            for n in i.get("Names") or []:
                img[n] = int(i.get("Size") or 0)
    except Exception:
        pass
    for k, d in DISTROS.items():
        if d["box"] not in boxes:
            continue
        i = img.get(d["image"], 0) or next((v for n, v in img.items() if n.split("/")[-1].split(":")[0] == d["image"].split("/")[-1].split(":")[0]), 0)
        c = ctr.get(d["box"], 0)
        out["distros"].append({"id": k, "label": d["label"], "image": i, "container": c, "total": i + c})
        out["total"] += i + c
    return out


# ---- install / remove -----------------------------------------------------------------------------------
PKG_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9+._:\-]*$")


def _enter(box, *cmd):
    return ["distrobox", "enter", "-n", box, "--"] + list(cmd)


def _pm_install(d, pkg):
    if d["pm"] == "apt":
        return ["sudo", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "-q", pkg]
    return ["sudo", "dnf", "install", "-y", "--setopt=install_weak_deps=False", pkg]


def _pm_remove(d, pkg):
    if d["pm"] == "apt":
        return ["sudo", "env", "DEBIAN_FRONTEND=noninteractive", "sh", "-c",
                "apt-get remove --purge -y -q %s && apt-get autoremove --purge -y -q" % shlex.quote(pkg)]
    return ["sudo", "sh", "-c", "dnf remove -y %s && dnf autoremove -y" % shlex.quote(pkg)]


def _desktop_files(box):
    rc, o = run(_enter(box, "sh", "-c", "ls /usr/share/applications/*.desktop /usr/local/share/applications/*.desktop 2>/dev/null"), 60)
    return {l.strip() for l in o.splitlines() if l.strip().endswith(".desktop")} if rc in (0, 1, 2) else set()


def _fail(msg, last):
    # The person sees the plain sentence only; the tool's own last lines are in LOG (named under 고급 on the
    # Store's Linux page) and on stderr for delay-linuxapp in a terminal.
    tail = " ".join(last[-2:]) if last else ""
    if tail:
        _log("failed: " + tail)
        if sys.stderr.isatty():
            print(tail[:300], file=sys.stderr)
    # the real reason first: "check the internet connection" was shown for a full disk and for a broken
    # Podman storage as well
    text = " ".join(last or []).lower()
    if "no space left" in text or "disk quota" in text:
        msg = tr("저장 공간이 부족합니다. 파일을 정리한 뒤 다시 시도하세요.")
    elif any(w in text for w in ("configure storage", "layer not known", "storage is corrupt", "corrupted",
                                 "unexpected end of", "invalid character", "loading primary layer store",
                                 "reading information about layer", "database configuration mismatch")):
        # (plain words: the Podman details and the reset command are under 고급 on the Store's Linux page)
        msg = tr("Linux 앱 지원의 저장 공간이 손상되었습니다. Store의 '리눅스 앱' 화면 아래 '고급'에서 복구 방법을 확인하세요.")
    say(100, msg)
    return 1


# 어려운 부분: 설치·제거는 한 번에 하나만 하도록 파일 잠금을 걸어요. 프로그램이 끝날 때까지 잡고 있어요.
def _job_lock():
    """One install or removal at a time: two .deb files opened together ran two package managers in the same
    container (the second failed on the dpkg lock), and both wrote linuxapps.json from the state they had read
    before (one app was missing from the list afterwards and could not be removed)."""
    import fcntl
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    f = open(STATE + ".lock", "w")
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        say(2, tr("다른 설치가 끝나기를 기다리는 중…"))
        fcntl.flock(f, fcntl.LOCK_EX)
    return f


def _ensure_box(k, d, progress=(5, 38)):
    """Create the container (image download) and let it set itself up. True when it is ready."""
    box = d["box"]
    if box not in _box_names():
        say(progress[0], tr("%s 앱을 쓸 준비를 하는 중… (처음 한 번, 필요한 파일 내려받기)") % d["label"])
        rc, last = stream(["distrobox", "create", "-Y", "--name", box, "--image", d["image"], "--no-entry",
                           "--volume", "/usr/share/fonts:%s:ro" % FONTS], lambda l: None)
        if rc != 0:
            _fail(tr("%s 앱을 쓸 준비를 하지 못했습니다. 인터넷 연결을 확인하세요.") % d["label"], last)
            return False
        s = load()
        s.setdefault(k, {"apps": {}})["created"] = int(time.time())
        save(s)
    say(progress[1] - 18, tr("%s 시스템을 시작하는 중… (처음에는 1분 정도)") % d["label"])
    rc, last = stream(_enter(box, "true"), lambda l: None)
    if rc != 0:
        _fail(tr("%s 시스템을 시작하지 못했습니다.") % d["label"], last)
        return False
    return True


def _find_icon(box, name):
    """Copy the icon of an exported entry to the host when distrobox-export did not find it (pixmaps, other themes)."""
    if not name or name.startswith("/"):
        return None
    script = ('n=%s; best=""; for f in /usr/share/icons/hicolor/scalable/apps/$n.svg /usr/share/icons/hicolor/512x512/apps/$n.png '
              '/usr/share/icons/hicolor/256x256/apps/$n.png /usr/share/icons/hicolor/128x128/apps/$n.png /usr/share/icons/hicolor/64x64/apps/$n.png '
              '/usr/share/icons/hicolor/48x48/apps/$n.png /usr/share/pixmaps/$n.png /usr/share/pixmaps/$n.svg /usr/share/pixmaps/$n.xpm; do '
              '[ -f "$f" ] && { best=$f; break; }; done; '
              '[ -z "$best" ] && best=$(find /usr/share/icons /usr/share/pixmaps -name "$n.png" -o -name "$n.svg" 2>/dev/null | head -1); '
              'echo "$best"' % shlex.quote(name))
    rc, o = run(_enter(box, "sh", "-c", script), 60)
    src = o.strip().splitlines()[-1] if o.strip() else ""
    if not src.startswith("/"):
        return None
    os.makedirs(ICONS, exist_ok=True)
    dst = os.path.join(ICONS, "%s-%s%s" % (box, name, os.path.splitext(src)[1] or ".png"))
    rc, _ = run(_enter(box, "cp", "-f", src, dst), 30)
    return dst if rc == 0 and os.path.exists(dst) else None


def _fix_entry(box, k, path, orig):
    """The exported entry: command through delay-linuxapp (stops the container with the last app), a window class that
    matches the Wayland app id (so the taskbar shows the entry's icon), the icon when distrobox could not find it."""
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    base = os.path.basename(orig)[:-len(".desktop")]
    out, icon = [], None
    for l in lines:
        if l.startswith("Exec="):
            l = "Exec=delay-linuxapp run %s %s" % (box, l[5:].strip())
        elif l.startswith("StartupWMClass=") and l.endswith(".desktop"):
            l = "StartupWMClass=" + base
        elif l.startswith("Icon="):
            icon = l[5:]
        out.append(l)
    if not any(l.startswith("StartupWMClass=") for l in out):
        out.append("StartupWMClass=" + base)
    if icon and not icon.startswith("/") and not os.path.exists(os.path.join(HOME, ".local/share/icons/distrobox", icon + ".png")):
        p = _find_icon(box, icon)
        if p:
            out = ["Icon=" + p if l.startswith("Icon=") else l for l in out]
    out += ["X-DelayOS-LinuxApp=" + k, "Keywords=%s;" % DISTROS[k]["label"]]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def install(distro, pkg, source=None):
    """Install one package (source: a local .deb or .rpm instead of the name); progress as `@@ percent text` lines.
    Returns the exit code."""
    d = DISTROS.get(distro)
    if not d or not PKG_RE.match(pkg or ""):
        say(100, tr("패키지 이름이 올바르지 않습니다"))
        return 2
    if not _tools():
        say(100, tr("Linux 앱 지원이 설치되어 있지 않습니다"))
        return 3
    box = d["box"]
    new_box = box not in _box_names()
    if not _ensure_box(distro, d):
        return 1
    # 순서가 중요해요: 설치 전 목록을 먼저 적어 두고, 설치 뒤 목록과 비교해서 새 시작 메뉴 항목을 찾아요.
    before = _desktop_files(box)
    say(42, tr("%s 패키지 목록을 갱신하는 중…") % d["label"])
    upd_failed = False
    if d["pm"] == "apt":
        # the result is kept for the message below (it was ignored: without the lists every install ends in
        # "Unable to locate package", which was reported as "not found in Debian" while the PC was offline)
        urc, ulast = stream(_enter(box, "sudo", "apt-get", "update", "-q"), lambda l: None)
        upd_failed = urc != 0 or any(re.search(r"Failed to fetch|Could not resolve|Temporary failure|Could not connect", l) for l in ulast)
    pct = [45]

    def prog(line):
        if re.match(r"(Get:|Unpacking|Setting up|Installing|Downloading|\s*Installing)", line):
            pct[0] = min(88, pct[0] + 1)
            say(pct[0], tr("%s 설치하는 중…") % pkg)      # (not the package manager's own line: plain words only)
    say(45, tr("%s 설치하는 중…") % pkg)
    rc, last = stream(_enter(box, *_pm_install(d, source or pkg)), prog)
    if rc != 0:
        if upd_failed:
            msg = tr("%s 패키지 목록을 받지 못했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요.") % d["label"]
        elif any("Unable to locate" in l or "No match for argument" in l or "Unable to find a match" in l for l in last + [""]):      # (not "rc == 100": that is apt's code for every error)
            msg = tr("'%s' 패키지를 %s에서 찾지 못했습니다.") % (pkg, d["label"])
        else:
            msg = tr("설치하지 못했습니다.")
        if new_box and not load().get(distro, {}).get("apps"):
            remove_box(distro)
        return _fail(msg, last)      # with the output: _fail names a full disk or broken Podman storage
    say(90, tr("시작 메뉴에 추가하는 중…"))
    new = sorted(_desktop_files(box) - before)
    if d["pm"] == "apt":
        rc, o = run(_enter(box, "sh", "-c", "dpkg -L %s 2>/dev/null | grep '\\.desktop$'" % shlex.quote(pkg)), 30)
    else:
        rc, o = run(_enter(box, "sh", "-c", "rpm -ql %s 2>/dev/null | grep '\\.desktop$'" % shlex.quote(pkg)), 30)
    own = {l.strip() for l in o.splitlines() if l.strip().startswith("/") and l.strip().endswith(".desktop")}
    # the package's own entries; only a package without any (a meta package such as libreoffice) gets the entries of
    # what it pulled in, never the helper programs a normal app depends on (gimp pulls in a terminal emulator)
    new = sorted(own or new)
    files, name = [], pkg
    for orig in new:
        rc, txt = run(_enter(box, "cat", orig), 20)
        if re.search(r"(?m)^NoDisplay=true", txt) or not re.search(r"(?m)^Exec=", txt):
            continue
        before_files = set(os.listdir(APPS)) if os.path.isdir(APPS) else set()
        rc, o = run(_enter(box, "distrobox-export", "--app", orig, "--export-label", "(%s)" % d["label"]), 90)
        made = (set(os.listdir(APPS)) if os.path.isdir(APPS) else set()) - before_files
        for fn in made:
            if fn.endswith(".desktop"):
                try:
                    _fix_entry(box, distro, os.path.join(APPS, fn), orig)
                    files.append(fn)
                except OSError:
                    pass
        m = re.search(r"(?m)^Name=(.+)$", txt)
        if m and name == pkg:
            name = m.group(1).strip()
    s = load()
    s.setdefault(distro, {"apps": {}}).setdefault("apps", {})[pkg] = {"name": name, "files": files, "when": int(time.time())}
    save(s)
    if _users_of(box) == 0:
        stop_box(box)               # idle again: a stopped container costs no memory
    say(100, tr("%s 설치를 마쳤습니다") % name if files else tr("%s 설치를 마쳤습니다 (명령줄 프로그램: 시작 메뉴 항목 없음)") % name)
    return 0


def install_file(distro, path):
    """Install a local .deb / .rpm into the container of that distribution (the home folder is shared with it)."""
    d = DISTROS.get(distro)
    path = os.path.abspath(path)
    if not d or not os.path.isfile(path):
        say(100, tr("파일을 찾을 수 없습니다"))
        return 2
    if not _tools():
        say(100, tr("Linux 앱 지원이 설치되어 있지 않습니다"))
        return 3
    if not _ensure_box(distro, d):
        return 1
    # the container sees the home folder at the same path; anything else (a USB stick under /run/media, /tmp)
    # only through the host's root, which distrobox mounts at /run/host
    if not (path + "/").startswith(os.path.realpath(HOME) + "/") and not (path + "/").startswith(HOME + "/"):
        path = "/run/host" + path
    if d["pm"] == "apt":
        rc, o = run(_enter(d["box"], "dpkg-deb", "-f", path, "Package"), 30)
    else:
        rc, o = run(_enter(d["box"], "rpm", "-qp", "--qf", "%{NAME}", path), 30)
    pkg = o.strip().splitlines()[-1] if rc == 0 and o.strip() else ""
    if not PKG_RE.match(pkg):
        say(100, tr("패키지 파일을 읽지 못했습니다"))
        return 1
    return install(distro, pkg, path)


def remove_box(distro):
    d = DISTROS[distro]
    run(["distrobox", "rm", "-f", d["box"]], 120)
    # without -f: "rmi -f" also deletes every other container made from the same image (the person's own
    # `distrobox create --image debian:stable` box went with the last DelayOS Debian app); in use = kept
    run(["podman", "rmi", d["image"]], 120)
    s = load()
    s.pop(distro, None)
    save(s)
    _pause_cleanup()


def _pause_cleanup():
    """Rootless Podman keeps a tiny `catatonit -P` process after it ran; with no container left it can go."""
    if _box_names():
        return
    pid = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/run/user/%d" % os.getuid()), "libpod/tmp/pause.pid")
    try:
        with open(pid) as f:
            os.kill(int(f.read().strip()), 15)
    except (OSError, ValueError):
        pass


def remove(distro, pkg):
    d = DISTROS.get(distro)
    s = load()
    app = s.get(distro, {}).get("apps", {}).get(pkg)
    if not d or app is None:
        say(100, tr("설치한 앱이 아닙니다"))
        return 2
    box = d["box"]
    say(10, tr("%s 제거하는 중…") % app.get("name", pkg))
    # The container is gone (deleted by hand, `podman system reset`): there is no package left to remove, only
    # the Start-menu entries and the list. Entering it anyway made distrobox answer its own "create it now?"
    # with yes: a new container from distrobox's default image under our name, in which the removal failed,
    # so the app stayed in the list for good.
    have_box = box in _box_names()
    if have_box:
        rc, last = stream(_enter(box, *_pm_remove(d, pkg)), lambda l: None)
        if rc != 0:
            return _fail(tr("제거하지 못했습니다."), last)
    say(70, tr("시작 메뉴에서 지우는 중…"))
    icons = set()
    for fn in app.get("files", []):
        p = os.path.join(APPS, fn)
        try:
            with open(p, encoding="utf-8") as f:
                m = re.search(r"(?m)^Icon=(/.+)$", f.read())
            if m:
                icons.add(m.group(1))
            os.unlink(p)
        except OSError:
            pass
    s[distro]["apps"].pop(pkg, None)
    still = " ".join(open(os.path.join(APPS, f), encoding="utf-8", errors="replace").read() for a in s[distro]["apps"].values()
                     for f in a.get("files", []) if os.path.exists(os.path.join(APPS, f)))
    for ic in icons:
        if ic not in still and (ic.startswith(ICONS) or "/icons/distrobox/" in ic):
            try:
                os.unlink(ic)
            except OSError:
                pass
    save(s)
    if not have_box:
        if not s[distro]["apps"]:
            s.pop(distro, None)
            save(s)
    elif not s[distro]["apps"]:
        say(85, tr("남은 앱이 없어 %s 시스템을 정리하는 중…") % d["label"])
        remove_box(distro)
    else:
        stop_box(box)
    say(100, tr("제거했습니다"))
    return 0


# ---- running --------------------------------------------------------------------------------------------
def _users_of(box):
    """Exported apps of this box that are running (markers written by `delay-linuxapp run`) and terminal sessions."""
    d = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "delay-linuxapp", box)
    n = 0
    for f in glob.glob(d + "/*"):
        try:
            os.kill(int(os.path.basename(f)), 0)
            n += 1
        except (OSError, ValueError):
            pass
    rc, _ = run(["pgrep", "-f", r"^[^ ]*sh [^ ]*/distrobox(-enter)? .*" + box], 5)
    return n + (1 if rc == 0 else 0)


def stop_box(box):
    run(["podman", "stop", "-t", "1", box], 60)


def main(argv):
    if not argv:
        print("usage: delay-linuxapp install DISTRO PKG | install-file FILE | remove DISTRO PKG | list | usage | search DISTRO TEXT | stop-idle\n"
              "       DISTRO: debian ubuntu fedora")
        return 2
    c, a = argv[0], argv[1:]
    if c in ("install", "install-file", "remove") and a:
        global _JOB_LOCK
        try:
            _JOB_LOCK = _job_lock()     # kept until the process ends
        except OSError:
            _JOB_LOCK = None            # home folder full or read-only: the command itself reports it
    if c == "install" and len(a) == 2:
        return install(a[0], a[1])
    if c == "install-file" and a:
        f = a[0].lower()
        return install_file("fedora" if f.endswith(".rpm") else (a[1] if len(a) > 1 else "debian"), a[0])
    if c == "remove" and len(a) == 2:
        return remove(a[0], a[1])
    if c == "list":
        print(json.dumps(status(), ensure_ascii=False))
        return 0
    if c == "usage":
        print(json.dumps(usage(), ensure_ascii=False))
        return 0
    if c == "search" and len(a) == 2:
        print(json.dumps(search(a[0], a[1]), ensure_ascii=False))
        return 0
    if c == "stop-idle":
        boxes = _box_names()
        for d in DISTROS.values():
            if d["box"] in boxes and _users_of(d["box"]) == 0:
                stop_box(d["box"])
        return 0
    print("unknown command:", c)
    return 2
