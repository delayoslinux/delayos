# 하는 일: 자세한 하드웨어 정보(프로세서, 메모리, 그래픽, 디스크, PCI, USB, 센서)를 /proc, /sys, lspci, lsblk로 읽어요.
#   (12-10: KDE의 kinfocenter 창 대신)
# 부르는 곳: settings/qml/pages/HardwareInfo.qml ("sb.hwinfo.<함수>" 이름으로 불러요).
"""Detailed hardware info without root: /proc, /sys, the udev database, lspci, lsblk."""
import glob
import json
import os
import re
from syskit import sh, out, have, parallel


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


def _size_kb(s):
    m = re.match(r"(\d+)([KMG]?)", s or "")
    if not m:
        return 0
    return int(m.group(1)) * {"": 1 / 1024, "K": 1, "M": 1024, "G": 1024 * 1024}[m.group(2)]


def cpu():
    info, model, vendor, flags, mc = {}, "", "", "", ""
    sockets, cores = set(), set()
    for l in _read("/proc/cpuinfo").splitlines():
        k, _, v = l.partition(":")
        k, v = k.strip(), v.strip()
        if k == "model name" and not model:
            model = re.sub(r"\s+", " ", v)
        elif k == "vendor_id" and not vendor:
            vendor = v
        elif k == "flags" and not flags:
            flags = v
        elif k == "microcode" and not mc:
            mc = v
        elif k == "physical id":
            info["pid"] = v
            sockets.add(v)
        elif k == "core id":
            cores.add((info.get("pid", "0"), v))
    fl = set(flags.split())
    threads = os.cpu_count() or 0
    base = "/sys/devices/system/cpu"
    fmax = _read(base + "/cpu0/cpufreq/cpuinfo_max_freq")
    fmin = _read(base + "/cpu0/cpufreq/cpuinfo_min_freq")
    # caches: one entry per (level, type), size times the number of distinct sharing groups
    caches = {}
    for idx in glob.glob(base + "/cpu[0-9]*/cache/index[0-9]*"):
        lvl, typ = _read(idx + "/level"), _read(idx + "/type")
        key = "L%s%s" % (lvl, {"Data": "d", "Instruction": "i"}.get(typ, ""))
        c = caches.setdefault(key, {"size": _size_kb(_read(idx + "/size")), "groups": set()})
        c["groups"].add(_read(idx + "/shared_cpu_list"))
    cache = []
    for k in sorted(caches):
        c = caches[k]
        tot = c["size"] * len(c["groups"])
        cache.append({"name": k, "total": _human(tot * 1024), "each": _human(c["size"] * 1024), "count": len(c["groups"])})
    ext = [n for f, n in (("sse4_2", "SSE4.2"), ("avx", "AVX"), ("avx2", "AVX2"), ("fma", "FMA"), ("avx512f", "AVX-512"),
                          ("sha_ni", "SHA"), ("aes", "AES-NI")) if f in fl]
    virt = "VT-x" if "vmx" in fl else "AMD-V" if "svm" in fl else ""
    lvl = "x86-64-v4" if "avx512f" in fl else "x86-64-v3" if {"avx2", "bmi2", "fma"} <= fl else \
          "x86-64-v2" if {"sse4_2", "popcnt", "ssse3"} <= fl else "x86-64"
    return {"model": model, "vendor": vendor, "sockets": max(1, len(sockets)), "cores": len(cores) or threads,
            "threads": threads, "maxMHz": int(fmax) // 1000 if fmax.isdigit() else 0,
            "minMHz": int(fmin) // 1000 if fmin.isdigit() else 0,
            "governor": _read(base + "/cpu0/cpufreq/scaling_governor"),
            "driver": _read(base + "/cpu0/cpufreq/scaling_driver"),
            "microcode": mc, "cache": cache, "ext": ext, "virt": virt, "level": lvl}


def memory():
    mi = {}
    for l in _read("/proc/meminfo").splitlines():
        k, _, v = l.partition(":")
        p = v.split()
        if p and p[0].isdigit():
            mi[k] = int(p[0]) * 1024
    # DIMMs: systemd's dmi_memory_id puts them into the udev database (readable without root)
    rc, o = sh(["udevadm", "info", "--query=property", "--path=/devices/virtual/dmi/id"], 5)
    props = {}
    for l in o.splitlines():
        k, _, v = l.partition("=")
        props[k] = v
    dimms = {}
    for k, v in props.items():
        m = re.match(r"MEMORY_DEVICE_(\d+)_(\w+)", k)
        if m:
            dimms.setdefault(int(m.group(1)), {})[m.group(2)] = v
    slots = []
    for n in sorted(dimms):
        d = dimms[n]
        size = int(d.get("SIZE", "0") or 0)
        slots.append({"slot": d.get("LOCATOR") or d.get("BANK_LOCATOR") or str(n), "size": _human(size) if size else "",
                      "type": d.get("TYPE", "") if size else "", "speed": d.get("CONFIGURED_SPEED_MTS") or d.get("SPEED_MTS", ""),
                      "maker": d.get("MANUFACTURER", "") if size else "", "part": d.get("PART_NUMBER", "").strip() if size else "",
                      "form": d.get("FORM_FACTOR", ""), "empty": not size})
    # a board (or a VM) with many empty slots: one count instead of a line each
    empty = sum(1 for s in slots if s["empty"])
    if empty > 4:
        slots = [s for s in slots if not s["empty"]]
    else:
        empty = 0
    maxcap = props.get("MEMORY_ARRAY_MAX_CAPACITY", "")
    return {"total": _human(mi.get("MemTotal", 0)), "avail": _human(mi.get("MemAvailable", 0)),
            "swap": _human(mi.get("SwapTotal", 0)) if mi.get("SwapTotal") else "",
            "slots": slots, "emptySlots": empty, "maxCap": _human(int(maxcap)) if maxcap.isdigit() else ""}


def _lspci():
    """lspci -vmmk records (one dict per device), names from pci.ids."""
    if not have("lspci"):
        return []
    devs, cur = [], {}
    for l in out(["lspci", "-vmm", "-k", "-D"], 10).splitlines() + [""]:
        if not l.strip():
            if cur:
                devs.append(cur)
            cur = {}
            continue
        k, _, v = l.partition(":")
        cur.setdefault(k.strip(), v.strip())
    return [{"slot": d.get("Slot", ""), "cls": d.get("Class", ""), "vendor": d.get("Vendor", ""),
             "device": d.get("Device", ""), "driver": d.get("Driver", ""), "rev": d.get("Rev", "")} for d in devs]


def _gpus(pci):
    g = []
    for d in pci:
        if not re.search(r"VGA|3D|Display", d["cls"]):
            continue
        sysd = "/sys/bus/pci/devices/" + d["slot"]
        vram = _read(sysd + "/mem_info_vram_total")
        boot = _read(sysd + "/boot_vga") == "1"
        g.append({"name": (d["vendor"] + " " + d["device"]).strip(), "driver": d["driver"], "slot": d["slot"],
                  "vram": _human(int(vram)) if vram.isdigit() and int(vram) else "", "boot": boot})
    return g


def _disks():
    rc, o = sh(["lsblk", "-J", "-d", "-b", "-o", "NAME,MODEL,SIZE,TYPE,TRAN,ROTA,RM"], 5)
    try:
        bd = json.loads(o).get("blockdevices", [])
    except Exception:
        return []
    r = []
    for d in bd:
        if d.get("type") != "disk" or (d.get("name") or "").startswith(("zram", "loop")):
            continue
        tran = (d.get("tran") or "").lower()
        kind = "NVMe" if tran == "nvme" or (d.get("name") or "").startswith("nvme") else \
               "USB" if tran == "usb" else ("HDD" if d.get("rota") in (True, "1", 1) else "SSD")
        r.append({"name": d.get("name"), "model": (d.get("model") or "").strip(), "size": _human(int(d.get("size") or 0)),
                  "kind": kind, "removable": d.get("rm") in (True, "1", 1)})
    return r


def _usb():
    r = []
    for p in sorted(glob.glob("/sys/bus/usb/devices/*")):
        b = os.path.basename(p)
        if ":" in b or not os.path.exists(p + "/idVendor"):
            continue
        vid, pid = _read(p + "/idVendor"), _read(p + "/idProduct")
        cls = _read(p + "/bDeviceClass")
        if cls == "00":                              # class per interface: take the first one
            cls = _read(p + "/" + b + ":1.0/bInterfaceClass")
        name = (_read(p + "/manufacturer") + " " + _read(p + "/product")).strip()
        root = b.startswith("usb")
        r.append({"id": "%s:%s" % (vid, pid), "name": name or "%s:%s" % (vid, pid), "cls": cls, "root": root,
                  "speed": _read(p + "/speed"), "bus": _read(p + "/busnum"), "dev": _read(p + "/devnum")})
    r.sort(key=lambda d: (d["root"], int(d["bus"] or 0), int(d["dev"] or 0)))
    return r


def summary():
    c, m, pci, disks, usb = parallel(cpu, memory, _lspci, _disks, _usb)
    board = {k: _read("/sys/class/dmi/id/" + k) for k in ("board_vendor", "board_name", "bios_vendor", "bios_version",
                                                          "bios_date", "sys_vendor", "product_name")}
    return {"cpu": c, "mem": m, "gpus": _gpus(pci), "pci": pci, "disks": disks, "usb": usb, "board": board,
            "efi": os.path.isdir("/sys/firmware/efi")}


def vulkan():
    """vulkaninfo --summary devices (asked separately: loading every driver can take a moment)."""
    if not have("vulkaninfo"):
        return {"devices": []}
    rc, o = sh(["vulkaninfo", "--summary"], 8)
    devs, cur = [], None
    for l in o.splitlines():
        if re.match(r"GPU\d+:", l.strip()):
            cur = {}
            devs.append(cur)
            continue
        if cur is None:
            continue
        k, _, v = l.strip().partition("=")
        k = k.strip()
        if k in ("apiVersion", "driverName", "driverInfo", "deviceName", "deviceType", "conformanceVersion"):
            cur[k] = v.strip()
    return {"devices": [d for d in devs if d.get("deviceName")]}


def sensors():
    """Temperatures and fans from /sys/class/hwmon (refreshed by the page every 2 s while it is shown)."""
    r = []
    for h in sorted(glob.glob("/sys/class/hwmon/hwmon*")):
        chip = _read(h + "/name")
        items = []
        for t in sorted(glob.glob(h + "/temp*_input"), key=lambda p: int(re.sub(r"\D", "", os.path.basename(p)) or 0)):
            v = _read(t)
            if not v.lstrip("-").isdigit():
                continue
            pre = t[:-len("_input")]
            crit = _read(pre + "_crit")
            items.append({"kind": "temp", "label": _read(pre + "_label") or os.path.basename(pre),
                          "value": round(int(v) / 1000, 1), "crit": round(int(crit) / 1000) if crit.isdigit() else 0})
        for f in sorted(glob.glob(h + "/fan*_input")):
            v = _read(f)
            if v.isdigit():
                pre = f[:-len("_input")]
                items.append({"kind": "fan", "label": _read(pre + "_label") or os.path.basename(pre), "value": int(v)})
        if items:
            r.append({"chip": chip or os.path.basename(h), "items": items})
    return r
