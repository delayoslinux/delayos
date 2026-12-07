# 하는 일: 드라이버 앱의 "성능 최적화" 페이지 뒤쪽 코드예요. CPU에 맞춘 패키지, 커널, Proton의 상태를 읽고 바꿔요.
# 부르는 곳: drivers/qml/main.qml (sys.call로 불러요).
"""CPU-optimized packages, CPU-matched kernel and Proton (Drivers app › 성능 최적화).

Read-only here; changes go through `pkexec delay-sys-helper cpu-opt ...` (delay-cpu-opt) and
`delay-sys-helper install proton-delayos` (proton-cachyos-slr with the CachyOS repositories).
See docs/ko/gaming-performance.md and docs/ko/packaging.md.
"""
import glob
import json
from syskit import sh, out
from i18n import tr

LEVELS = {"v3": "x86-64-v3 (AVX2)", "v4": "x86-64-v4 (AVX-512)", "znver4": "AMD Zen 4 (znver4)", "znver5": "AMD Zen 5 (znver5)", "generic": tr("기본 x86-64")}


def _proton():
    o = out(["/usr/bin/delay-steam-compat", "--status"], 10)
    info = {}
    for l in o.splitlines():
        k, _, v = l.partition(":")
        info[k.strip()] = v.strip()
    avail = [x.strip() for x in info.get("available", "").split(",") if x.strip() and x.strip() != "-"]
    pref = info.get("preferred", "-")
    cur = info.get("steam default", "")
    return {"available": avail, "preferred": "" if pref == "-" else pref, "default": "" if cur.startswith("(") else cur}


def status():
    # 주의(성능): 이걸 바꾸면 느려져요 — 두 명령을 동시에 돌려요. 차례로 돌리면 페이지가 두 시간의 합만큼 기다려요.
    # delay-cpu-opt (shell) and delay-steam-compat (Python) run side by side, so the page
    # waits for the slowest instead of their sum.
    from concurrent.futures import ThreadPoolExecutor
    ex = ThreadPoolExecutor(max_workers=2)
    proton = ex.submit(_proton)
    rc, o = sh(["/usr/local/bin/delay-cpu-opt", "status", "--json"], 15)
    try:
        s = json.loads(o)
    except Exception:
        s = {"cpu": "", "level": "generic", "enabled": "", "pending": False, "kernel": "", "running": "",
             "localKernel": False, "signedBoot": False, "source": "", "baseRepo": False}
    s["levelName"] = LEVELS.get(s.get("level", ""), s.get("level", ""))
    s["enabledName"] = LEVELS.get(s.get("enabled", ""), "")
    s["supported"] = s.get("level") in ("v3", "v4", "znver4", "znver5")
    # the Proton package the enabled repositories offer: DelayOS's own build from [delayos] when it is
    # published there, Proton-CachyOS with the CachyOS repositories, otherwise none (ProtonUp-Qt).
    # proton-delayos is an x86-64-v3 build: never offered on an older CPU ("illegal instruction")
    if s.get("baseRepo") and s["supported"] and sh(["pacman", "-Si", "proton-delayos"], 10)[0] == 0:
        s["protonPkg"] = "proton-delayos"
    elif s.get("enabled") and s.get("source") == "cachyos":
        s["protonPkg"] = "proton-cachyos-slr"
    else:
        s["protonPkg"] = ""
    s["proton"] = proton.result()
    ex.shutdown(wait=False)
    x3d = ""
    for p in sorted(glob.glob("/sys/bus/platform/drivers/amd_x3d_vcache/*/amd_x3d_mode"))[:1]:   # was ls | head | cat
        try:
            with open(p) as f:
                x3d = f.read().strip()
        except OSError:
            pass
    s["x3dMode"] = x3d          # "" = no dual-CCD X3D CPU (or the BIOS does not expose it)
    return s
