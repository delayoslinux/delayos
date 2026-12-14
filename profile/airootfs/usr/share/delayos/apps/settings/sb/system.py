# 하는 일: PC 정보, 저장소 사용량, 전원·알림 설정, 전원 모드, 게임 모드, PC 이름 바꾸기를 맡아요.
# 부르는 곳: settings/qml/pages의 System, About, Storage, Power, Notifications.qml이
#   win.call("sb.system.…")로 불러요.
"""System: about (real hardware), storage, power, notifications, hostname."""
import os
import re
import shutil
from syskit import sh, out, kread, kwrite, parallel
from i18n import tr


def _read(p, d=""):
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return f.read().strip()
    except Exception:
        return d


def _human(n):
    n = float(n)
    for u in ("B", "KB", "MB", "GB", "TB"):
        if n < 1024 or u == "TB":
            return ("%.0f %s" if u in ("B", "KB") or n >= 100 else "%.1f %s") % (n, u)
        n /= 1024


def osrel():
    d = {}
    for l in _read("/etc/os-release").splitlines():
        if "=" in l:
            k, v = l.split("=", 1)
            d[k] = v.strip('"')
    return d


def os_version(o):
    """What 정보 shows as the version: the DelayOS release on the PC (the version of the delayos-settings-base
    package, which every DelayOS update replaces) and the ISO it was installed from (build.sh writes
    /var/lib/delay/image-version). os-release says only "rolling"."""
    import glob
    pkg = ""
    for d in glob.glob("/var/lib/pacman/local/delayos-settings-base-[0-9]*"):
        pkg = max(pkg, os.path.basename(d)[len("delayos-settings-base-"):].rsplit("-", 1)[0])
    img = _read("/var/lib/delay/image-version", "").strip()
    if pkg and img:
        return "%s (ISO %s)" % (pkg, img)
    return pkg or img or o.get("VERSION_ID", o.get("BUILD_ID", ""))


def gpus():
    res = []
    for l in out(["lspci", "-mm"]).splitlines():
        if re.search(r'"(VGA compatible controller|3D controller|Display controller)"', l):
            f = re.findall(r'"([^"]*)"', l)
            if len(f) >= 3:
                vendor = f[1].replace(" Corporation", "").replace("Advanced Micro Devices, Inc. [AMD/ATI]", "AMD")
                res.append("%s %s" % (vendor, f[2]))
    return res


# 주의(성능): 이걸 바꾸면 느려져요 — plasmashell을 띄우지 않고 pacman DB의 폴더 이름에서 버전을 읽어요.
def _plasma_version():
    """What `plasmashell --version` prints after the name, from pacman's database entry of plasma-workspace
    (the package that ships plasmashell): a directory name instead of starting plasmashell, which loads
    Qt and Plasma's libraries just to print it. plasmashell itself is asked when the entry is not there."""
    try:
        for d in os.listdir("/var/lib/pacman/local"):
            if d.startswith("plasma-workspace-"):
                n, _, rel = d.rpartition("-")
                n, _, ver = n.rpartition("-")
                if n == "plasma-workspace" and ver and rel:
                    return ver.rpartition(":")[2]          # without the epoch
    except OSError:
        pass
    return out(["plasmashell", "--version"]).replace("plasmashell", "").strip()


def _qt():
    try:
        from PySide6.QtCore import qVersion
        return qVersion()
    except Exception:
        return ""


_STATIC = {}      # values that cannot change while Settings runs (GPU list, Plasma version): asked once


# 주의(성능): 이걸 바꾸면 느려져요 — GPU 목록과 Plasma 버전은 한 번만 알아내고 기억해 둬요 (lspci를 매번 띄우지 않게).
def _once(key, fn):
    if key not in _STATIC:
        _STATIC[key] = fn()
    return _STATIC[key]


def _secure_boot():
    """True when the firmware reports Secure Boot on (the EFI variable itself: no bootctl process)."""
    try:
        with open("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", "rb") as f:
            return f.read()[4:5] == b"\x01"      # 4 attribute bytes, then the value
    except OSError:
        return False


# 주의(성능): 이걸 바꾸면 느려져요 — 설정을 켤 때마다 불려요. 파일만 읽고 다른 프로그램은 띄우지 않아요.
def device():
    """PC name and model for the 시스템 page header: file reads only (the page opens with every Settings start)."""
    vendor = _read("/sys/class/dmi/id/sys_vendor")
    product = _read("/sys/class/dmi/id/product_name")
    model = (vendor + " " + product).strip()
    if "VMware" in model or "QEMU" in model or "VirtualBox" in model:
        model = model + tr(" (가상 머신)")
    return {"hostname": os.uname().nodename or _read("/etc/hostname", "delayos"), "model": model or "PC"}


def summary():
    dev = device()
    host, model = dev["hostname"], dev["model"]
    cpu = ""
    for l in _read("/proc/cpuinfo").splitlines():
        if l.startswith("model name"):
            cpu = re.sub(r"\s+", " ", l.split(":", 1)[1]).strip()
            break
    mem = 0
    for l in _read("/proc/meminfo").splitlines():
        if l.startswith("MemTotal"):
            mem = int(l.split()[1]) * 1024
    o = osrel()
    plasma = _once("plasma", _plasma_version)
    kernel = os.uname().release
    st = shutil.disk_usage("/")
    up = float(_read("/proc/uptime", "0").split()[0] or 0)
    return {
        "hostname": host, "model": model or "PC", "cpu": cpu, "cores": os.cpu_count(),
        "ram": _human(mem), "ramBytes": mem, "gpus": _once("gpus", gpus),
        "os": o.get("PRETTY_NAME", "DelayOS"), "osVersion": os_version(o),
        "kernel": kernel, "plasma": plasma, "qt": _qt(),
        "disk": _human(st.total), "diskUsed": _human(st.used), "diskFrac": st.used / st.total if st.total else 0,
        "uptime": tr("%d시간 %d분") % (up // 3600, (up % 3600) // 60),
        "arch": os.uname().machine,
        "secureBoot": tr("켬") if _secure_boot() else tr("끔"),
    }


def rename(name):
    rc, _ = sh(["hostnamectl", "set-hostname", "--", name], 600)   # 12-10: 60 s cut off a password prompt still open
    return {"ok": rc == 0}


def update_status():
    """The last update check (written by 업데이트 및 드라이버) for the 시스템 page; read here, not on the GUI thread."""
    t = kread("delayosrc", "Updates", "LastResult", "")
    # the text was written in the language of that moment: say it in today's (Korean/English texts are recognised)
    m = re.match(r"(?:최신 상태|Up to date) · (\d+)(?:월 |/)(\d+)일? (\d\d:\d\d)$", t)
    if m:
        t = tr("최신 상태 · %s") % (tr("%1월 %2일 ").replace("%1", m[1]).replace("%2", m[2]) + m[3])
    else:
        m = re.match(r"(?:업데이트 (\d+)개 사용 가능|Updates available: (\d+))$", t)
        if m:
            t = tr("업데이트 %s개 사용 가능") % (m[1] or m[2])
    return {"text": t}


def storage():
    drives = []
    seen = set()
    # 12-10: the mount point last and split at most 5 times: a path with a space ("/mnt/Game Drive") shifted the
    # columns and int() failed for the whole page; a line that still does not parse is skipped
    for l in out(["df", "-B1", "--output=source,size,used,avail,fstype,target", "-x", "tmpfs", "-x", "devtmpfs",
                  "-x", "efivarfs", "-x", "squashfs", "-x", "overlay"]).splitlines()[1:]:
        q = l.split(None, 5)
        if len(q) < 6:
            continue
        p = [q[0], q[5], q[1], q[2], q[3], q[4]]   # source, target, size, used, avail, fstype as before
        if not (p[2].isdigit() and p[3].isdigit() and p[4].isdigit()):
            continue
        if p[1].startswith(("/boot", "/efi", "/run", "/var/lib/docker")):
            continue
        # the btrfs subvolumes of one partition (/, /home, /.snapshots, /var/log, ...) share its
        # space: one row per device, the first mount point (df lists "/" first)
        if p[0] in seen:
            continue
        seen.add(p[0])
        size, used = int(p[2]), int(p[3])
        drives.append({"dev": p[0], "mount": p[1], "size": _human(size), "used": _human(used),
                       "free": _human(int(p[4])), "frac": used / size if size else 0, "fs": p[5]})
    if not drives:  # live session: show the RAM overlay root
        st = shutil.disk_usage("/")
        drives.append({"dev": "airootfs", "mount": "/", "size": _human(st.total), "used": _human(st.used),
                       "free": _human(st.free), "frac": st.used / st.total if st.total else 0, "fs": "overlay"})
    home = os.path.expanduser("~")

    def du(path):
        rc, o = sh(["du", "-sb", path], 20)
        try:
            return int(o.split()[0])
        except Exception:
            return 0
    # 주의(성능): 이걸 바꾸면 느려져요 — 폴더마다 du를 동시에 돌려요. 차례로 돌리면 몇 초씩 더해져요.
    # nine folders, one du each, side by side: one after the other the page waited for the sum (the
    # Steam library and the package cache alone take seconds on a cold disk), now for the slowest.
    # A folder that does not exist is skipped without a process.
    groups = [("cache", tr("임시 파일"), [home + "/.cache"]),
              ("trash", tr("휴지통"), [home + "/.local/share/Trash"]),
              ("pkg", tr("패키지 캐시"), ["/var/cache/pacman/pkg"]),
              ("flatpak", tr("Flatpak 앱"), ["/var/lib/flatpak"]),
              ("docs", tr("문서 및 사진"), [os.path.join(home, d) for d in ("Documents", "Pictures", "문서", "사진")]),
              ("games", tr("게임"), [home + "/.local/share/Steam", home + "/Games"])]
    paths = [p for _, _, ps in groups for p in ps if os.path.isdir(p)]
    size = dict(zip(paths, parallel(*[(lambda p=p: du(p)) for p in paths])))
    cats = [{"key": k, "name": n, "bytes": sum(size.get(p, 0) for p in ps)} for k, n, ps in groups]
    for c in cats:
        c["size"] = _human(c["bytes"])
    return {"drives": drives, "cats": cats}


def clean(what):
    home = os.path.expanduser("~")
    ok = True
    freed = 0
    if what == "cache":
        # 12-14: the whole cache folder (it only knew five sub-folders that a fresh account does not have, so the size never changed)
        c = os.path.join(home, ".cache")
        before = sh(["du", "-sb", c], 20)[1].split()[:1]
        before = int(before[0]) if before and before[0].isdigit() else 0
        left = 0
        for n in (os.listdir(c) if os.path.isdir(c) else []):
            ln = n.lower()
            if not (ln in ("thumbnails", "pip", "yay", "paru", "fontconfig", "nvidia", "amd") or ("cache" in ln and not ln.startswith("delayos") and "kwallet" not in ln)):
                continue   # only what rebuilds itself, not another app's state
            p = os.path.join(c, n)
            try:
                if os.path.isdir(p) and not os.path.islink(p):
                    shutil.rmtree(p, ignore_errors=True)
                else:
                    os.unlink(p)
            except OSError:
                pass
            left += os.path.lexists(p)
        after = sh(["du", "-sb", c], 20)[1].split()[:1]
        after = int(after[0]) if after and after[0].isdigit() else 0
        freed = max(0, before - after)
        ok = left == 0 or freed > 0
    elif what == "trash":
        # gio needs gvfs for trash:// ("Operation not supported" without it): then the folders are emptied here
        t = home + "/.local/share/Trash"
        if not (shutil.which("gio") and sh(["gio", "trash", "--empty"])[0] == 0):
            for sub in ("files", "info", "expunged"):
                d = os.path.join(t, sub)
                for n in (os.listdir(d) if os.path.isdir(d) else []):
                    p = os.path.join(d, n)
                    if os.path.isdir(p) and not os.path.islink(p):
                        shutil.rmtree(p, ignore_errors=True)
                    else:
                        try:
                            os.unlink(p)
                        except OSError:
                            pass
        ok = not (os.path.isdir(t + "/files") and os.listdir(t + "/files"))
    r = storage()
    r["ok"] = ok
    r["freed"] = _human(freed)
    return r


# ---- power ------------------------------------------------------------------
# (the power-profiles-daemon profile is part of 전원 모드 since round 17 (delay-perfmode): the page reads only
# the battery and the timeouts here, no busctl / powerprofilesctl any more)
def power():
    bat = None
    bat_dir = ""
    for d in sorted(os.listdir("/sys/class/power_supply")) if os.path.isdir("/sys/class/power_supply") else []:
        base = "/sys/class/power_supply/" + d
        # 12-10: not a wireless mouse or gamepad (hidpp, DualSense, xpadneo: type Battery, scope Device), which a desktop PC
        # showed as its own battery
        if _read(base + "/type") == "Battery" and _read(base + "/scope") != "Device":
            bat = {"percent": int(_read(base + "/capacity", "0") or 0), "status": _read(base + "/status")}
            bat_dir = base
            break

    def g(group, key, dflt):
        try:
            return int(kread("powerdevilrc", ["AC", group], key, dflt) or dflt)
        except ValueError:
            return dflt
    # 충전 한도: 배터리가 지원할 때만 (charge_control_end_threshold, 노트북 대부분)
    limit = _read(bat_dir + "/charge_control_end_threshold", "") if bat_dir else ""
    return {
        "battery": bat,
        # 안 함 is written as TurnOffDisplayWhenIdle=false with the old timeout left in place
        "screenOff": 0 if str(kread("powerdevilrc", ["AC", "Display"], "TurnOffDisplayWhenIdle", "true")).lower() == "false"
        else g("Display", "TurnOffDisplayIdleTimeoutSec", 600),
        "sleep": g("SuspendAndShutdown", "AutoSuspendIdleTimeoutSec", 1800),
        "sleepAction": g("SuspendAndShutdown", "AutoSuspendAction", 1),
        # power button and lid (PowerDevil::PowerButtonAction numbers; DelayOS's power button default is 8, shut
        # down: /etc/xdg/powerdevilrc). The AC profile is shown; a change is written to all three profiles.
        "button": g("SuspendAndShutdown", "PowerButtonAction", 16),
        "lid": g("SuspendAndShutdown", "LidAction", 1),
        "hasLid": os.path.isdir("/proc/acpi/button/lid") and bool(os.listdir("/proc/acpi/button/lid")),
        "canHibernate": _can_hibernate(),
        "chargeLimit": int(limit) if limit.isdigit() else 0,
    }


# 최대 절전(디스크에 저장)을 쓸 수 있을 때만 그 항목을 보여 줘요. 프로세스를 띄우지 않고 파일만 읽어요.
def _can_hibernate():
    """The kernel can write memory to disk and there is a swap partition or file for it (zram lives in memory:
    it cannot hold a hibernation image). Read from /sys and /proc, no logind call (this page opens often)."""
    if "disk" not in _read("/sys/power/state").split():
        return False
    for line in _read("/proc/swaps").splitlines()[1:]:
        p = line.split()
        if p and not p[0].startswith("/dev/zram"):
            return True
    return False


# PowerDevil's numbers (powerdevilenums.h): 0 nothing, 1 sleep, 2 hibernate, 8 shut down, 16 ask (logout screen),
# 32 lock the screen, 64 turn the screen off
_BUTTON_ACTIONS = (0, 1, 2, 8, 16, 32, 64)


def _write_all_profiles(key, value):
    ok = True
    for prof in ("AC", "Battery", "LowBattery"):
        ok &= kwrite("powerdevilrc", [prof, "SuspendAndShutdown"], key, int(value))
    sh(["qdbus6", "org.kde.Solid.PowerManagement", "/org/kde/Solid/PowerManagement", "refreshStatus"])
    return {"ok": bool(ok)}


def set_button(action):
    """설정 › 전원 › 전원 단추를 누르면 (KDE's power window had this)."""
    if int(action) not in _BUTTON_ACTIONS:
        return {"ok": False}
    return _write_all_profiles("PowerButtonAction", action)


def set_lid(action):
    """설정 › 전원 › 노트북 덮개를 닫으면. The logout screen (16) is no lid choice: nobody sees it."""
    if int(action) not in _BUTTON_ACTIONS or int(action) == 16:
        return {"ok": False}
    return _write_all_profiles("LidAction", action)


def set_charge_limit(pct):
    """Stop charging at pct % (100 = no limit): pkexec delay-sys-helper charge-limit, which writes the battery's
    charge_control_end_threshold and keeps the value for the next boots (/etc/tmpfiles.d)."""
    pct = int(pct)
    if pct not in (60, 70, 80, 90, 100):
        return {"ok": False}
    rc, _ = sh(["pkexec", "/usr/lib/delayos/delay-sys-helper", "charge-limit", str(pct)], 600)   # 12-10: 120 s timed out (127 = "cancelled") while the password prompt was still open
    return {"ok": rc == 0, "cancelled": rc in (126, 127)}



def _suspend_action(prof, seconds):
    """the action to write with a sleep time: the one already chosen (2 hibernate, 8 shut down) stays; 0 is no sleep"""
    if seconds <= 0:
        return 0
    try:
        a = int(kread("powerdevilrc", [prof, "SuspendAndShutdown"], "AutoSuspendAction", 1) or 1)
    except (TypeError, ValueError):
        a = 1
    return a or 1


def set_timeout(kind, seconds):
    # ok only when every write went through: the page goes back to the value in the file otherwise (it
    # answered ok always, and the list kept showing a time that was never saved)
    seconds = int(seconds)
    ok = True
    # 전원 연결, 배터리, 배터리 부족 세 경우 모두에 같은 값을 써요.
    for prof in ("AC", "Battery", "LowBattery"):
        if kind == "screen":
            ok &= kwrite("powerdevilrc", [prof, "Display"], "TurnOffDisplayWhenIdle", "true" if seconds > 0 else "false")
            if seconds > 0:
                ok &= kwrite("powerdevilrc", [prof, "Display"], "TurnOffDisplayIdleTimeoutSec", seconds)
        else:
            ok &= kwrite("powerdevilrc", [prof, "SuspendAndShutdown"], "AutoSuspendAction", _suspend_action(prof, seconds))
            if seconds > 0:
                ok &= kwrite("powerdevilrc", [prof, "SuspendAndShutdown"], "AutoSuspendIdleTimeoutSec", seconds)
    sh(["qdbus6", "org.kde.Solid.PowerManagement", "/org/kde/Solid/PowerManagement", "refreshStatus"])
    return {"ok": bool(ok)}


# ---- 고급 전원 설정 (12-10: replaces KDE's kcm_powerdevilprofilesconfig window) ---------------------------------
# Each of PowerDevil's three profiles on its own: 전원 연결 (AC), 배터리 사용 (Battery), 배터리 부족 (LowBattery).
# The main page writes the same value to all three; here one profile changes. Defaults are Plasma 6's own
# (powerdevil's profile defaults) where powerdevilrc has no value yet.
_PROFILES = ("AC", "Battery", "LowBattery")
_PDEF = {   # profile: (dim s, screen off s, sleep s)
    "AC": (300, 600, 1800), "Battery": (120, 300, 900), "LowBattery": (60, 120, 300),
}


def _flag(prof, group, key, dflt):
    return str(kread("powerdevilrc", [prof, group], key, "true" if dflt else "false")).lower() != "false"


def power_adv():
    out = {"profiles": {}}
    for prof in _PROFILES:
        d_dim, d_off, d_sleep = _PDEF[prof]

        def num(group, key, dflt):
            try:
                return int(kread("powerdevilrc", [prof, group], key, dflt) or dflt)
            except (TypeError, ValueError):
                return dflt
        out["profiles"][prof] = {
            "dim": num("Display", "DimDisplayIdleTimeoutSec", d_dim) if _flag(prof, "Display", "DimDisplayWhenIdle", True) else 0,
            "screen": num("Display", "TurnOffDisplayIdleTimeoutSec", d_off) if _flag(prof, "Display", "TurnOffDisplayWhenIdle", True) else 0,
            "sleep": num("SuspendAndShutdown", "AutoSuspendIdleTimeoutSec", d_sleep)
            if num("SuspendAndShutdown", "AutoSuspendAction", 1) != 0 else 0,
        }

    def bm(key, dflt):
        try:
            return int(kread("powerdevilrc", ["BatteryManagement"], key, dflt) or dflt)
        except (TypeError, ValueError):
            return dflt
    out["lowLevel"] = bm("BatteryLowLevel", 10)
    out["criticalLevel"] = bm("BatteryCriticalLevel", 5)
    out["criticalAction"] = bm("BatteryCriticalAction", 1)
    out["battery"] = power().get("battery") is not None
    out["canHibernate"] = _can_hibernate()
    return out


def set_power_adv(prof, kind, seconds):
    """One profile's dim / screen off / sleep time (0 = 안 함)."""
    seconds = int(seconds)
    if prof not in _PROFILES or kind not in ("dim", "screen", "sleep") or seconds < 0 or seconds > 86400:
        return {"ok": False}
    if kind == "dim":
        ok = kwrite("powerdevilrc", [prof, "Display"], "DimDisplayWhenIdle", "true" if seconds > 0 else "false")
        if seconds > 0:
            ok &= kwrite("powerdevilrc", [prof, "Display"], "DimDisplayIdleTimeoutSec", seconds)
    elif kind == "screen":
        ok = kwrite("powerdevilrc", [prof, "Display"], "TurnOffDisplayWhenIdle", "true" if seconds > 0 else "false")
        if seconds > 0:
            ok &= kwrite("powerdevilrc", [prof, "Display"], "TurnOffDisplayIdleTimeoutSec", seconds)
    else:
        ok = kwrite("powerdevilrc", [prof, "SuspendAndShutdown"], "AutoSuspendAction", _suspend_action(prof, seconds))
        if seconds > 0:
            ok &= kwrite("powerdevilrc", [prof, "SuspendAndShutdown"], "AutoSuspendIdleTimeoutSec", seconds)
    sh(["qdbus6", "org.kde.Solid.PowerManagement", "/org/kde/Solid/PowerManagement", "refreshStatus"])
    return {"ok": bool(ok)}


def set_battery_level(kind, value):
    """배터리 부족 / 위험 기준 (%) and what happens at the critical level (0 nothing, 1 sleep, 2 hibernate, 8 shut down)."""
    value = int(value)
    if kind == "low" and 5 <= value <= 50:
        key = "BatteryLowLevel"
    elif kind == "critical" and 1 <= value <= 30:
        key = "BatteryCriticalLevel"
    elif kind == "action" and value in (0, 1, 2, 8):
        key = "BatteryCriticalAction"
    else:
        return {"ok": False}
    ok = kwrite("powerdevilrc", ["BatteryManagement"], key, value)
    sh(["qdbus6", "org.kde.Solid.PowerManagement", "/org/kde/Solid/PowerManagement", "refreshStatus"])
    return {"ok": bool(ok)}


# ---- notifications ------------------------------------------------------------
# 방해 금지가 끝나는 시각(until)이 지금보다 뒤면 켜져 있는 거예요. 날짜를 적는 두 가지 방식을 모두 읽어요.
def _dnd_active(until):
    # KConfig stores dates as "Y,M,D,h,m,s"; older DelayOS builds wrote ISO "Y-M-DTh:m:s".
    import re, time
    p = [int(x) for x in re.split(r"[,\-T:]", until.strip()) if x.isdigit()]
    if len(p) < 3:
        return False
    p += [0] * (6 - len(p))
    return tuple(p[:6]) > time.localtime()[:6]


def notifications():
    until = kread("plasmanotifyrc", "DoNotDisturb", "Until", "")
    dnd = _dnd_active(until)
    return {
        "dnd": dnd,
        "popups": kread("plasmanotifyrc", "Notifications", "CriticalInDndMode", "true") == "true",
        "sounds": kread("plasmanotifyrc", "Notifications", "PlaySound", "true") != "false",
        "lowPriority": kread("plasmanotifyrc", "Notifications", "LowPriorityPopups", "true") == "true",
        "badges": kread("plasmanotifyrc", "Badges", "InTaskManager", "true") == "true",
        "apps": sorted(set(re.findall(r"^\[Applications\]\[([^\]]+)\]", _read(os.path.expanduser("~/.config/plasmanotifyrc")), re.M))),
    }


def _kwrite_notify(file, group, key, value):
    """kwriteconfig6 --notify: running Plasma parts that watch the file (KConfigWatcher) see the change at once."""
    return sh(["kwriteconfig6", "--notify", "--file", file, "--group", group, "--key", key, str(value)])[0] == 0


def set_dnd(on):
    return {"ok": _kwrite_notify("plasmanotifyrc", "DoNotDisturb", "Until", "2100,1,1,0,0,0" if on else "")}


def set_notify(key, on):
    group, k = {"popups": ("Notifications", "CriticalInDndMode"),
                "lowPriority": ("Notifications", "LowPriorityPopups"),
                "badges": ("Badges", "InTaskManager"),
                "sounds": ("Notifications", "PlaySound")}[key]
    return {"ok": _kwrite_notify("plasmanotifyrc", group, k, "true" if on else "false")}


# ---- 앱별 알림 (KDE's notification window had this; 설정 › 시스템 › 알림 › 앱) -------------------------------
# plasmanotifyrc [Applications][<desktop file name>]: ShowPopups, ShowInHistory, ShowBadges (Plasma's notification
# server watches the file, a change applies at once). Listed: the apps that already sent a notification (they
# have a group) and the installed apps that say they send some (X-GNOME-UsesNotifications, X-KDE-... in their
# .desktop file). DelayOS's own background parts are not listed.
_NOTIFY_HIDE = ("org.kde.plasmashell", "org.kde.kded6", "org.kde.kdeconnect.daemon", "org.kde.polkit-kde-authentication-agent-1")


def _notify_desktop_files():
    from desktopdb import DIRS, parse_desktop
    seen = {}
    for d in DIRS:
        try:
            names = os.listdir(d)
        except OSError:
            continue
        for n in names:
            if n.endswith(".desktop") and n[:-8] not in seen:
                seen[n[:-8]] = os.path.join(d, n)
    return seen, parse_desktop


def notify_apps():
    from desktopdb import name_of
    files, parse = _notify_desktop_files()
    rc = os.path.expanduser("~/.config/plasmanotifyrc")
    used = set(re.findall(r"^\[Applications\]\[([^\]]+)\]", _read(rc), re.M))
    res = []
    for app_id, path in files.items():
        if app_id in _NOTIFY_HIDE:
            continue
        e = None
        if app_id not in used:
            # 주의(성능): 이걸 바꾸면 느려져요 — 알림을 쓴다는 줄이 파일에 없으면 파싱하지 않고 건너뛰어요.
            try:
                with open(path, encoding="utf-8", errors="replace") as f:
                    txt = f.read()
            except OSError:
                continue
            if "UsesNotifications=true" not in txt:
                continue
        e = parse(path) or {}
        if e.get("NoDisplay") == "true" and app_id not in used:
            continue
        name = name_of(e) or app_id
        g = ["Applications", app_id]
        res.append({"id": app_id, "name": name, "icon": e.get("Icon", ""),
                    "on": kread("plasmanotifyrc", g, "ShowPopups", "true") != "false",
                    "history": kread("plasmanotifyrc", g, "ShowInHistory", "true") != "false",
                    "badges": kread("plasmanotifyrc", g, "ShowBadges", "true") != "false"})
    res.sort(key=lambda a: a["name"].lower())
    return res


def set_app_notify(app_id, key, on):
    """key: on (popups and the notification history together: off = nothing from this app is shown),
    badges (the count on its dock / taskbar icon)."""
    if not re.match(r"^[A-Za-z0-9._+-]+$", str(app_id)) or key not in ("on", "badges"):
        return {"ok": False}
    v = "true" if on else "false"
    keys = ("ShowPopups", "ShowInHistory") if key == "on" else ("ShowBadges",)
    ok = True
    for k in keys:
        ok &= sh(["kwriteconfig6", "--notify", "--file", "plasmanotifyrc", "--group", "Applications",
                  "--group", app_id, "--key", k, v])[0] == 0
    return {"ok": bool(ok)}


# ---- power mode (delay-perfmode; 시스템 › 전원 및 배터리 › 전원 모드, also the Control Center chip) ------
# 최고 성능 / 균형 / 절전 (round 17). Names from before (normal, gaming, minimal) read as their new mode.
_PM_OLD = {"normal": "balanced", "gaming": "balanced", "minimal": "saver"}
_PM = ("performance", "balanced", "saver")


def perfmode():
    rc, o = sh(["/usr/local/bin/delay-perfmode", "get"])
    m = (o or "").strip().split("\n")[0] if rc == 0 else "balanced"
    m = _PM_OLD.get(m, m)
    return {"mode": m if m in _PM else "balanced"}


def set_perfmode(m):
    m = _PM_OLD.get(m, m)
    if m not in _PM:
        return {"ok": False}
    rc, _ = sh(["/usr/local/bin/delay-perfmode", "set", m], timeout=30)
    return {"ok": rc == 0}


# ---- 게임 모드 (delay-gamemode): its own switch next to the power mode (Control Center, Win+G) -----------
def gamemode():
    rc, o = sh(["/usr/local/bin/delay-gamemode", "status"])
    return {"on": rc == 0 and (o or "").strip().startswith("on")}


def set_gamemode(on):
    rc, _ = sh(["/usr/local/bin/delay-gamemode", "on" if on else "off"], timeout=30)
    return {"ok": rc == 0}
