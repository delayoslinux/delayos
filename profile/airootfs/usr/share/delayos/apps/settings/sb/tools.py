# 하는 일: 도구 페이지의 상태(서비스, DNS, 패키지 캐시, 필요 없는 패키지 등)를 읽어요.
#   바꾸는 일은 페이지(QML)가 pkexec delay-sys-helper로 직접 해요.
# 부르는 곳: settings/qml/pages/Tools.qml이 win.call("sb.tools.…")로 불러요.
"""도구 (설정 › 시스템 › 도구): service options, DNS server, package repair tools, app shortcuts.

Everything shown here is readable without privileges, so status() needs no pkexec: one call from the
page, run in the bridge's thread pool, with its few helper programs (systemctl twice, pacman) side by
side. Every change is `pkexec delay-sys-helper tools-... / install / clean-cache`, spawned from QML so
its output can be shown."""
import os

from syskit import sh, have, parallel, pacman_names

# toggle id -> system unit (psd is a user unit and handled apart)
UNITS = {"oomd": "systemd-oomd.service",
         "bluetooth": "bluetooth.service", "ananicy": "ananicy-cpp.service"}
DNS_FILE = "/etc/systemd/resolved.conf.d/50-delayos-dns.conf"
DNS = {"1.1.1.1": "cloudflare", "8.8.8.8": "google", "9.9.9.9": "quad9", "94.140.14.14": "adguard"}
ENV = {"LC_ALL": "C"}


# 주의(성능): 이걸 바꾸면 느려져요 — 여러 서비스를 systemctl 한 번으로 물어봐요. 서비스마다 따로 띄우지 않아요.
def _show(scope, units):
    """systemctl [--user] show -p ... for several units in one process -> {Id: {prop: value}}"""
    rc, o = sh(["systemctl"] + scope + ["show", "-p", "Id,LoadState,UnitFileState,ActiveState", "--"] + units, 10, ENV)
    res, cur = {}, {}
    for line in (o + "\n").splitlines():
        if not line.strip():
            if cur.get("Id"):
                res[cur["Id"]] = cur
            cur = {}
            continue
        k, _, v = line.partition("=")
        cur[k] = v
    return res


def _unit(d):
    if not d or d.get("LoadState") != "loaded":
        return {"installed": False, "enabled": False, "active": False}
    return {"installed": True, "enabled": d.get("UnitFileState") in ("enabled", "enabled-runtime", "static", "alias"),
            "active": d.get("ActiveState") in ("active", "activating", "reloading")}


def _read1(path):
    """first line of a small file, "" when it is missing or unreadable"""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.readline().strip()
    except OSError:
        return ""


def _mitig_next():
    """CPU security protections at the next start: False only when /etc/default/grub has mitigations=off"""
    try:
        with open("/etc/default/grub", encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("GRUB_CMDLINE_LINUX_DEFAULT="):
                    return "mitigations=off" not in line.replace('"', " ").replace("'", " ").split()
    except OSError:
        pass
    return True


def _dns():
    try:
        with open(DNS_FILE, encoding="utf-8") as f:
            for line in f:
                if line.startswith("DNS="):
                    first = line[4:].split()[0].split("#")[0] if line[4:].split() else ""
                    return DNS.get(first, "custom")
    except OSError:
        pass
    return "auto"


# /proc의 프로세스 이름을 훑어서 pacman이 돌고 있는지 봐요 (이 앱이 띄운 읽기 전용 pacman은 빼요).
def _pacman_running():
    """a pacman process is running. (Daemons like packagekitd idle for long and only hold the lock during a
    transaction: the helper checks who has the lock file open, which a user cannot see.)"""
    me = os.getpid()
    try:
        for p in os.listdir("/proc"):
            if p.isdigit():
                try:
                    with open("/proc/%s/stat" % p) as f:
                        st = f.read()
                    # "pid (comm) state ppid ...": not the read-only pacman queries details() runs from here
                    if st[st.find("(") + 1:st.rfind(")")] == "pacman" and int(st[st.rfind(")") + 2:].split()[1]) != me:
                        return True
                except (OSError, ValueError, IndexError):
                    pass
    except OSError:
        pass
    return False


def _cache_bytes():
    n = 0
    try:
        for e in os.scandir("/var/cache/pacman/pkg"):
            if ".pkg.tar" in e.name and e.is_file(follow_symlinks=False):
                n += e.stat(follow_symlinks=False).st_size
    except OSError:
        pass
    return n


def _sysfiles():
    """result of the last 시스템 파일 검사 (delay-sysfiles writes it world-readable): {} when never run"""
    try:
        with open("/run/delay-sysfiles/last", encoding="utf-8") as f:
            kv = dict(l.strip().split("=", 1) for l in f if "=" in l)
        if kv.get("root") != "/":
            return {}
        return {"checked": int(kv.get("checked", 0)), "damaged": int(kv.get("damaged", 0)), "files": int(kv.get("files", 0)),
                "db": int(kv.get("db", 0)), "keyring": kv.get("keyring", "ok"), "result": kv.get("result", "")}
    except (OSError, ValueError):
        return {}


def _human(n):
    n = float(n)
    for u in ("B", "KB", "MB", "GB"):
        if n < 1024 or u == "GB":
            return ("%.0f %s" if u in ("B", "KB") or n >= 100 else "%.1f %s") % (n, u)
        n /= 1024


def _orphans():
    rc, o = sh(["pacman", "-Qdt"], 20, ENV)
    return [{"name": l.split()[0], "version": (l.split() + [""])[1]} for l in o.splitlines() if l.strip()]




# 주의(성능): 이걸 바꾸면 느려져요 — 여기는 빨라야 해요(약 8ms). pacman을 띄우는 느린 일은 details()에 둬요.
def status():
    """What the page shows at once (about 8 ms: two systemctl processes side by side, the rest is file
    reads). The slow answer, the orphans (pacman reads its
    databases: 90 ms), comes from details(), which the page asks for at the same time."""
    names = pacman_names()
    psd_pkg = "profile-sync-daemon" in names
    sysu, useru = parallel(
        lambda: _show([], list(UNITS.values())),
        lambda: _show(["--user"], ["psd.service"]) if psd_pkg else {})
    opts = {k: _unit(sysu.get(u)) for k, u in UNITS.items()}
    opts["psd"] = _unit(useru.get("psd.service")) if psd_pkg else {"installed": False, "enabled": False, "active": False}
    for k in opts:
        opts[k]["available"] = opts[k]["installed"] or k == "psd"   # psd: [extra]
    run = os.environ.get("XDG_RUNTIME_DIR") or "/tmp"
    cache = _cache_bytes()
    rings = sorted(f[:-4] for f in os.listdir("/usr/share/pacman/keyrings") if f.endswith(".gpg")) \
        if os.path.isdir("/usr/share/pacman/keyrings") else []
    mirror = "cachyos-rate-mirrors" if have("cachyos-rate-mirrors") and "cachyos-mirrorlist" in names \
        else "rate-mirrors" if have("rate-mirrors") else "reflector" if have("reflector") else ""
    return {
        "ok": True,
        "opts": opts,
        "dns": _dns(),
        "lock": os.path.exists("/var/lib/pacman/db.lck"),
        "pacmanRunning": _pacman_running(),
        "keyrings": rings,
        "mirrorTool": mirror,
        "cache": _human(cache), "cacheBytes": cache,
        "packages": len(names),
        "sysfiles": _sysfiles(),
        "gaming": os.path.exists(os.path.join(run, "delay-gaming")),
        "gamingCli": os.access("/usr/local/bin/delay-gamemode", os.X_OK),
        # Steam 게임 자동 최적화 (delay-steam-launch): on while its marker file is there
        "steamAuto": os.path.exists(os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state"),
                                                 "delayos", "steam-launch.on")),
        "steamAutoCli": os.access("/usr/bin/delay-steam-launch", os.X_OK),
        "store": have("delay-store"),
        # CPU scheduler (round 17): BORE unless sched-ext was chosen (/var/lib/delay/scx-on)
        "sched": _read1("/var/lib/delay/scx-on") or "bore",
        "schedExt": os.path.isdir("/sys/kernel/sched_ext") and os.path.exists("/usr/lib/systemd/system/scx_loader.service"),
        # CPU security protections: "off" only when the user turned them off (next start)
        "mitigNext": _mitig_next(),
        "mitigRunning": "mitigations=off" not in _read1("/proc/cmdline").split(),
        # not in the live session: its /etc/default/grub is the ISO's RAM overlay (the helper refuses there too)
        "mitigCan": os.path.exists("/etc/default/grub") and not os.path.exists("/run/archiso"),
    }


def details():
    """the slow part of the page state: the orphans"""
    return {"orphans": _orphans()}


def orphans():
    return {"orphans": _orphans()}


def reinstall_preview():
    """what "모든 패키지 다시 설치" would do, without doing it: the repository packages and their download size
    (pacman -Sp: the sync databases only, nothing is locked, downloaded or installed)"""
    # the same selection as the helper: packages at the version their (first) repository has
    rc, o = sh(["pacman", "-Sl"], 30, ENV)
    seen, pk = set(), []
    for l in o.splitlines():
        f = l.split()
        if len(f) >= 3 and f[1] not in seen:
            seen.add(f[1])
            if len(f) == 4 and f[3] == "[installed]":
                pk.append(f[1])
    if not pk:
        return {"count": 0, "size": "", "foreign": 0}
    rc, o = sh(["pacman", "-Sp", "--print-format", "%s", "--"] + pk, 60, ENV)
    total = sum(int(x) for x in o.split() if x.isdigit())
    return {"count": len(pk), "size": _human(total) if rc == 0 else "", "foreign": max(0, len(pacman_names()) - len(pk))}
