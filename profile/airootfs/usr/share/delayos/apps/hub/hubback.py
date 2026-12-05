"""Delay Hub (org.delayos.Hub) backend: 홈 page data. Called from QML through sys.call("hubback.<fn>", ...).

Everything here is read as the logged-in user from /proc and /sys (the sensor and hardware code of the
작업 관리자 is reused: apps/taskmanager/sensors.py and hwinfo.py). Nothing polls by itself: the page asks
for live() every 2 s while it is shown in a visible window, and stops asking when it is hidden
(live_stop() also ends the nvidia-smi reader). Changes go through the existing DelayOS tools:
delay-perfmode (power mode), delay-gamemode (게임 모드) and, with a password prompt, delay-sys-helper
(clean-cache, snapshot-create) — the QML starts those with sys.spawn so it sees their progress.

DELAY_HUB_FAKE=1 answers with fixed sample data (UI work on a PC that is not DelayOS)."""
import json
import os
import shutil
import subprocess
import sys
import threading
import time

sys.path.insert(0, "/usr/share/delayos/apps/taskmanager")
FAKE = os.environ.get("DELAY_HUB_FAKE") == "1"

try:
    from i18n import tr            # apps/common (on sys.path through syskit)
except Exception:                  # noqa
    def tr(s):
        return s


def _r(path, n=4096):
    try:
        with open(path, "rb") as f:
            return f.read(n).decode("utf-8", "replace").strip()
    except (OSError, ValueError):
        return ""


def _int(path, default=None):
    try:
        return int(_r(path, 64))
    except ValueError:
        return default


def _run(argv, timeout=5):
    try:
        p = subprocess.run(argv, capture_output=True, text=True, timeout=timeout, env=dict(os.environ, LC_ALL="C"))
        return p.returncode, p.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return 127, ""


# ---------------------------------------------------------------- static overview (once per window)
def _mem_total():
    try:
        with open("/proc/meminfo") as f:
            for line in f:
                if line.startswith("MemTotal:"):
                    return int(line.split()[1]) * 1024
    except (OSError, ValueError):
        pass
    return 0


def _short_cpu(model):
    """'AMD Ryzen 9 9950X3D 16-Core Processor' -> 'Ryzen 9 9950X3D'; 'Intel(R) Core(TM) i7-13700K' -> 'Core i7-13700K'."""
    m = model.replace("(R)", "").replace("(TM)", "").replace("(tm)", "").split("@")[0]
    drop = {"AMD", "Intel", "Processor", "CPU", "with", "w/", "Radeon", "Graphics", "Eight-Core", "Six-Core", "Quad-Core"}
    words = []
    for w in m.split():
        if w in drop or (w.endswith("-Core") and w[:-5].isdigit()):
            if w in ("with", "w/"):
                break                       # "... with Radeon Graphics": the rest is the iGPU
            continue
        words.append(w)
    return " ".join(words) or model.strip()


def _short_gpu(name):
    n = name
    for junk in ("NVIDIA Corporation ", "Advanced Micro Devices, Inc. ", "[AMD/ATI] ", "Intel Corporation "):
        n = n.replace(junk, "")
    if "[" in n and "]" in n:           # "AD103 [GeForce RTX 4080]" -> "GeForce RTX 4080"
        n = n[n.index("[") + 1:n.rindex("]")]
    return n.split("/")[0].strip()


def overview():
    if FAKE:
        return {"cpu": "Ryzen 9 9950X3D", "cores": 16, "threads": 32, "gpus": [{"name": "GeForce RTX 5080", "driver": "nvidia", "version": "580.95"}],
                "ram": 34359738368, "ramText": "32 GB DDR5", "ramSpeed": 6000, "board": "ASUS ROG STRIX X870E-E", "bios": "2.40",
                "kernel": "7.3.7-delayos", "edition": "full", "host": "delay-pc", "vm": False, "disk": {"model": "Samsung 990 PRO 2TB", "kind": "SSD(NVMe)", "cap": 2000398934016}}
    import hwinfo
    c = hwinfo.cpu_static()
    threads = os.cpu_count() or 1
    gl = []
    for g in hwinfo.gpus():
        if g["driver"] in ("simpledrm", "efifb", "vkms"):
            continue
        gl.append({"name": _short_gpu(g["name"]), "driver": g["driver"], "version": g["version"], "addr": g["addr"]})
    total = _mem_total()
    m = hwinfo.mem_static(total)
    installed = m.get("installed") or total
    speed = 0
    for k, v in m.get("info", []):
        if v.endswith("MT/s"):
            try:
                speed = int(v.split()[0])
            except ValueError:
                pass
    mtype = next((v for k, v in m.get("info", []) if v.startswith("DDR") or v.startswith("LPDDR")), "")
    gb = installed / 1073741824
    ram_text = ("%d GB" % round(gb) if gb >= 3.5 else "%.1f GB" % gb) + (" " + mtype if mtype else "")
    board = " ".join(x for x in (_r("/sys/class/dmi/id/board_vendor"), _r("/sys/class/dmi/id/board_name")) if x and x != "Default string")
    root_disk = {}
    for name, (mnts, _sz, has_root, _swap, _devs) in hwinfo.disk_mounts().items():
        if has_root:
            root_disk = hwinfo.disk_static(name)
            break
    flags = _r("/proc/cpuinfo", 1 << 16)
    return {"cpu": _short_cpu(c["model"]), "cores": c["cores"], "threads": threads, "gpus": gl,
            "ram": installed, "ramText": ram_text, "ramSpeed": speed, "board": board, "bios": _r("/sys/class/dmi/id/bios_version"),
            "kernel": os.uname().release, "edition": _r("/var/lib/delay/edition") or "full", "host": os.uname().nodename,
            "vm": " hypervisor" in flags, "disk": root_disk}


# ---------------------------------------------------------------- live values (every 2 s while 홈 is shown)
_lock = threading.Lock()
_sens = None
_prev_stat = None
_prev_io = None


def _cpu_times():
    out = {}
    try:
        with open("/proc/stat") as f:
            for line in f:
                if not line.startswith("cpu"):
                    break
                p = line.split()
                v = [int(x) for x in p[1:9]]
                idle = v[3] + v[4]
                out[p[0]] = (sum(v), idle)
    except (OSError, ValueError):
        pass
    return out


def _usage(prev, cur):
    res = {}
    for k, (tot, idle) in cur.items():
        if prev and k in prev:
            dt, di = tot - prev[k][0], idle - prev[k][1]
            res[k] = max(0.0, min(100.0, 100.0 * (dt - di) / dt)) if dt > 0 else 0.0
    return res


def _meminfo():
    d = {}
    try:
        with open("/proc/meminfo") as f:
            for line in f:
                k, v = line.split(":", 1)
                d[k] = int(v.split()[0]) * 1024
    except (OSError, ValueError):
        pass
    return d


def _disk_io(name):
    try:
        f = _r("/sys/block/%s/stat" % name).split()
        return int(f[2]) * 512, int(f[6]) * 512           # sectors read / written
    except (IndexError, ValueError):
        return None


_fake_t0 = time.monotonic()


def _fake_live():
    import math
    import random
    t = time.monotonic() - _fake_t0
    cores = [{"mhz": round(4600 + 500 * random.random() if i < 8 else 3400 + 2000 * random.random()), "use": round((2 + 10 * random.random()) if i < 8 else 5 * random.random(), 1)} for i in range(32)]
    return {"cpu": {"temp": round(50 + 3 * math.sin(t / 7) + random.random()), "power": round(40 + 8 * random.random(), 1), "use": round(5 + 3 * random.random(), 1),
                    "mhz": 4720, "maxMhz": 5700, "cores": cores},
            "gpus": [{"name": "GeForce RTX 5080", "temp": 41 + round(random.random() * 2), "hotspot": 50, "memtemp": 46, "busy": round(4 + 6 * random.random()), "power": round(32 + 6 * random.random(), 1),
                      "fanpct": 31, "fan": 1040, "sclk": 2610, "mclk": 15000, "vram": [2254857830, 17171480576], "version": "580.95"}],
            "mem": {"total": 33554432000, "used": 15.2 * 1073741824, "avail": 16.0 * 1073741824, "swapUsed": 0, "zram": [0, 0], "zramSize": 8589934592},
            "disks": [{"name": "nvme0n1", "model": "Samsung 990 PRO 2TB", "kind": "SSD(NVMe)", "temp": 38, "used": 612e9, "size": 2000e9, "read": round(30 * random.random()), "write": round(10 * random.random())}],
            "fans": [{"label": "CPU_FAN", "rpm": 1150}, {"label": "PUMP", "rpm": 2400}, {"label": "CHA_FAN1", "rpm": 980}, {"label": "CHA_FAN2", "rpm": 1010}],
            "board": [{"label": "VRM", "temp": 44}, {"label": "Chipset", "temp": 48}], "batteries": [], "uptime": 3600 * 3 + 120}


def live():
    """One sample: CPU (temperature, power, use, clocks per core), GPUs, memory, disks, fans, board temperatures."""
    if FAKE:
        return _fake_live()
    global _sens, _prev_stat, _prev_io
    import hwinfo
    from sensors import Sensors
    with _lock:
        if _sens is None:
            _sens = Sensors()
        s = _sens.read()
        cur = _cpu_times()
        use = _usage(_prev_stat, cur)
        _prev_stat = cur
        now = time.monotonic()
        io_prev, _prev_io = _prev_io, (now, {})
    freqs = s["cpu"]["freqs"]
    ncpu = os.cpu_count() or 1
    cores = []
    fmap = dict(freqs)
    for i in range(ncpu):
        k = "cpu%d" % i
        cores.append({"mhz": round(fmap.get(k, 0)), "use": round(use.get(k, 0.0), 1)})
    mhz = [m for _c, m in freqs]
    cpu = {"temp": s["cpu"]["temp"], "power": round(s["cpu"]["power"], 1) if s["cpu"]["power"] is not None else None,
           "use": round(use.get("cpu", 0.0), 1), "mhz": round(sum(mhz) / len(mhz)) if mhz else 0, "maxMhz": round(max(mhz)) if mhz else 0,
           "cores": cores}
    # GPUs: sysfs (amdgpu, Intel) + nvidia-smi for NVIDIA (one streaming reader, started here, ended by live_stop)
    gl = []
    for g in hwinfo.gpus():
        if g["driver"] in ("simpledrm", "efifb", "vkms"):
            continue
        d = {"name": _short_gpu(g["name"]), "driver": g["driver"], "version": g["version"]}
        x = s["gpus"].get(g["addr"], {})
        for k in ("temp", "hotspot", "memtemp", "fan", "fanpct", "power", "busy", "sclk", "mclk"):
            if x.get(k) is not None:
                d[k] = x[k]
        if x.get("vram"):
            d["vram"] = list(x["vram"])
        if g["driver"] == "nvidia":
            hwinfo.nvsmi.start()
            n = hwinfo.nvsmi.get(g["addr"])
            if n:
                for k in ("temp", "busy", "power", "fanpct", "sclk", "mclk", "version"):
                    if n.get(k) is not None:
                        d[k] = n[k]
                d["vram"] = list(n["vram"])
        gl.append(d)
    mi = _meminfo()
    zo, zc = hwinfo.zram()
    zsize = sum(_int("/sys/block/%s/disksize" % z, 0) or 0 for z in os.listdir("/sys/block") if z.startswith("zram")) if os.path.isdir("/sys/block") else 0
    mem = {"total": mi.get("MemTotal", 0), "avail": mi.get("MemAvailable", 0), "used": mi.get("MemTotal", 0) - mi.get("MemAvailable", 0),
           "swapUsed": mi.get("SwapTotal", 0) - mi.get("SwapFree", 0), "zram": [zo, zc], "zramSize": zsize}
    disks = []
    for name, (mnts, size, has_root, _swap, _devs) in hwinfo.disk_mounts().items():
        st = hwinfo.disk_static(name)
        used = 0
        for m in mnts:
            try:
                v = os.statvfs(m)
                used += (v.f_blocks - v.f_bfree) * v.f_frsize
            except OSError:
                pass
        dd = {"name": name, "model": st["model"], "kind": st["kind"], "temp": s["disks"].get(name), "used": used, "size": st["cap"] or size, "root": has_root}
        io = _disk_io(name)
        if io:
            _prev_io[1][name] = io
            if io_prev and name in io_prev[1] and now > io_prev[0]:
                dt = now - io_prev[0]
                dd["read"] = round((io[0] - io_prev[1][name][0]) / dt / 1e6, 1)
                dd["write"] = round((io[1] - io_prev[1][name][1]) / dt / 1e6, 1)
        disks.append(dd)
    disks.sort(key=lambda d: (not d["root"], d["name"]))
    fans, board = [], []
    for chip in s["chips"]:
        if chip["name"] in ("amdgpu", "nvme", "drivetemp", "k10temp", "coretemp", "zenpower", "acpitz", "nouveau", "i915", "xe"):
            continue
        for x in chip["sensors"]:
            if x["kind"] == "fan" and x["value"] > 0:
                fans.append({"label": x["label"], "rpm": round(x["value"])})
            elif x["kind"] == "temp" and len(board) < 6:
                board.append({"label": x["label"], "temp": round(x["value"])})
    try:
        uptime = int(float(_r("/proc/uptime").split()[0]))
    except (ValueError, IndexError):
        uptime = 0
    return {"cpu": cpu, "gpus": gl, "mem": mem, "disks": disks, "fans": fans, "board": board, "batteries": s["batteries"], "uptime": uptime}


def live_stop():
    """홈 hidden / window minimised: the nvidia-smi reader ends (it is the one process the page keeps)."""
    if FAKE:
        return True
    try:
        import hwinfo
        hwinfo.nvsmi.stop()
    except Exception:            # noqa
        pass
    return True


# ---------------------------------------------------------------- status (kernel, scheduler, power, game mode, snapshots)
def status():
    if FAKE:
        return {"kernel": "7.3.7-delayos", "scheduler": "BORE", "schedNote": "", "perfmode": "balanced", "gamemode": False,
                "snapshots": {"on": True, "count": 6, "last": time.time() - 3600 * 5, "lastDesc": "pacman 전"}, "governor": "powersave", "epp": "balance_performance"}
    sched = "CFS"
    note = ""
    st = _r("/sys/kernel/sched_ext/state")
    if st == "enabled":
        ops = _r("/sys/kernel/sched_ext/root/ops") or "sched-ext"
        sched, note = ops.replace("_", " "), tr("실험용 스케줄러")
    elif os.path.exists("/proc/sys/kernel/sched_bore"):
        sched = "BORE"
    elif "eevdf" in _r("/proc/version").lower() or os.uname().release >= "6.6":
        sched = "EEVDF"
    rc, pm = _run(["delay-perfmode", "get"], 3)
    rc2, gm = _run(["delay-gamemode", "status"], 3)
    snaps = _snapshots()
    return {"kernel": os.uname().release, "scheduler": sched, "schedNote": note, "perfmode": pm.split()[0] if rc == 0 and pm else "",
            "gamemode": rc2 == 0 and gm.split()[0].lower() in ("on", "켜짐", "active", "1"),
            "snapshots": snaps, "governor": _r("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"),
            "epp": _r("/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference")}


def _snapshots():
    """Snapshots are snapper's (config root, /.snapshots/<N>/info.xml, readable by users): count, newest."""
    base = "/.snapshots"
    out = {"on": os.path.isdir(base), "count": 0, "last": 0, "lastDesc": ""}
    try:
        nums = [n for n in os.listdir(base) if n.isdigit()]
    except OSError:
        return out
    best = (0, "")
    for n in nums:
        x = _r("%s/%s/info.xml" % (base, n), 4096)
        if not x:
            continue
        out["count"] += 1
        try:
            d = x.split("<date>")[1].split("</date>")[0]                  # "2026-12-05 03:12:44" (UTC)
            ts = time.mktime(time.strptime(d, "%Y-%m-%d %H:%M:%S")) - time.timezone
        except (IndexError, ValueError):
            continue
        if ts > best[0]:
            desc = x.split("<description>")[1].split("</description>")[0] if "<description>" in x else ""
            best = (ts, desc)
    out["last"], out["lastDesc"] = best
    return out


def set_perfmode(mode):
    if mode not in ("performance", "balanced", "saver"):
        return {"ok": False}
    if FAKE:
        return {"ok": True}
    rc, _o = _run(["delay-perfmode", "set", mode], 30)
    return {"ok": rc == 0}


def set_gamemode(on):
    if FAKE:
        return {"ok": True}
    rc, _o = _run(["delay-gamemode", "on" if on else "off"], 30)
    return {"ok": rc == 0}


# ---------------------------------------------------------------- 오늘의 점검: real checks, each with a plain-language result
def _display_modes():
    """[(name, current Hz, highest Hz of the current resolution)] from kscreen-doctor (Plasma)."""
    rc, out = _run(["kscreen-doctor", "-j"], 4)
    res = []
    if rc != 0 or not out:
        return res
    try:
        j = json.loads(out[out.index("{"):])
    except ValueError:
        return res
    for o in j.get("outputs", []):
        if not o.get("enabled") or not o.get("connected"):
            continue
        modes = {m["id"]: m for m in o.get("modes", [])}
        cur = modes.get(o.get("currentModeId"))
        if not cur:
            continue
        w, h = cur["size"]["width"], cur["size"]["height"]
        best = max((m["refreshRate"] for m in modes.values() if m["size"]["width"] == w and m["size"]["height"] == h), default=cur["refreshRate"])
        res.append((o.get("name", ""), round(cur["refreshRate"]), round(best), "%dx%d" % (w, h)))
    return res


def checks():
    """[{id, title, ok, warn, detail, fix?}] — ok: fine, warn: worth a look, neither: just information."""
    if FAKE:
        return {"items": [
            {"id": "temp", "title": tr("CPU 온도"), "ok": True, "detail": "52 °C"}, {"id": "throttle", "title": tr("스로틀링"), "ok": True, "detail": tr("없음")},
            {"id": "memspeed", "title": tr("메모리 속도"), "ok": True, "detail": "6000 MT/s (EXPO)"}, {"id": "refresh", "title": tr("주사율"), "ok": True, "detail": "240 Hz"},
            {"id": "gpudrv", "title": tr("그래픽 드라이버"), "ok": True, "detail": "NVIDIA 580.95"}, {"id": "power", "title": tr("전원 모드"), "ok": True, "detail": tr("균형")},
            {"id": "pcie", "title": tr("그래픽카드 연결"), "ok": True, "detail": "PCIe x16"}, {"id": "zram", "title": tr("압축 메모리"), "ok": True, "detail": "zram 8 GB"},
            {"id": "disk", "title": tr("디스크 여유"), "ok": True, "detail": "1.4 TB"}, {"id": "mem", "title": tr("메모리 여유"), "ok": True, "detail": "16 GB"},
            {"id": "units", "title": tr("시스템 서비스"), "ok": True, "detail": tr("모두 정상")}, {"id": "snap", "title": tr("복원 지점"), "ok": False, "warn": True, "detail": tr("9일 전"), "fix": "snapshot"}],
            "at": time.time()}
    items = []
    import hwinfo
    from sensors import Sensors
    s = Sensors().read()
    t = s["cpu"]["temp"]
    if t is not None:
        items.append({"id": "temp", "title": tr("CPU 온도"), "ok": t < 85, "warn": t >= 85, "detail": "%d °C" % round(t)})
    # thermal throttling events since boot (Intel exposes counters; AMD has none: left out there)
    thr = 0
    have_thr = False
    base = "/sys/devices/system/cpu"
    try:
        for c in os.listdir(base):
            p = "%s/%s/thermal_throttle/core_throttle_count" % (base, c)
            v = _int(p)
            if v is not None:
                have_thr = True
                thr += v
    except OSError:
        pass
    if have_thr:
        items.append({"id": "throttle", "title": tr("스로틀링"), "ok": thr == 0, "warn": thr > 0,
                      "detail": tr("없음") if thr == 0 else tr("부팅 후 %d번 (열 때문에 속도를 낮췄어요)") % thr})
    # RAM speed (SMBIOS, /run/delay/dmi.json from delay-dmiinfo): DDR4 at 2400 MT/s or less / DDR5 at 4800 or less is
    # the JEDEC default, which usually means XMP/EXPO is off in the BIOS (a hint, not an error: some kits are JEDEC)
    dm = hwinfo._dmi().get("mem", {})
    sp, mt = dm.get("speed") or 0, dm.get("type") or ""
    if sp:
        slow = (mt == "DDR4" and sp <= 2400) or (mt == "DDR5" and sp <= 4800)
        items.append({"id": "memspeed", "title": tr("메모리 속도"), "ok": not slow, "warn": slow,
                      "detail": ("%d MT/s %s" % (sp, mt)).strip() + (tr(" · 기본 속도예요. BIOS에서 XMP/EXPO를 켜면 더 빨라질 수 있어요") if slow else "")})
    for name, cur, best, res in _display_modes():
        ok = cur >= best - 1
        items.append({"id": "refresh:" + name, "title": tr("주사율") + (" · " + name if len(name) < 12 else ""), "ok": ok, "warn": not ok,
                      "detail": "%d Hz" % cur + ("" if ok else tr(" (이 화면은 %d Hz까지 돼요)") % best), "fix": None if ok else "display"})
    for g in hwinfo.gpus():
        drv = g["driver"]
        if drv in ("simpledrm", "efifb", "vkms", "virtio_gpu", "vmwgfx", "qxl", "bochs-drm"):
            continue
        vendor = _r(g["dev"] + "/vendor")
        if vendor == "0x10de":
            ok = drv == "nvidia"
            items.append({"id": "gpudrv", "title": tr("그래픽 드라이버"), "ok": ok, "warn": not ok,
                          "detail": ("NVIDIA " + g["version"]) if ok else tr("NVIDIA 드라이버가 아니에요 (%s)") % (drv or "-"), "fix": None if ok else "drivers"})
        elif vendor in ("0x1002", "0x8086"):
            items.append({"id": "gpudrv:" + g["addr"], "title": tr("그래픽 드라이버"), "ok": drv in ("amdgpu", "i915", "xe"), "detail": drv})
        # PCIe link width of a dedicated card (speed drops at idle on purpose; the width must not)
        cw, mw = _r(g["dev"] + "/current_link_width"), _r(g["dev"] + "/max_link_width")
        if cw.isdigit() and mw.isdigit() and int(mw) >= 8:
            ok = int(cw) >= int(mw)
            items.append({"id": "pcie:" + g["addr"], "title": tr("그래픽카드 연결"), "ok": ok, "warn": not ok,
                          "detail": "PCIe x%s" % cw + ("" if ok else tr(" (x%s 슬롯인데 x%s로 연결돼 있어요)") % (mw, cw))})
    rc, pm = _run(["delay-perfmode", "get"], 3)
    if rc == 0 and pm:
        items.append({"id": "power", "title": tr("전원 모드"), "ok": True,
                      "detail": {"performance": tr("최고 성능"), "balanced": tr("균형"), "saver": tr("절전")}.get(pm.split()[0], pm)})
    zs = sum(_int("/sys/block/%s/disksize" % z, 0) or 0 for z in os.listdir("/sys/block") if z.startswith("zram")) if os.path.isdir("/sys/block") else 0
    items.append({"id": "zram", "title": tr("압축 메모리"), "ok": zs > 0, "warn": zs == 0, "detail": ("zram %s" % hwinfo.size_text(zs)) if zs else tr("꺼져 있어요")})
    try:
        v = os.statvfs("/")
        free = v.f_bavail * v.f_frsize
        tot = v.f_blocks * v.f_frsize
        ok = free > max(10 * 1073741824, tot * 0.08)
        items.append({"id": "disk", "title": tr("디스크 여유"), "ok": ok, "warn": not ok, "detail": hwinfo.size_text(free), "fix": None if ok else "clean"})
    except OSError:
        pass
    mi = _meminfo()
    if mi.get("MemTotal"):
        av = mi.get("MemAvailable", 0)
        ok = av > mi["MemTotal"] * 0.1
        items.append({"id": "mem", "title": tr("메모리 여유"), "ok": ok, "warn": not ok, "detail": hwinfo.size_text(av)})
    rc, out = _run(["systemctl", "--failed", "--no-legend", "--plain"], 4)
    failed = [l.split()[0] for l in out.splitlines() if l.strip()] if rc == 0 else []
    rcu, outu = _run(["systemctl", "--user", "--failed", "--no-legend", "--plain"], 4)
    failed += [l.split()[0] for l in outu.splitlines() if l.strip()] if rcu == 0 else []
    items.append({"id": "units", "title": tr("시스템 서비스"), "ok": not failed, "warn": bool(failed),
                  "detail": tr("모두 정상") if not failed else tr("멈춘 서비스 %d개: %s") % (len(failed), ", ".join(failed[:3]))})
    sn = _snapshots()
    if sn["on"]:
        age = time.time() - sn["last"] if sn["last"] else None
        ok = age is not None and age < 8 * 86400
        items.append({"id": "snap", "title": tr("복원 지점"), "ok": ok, "warn": not ok,
                      "detail": _ago(sn["last"]) if sn["last"] else tr("아직 없어요"), "fix": None if ok else "snapshot"})
    return {"items": items, "at": time.time()}


def _ago(ts):
    d = time.time() - ts
    if d < 90:
        return tr("방금")
    if d < 3600:
        return tr("%d분 전") % (d // 60)
    if d < 86400:
        return tr("%d시간 전") % (d // 3600)
    return tr("%d일 전") % (d // 86400)


# ---------------------------------------------------------------- 정리하기
def _du(path, limit=200000):
    """Bytes under path (no symlinks followed; stops after `limit` files so a huge cache cannot stall the call)."""
    total, n = 0, 0
    for root, dirs, files in os.walk(path, onerror=lambda e: None):
        for f in files:
            try:
                total += os.lstat(os.path.join(root, f)).st_size
            except OSError:
                pass
            n += 1
            if n >= limit:
                return total
    return total


# caches that are safe to empty: they are rebuilt when needed and hold nothing of the user's
_USER_CACHES = ("thumbnails", "pip", "yay", "paru", "go-build", "electron", "electron-builder", "node-gyp", "npm/_cacache",
                "mozilla/firefox", "google-chrome", "chromium", "BraveSoftware", "microsoft-edge", "vivaldi", "opera")


def clean_scan():
    if FAKE:
        return {"user": 1.9e9, "pkg": 1.3e9, "trash": 0.2e9, "total": 3.2e9}
    home = os.path.expanduser("~/.cache")
    user = sum(_du(os.path.join(home, c)) for c in _USER_CACHES if os.path.isdir(os.path.join(home, c)))
    pkg = 0
    # what paccache -rk1 -ruk0 would free is not known without it running; the old versions of each package are
    # counted: every file in the cache whose package has a newer file there
    try:
        names = {}
        for f in os.listdir("/var/cache/pacman/pkg"):
            if not f.endswith(".pkg.tar.zst") and not f.endswith(".pkg.tar.xz"):
                continue
            base = f.rsplit("-", 3)[0]
            sz = os.path.getsize(os.path.join("/var/cache/pacman/pkg", f))
            names.setdefault(base, []).append(sz)
        pkg = sum(sum(sorted(v)[:-1]) for v in names.values())
    except OSError:
        pass
    trash = _du(os.path.expanduser("~/.local/share/Trash/files"))
    return {"user": user, "pkg": pkg, "trash": trash, "total": user + pkg}


def clean_user():
    """Empties the caches in _USER_CACHES (the trash is the user's: left alone). Returns the bytes freed."""
    if FAKE:
        time.sleep(1.2)
        return {"freed": 1.9e9}
    home = os.path.expanduser("~/.cache")
    freed = 0
    for c in _USER_CACHES:
        p = os.path.join(home, c)
        if not os.path.isdir(p) or os.path.islink(p):
            continue
        freed += _du(p)
        for e in os.listdir(p):
            q = os.path.join(p, e)
            try:
                if os.path.isdir(q) and not os.path.islink(q):
                    shutil.rmtree(q, ignore_errors=True)
                else:
                    os.unlink(q)
            except OSError:
                pass
    return {"freed": freed}
