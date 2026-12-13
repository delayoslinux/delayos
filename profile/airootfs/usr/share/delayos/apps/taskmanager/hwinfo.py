# 하는 일: 성능 페이지 그래프 아래에 나오는 하드웨어 정보를 모아요 (CPU·메모리·디스크·네트워크·GPU 의 이름과 사양, NVIDIA 는 nvidia-smi).
# 부르는 곳: taskmanager/main.py 의 Backend._sample_perf() 와 _stop_nvsmi() (lazy("hwinfo"): 성능 페이지를 처음 볼 때 불러요).
"""Hardware details for 성능 (what Windows' 작업 관리자 shows under each graph).

Static facts (names, caches, slots, PCI location ...) are read once and cached; they come from sysfs, the udev
database (/run/udev/data, for the GPU and network adapter names) and /run/delay/dmi.json (SMBIOS memory /
CPU facts written at boot by delay-dmiinfo.service, the tables themselves are root-only). Live NVIDIA figures
come from one `nvidia-smi -lms` process that runs only while the 성능 page is open.
All functions run on the task manager's worker thread.
"""
import json
import os
import socket
import struct
import subprocess
import threading

try:
    from i18n import tr                       # apps/common (on sys.path in the task manager)
except ImportError:
    def tr(text):
        return text

GB = 1073741824


def _r(path, n=4096):
    try:
        with open(path, "rb") as f:
            return f.read(n).decode("utf-8", "replace").strip()
    except OSError:
        return ""


def _int(path, default=0):
    try:
        return int(_r(path, 64))
    except ValueError:
        return default


def size_text(b):
    if b >= 1024 * 1048576:
        v = b / GB
        return ("%.0f GB" if v >= 100 else "%.1f GB") % v
    if b >= 1048576:
        return "%.1f MB" % (b / 1048576) if b < 10 * 1048576 else "%.0f MB" % (b / 1048576)
    return "%.0f KB" % (b / 1024)


def _dmi():
    try:
        with open("/run/delay/dmi.json") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


# 주의(성능): 이걸 바꾸면 느려져요 — udevadm 프로그램을 띄우지 않고 udev 가 써 둔 파일을 바로 읽어요 (프로그램 실행은 수십 ms)
def _udev(name):
    """Properties of a device in the udev database (no udevadm process)."""
    d = {}
    try:
        with open("/run/udev/data/" + name, encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("E:"):
                    k, _, v = line[2:].rstrip("\n").partition("=")
                    d[k] = v
    except OSError:
        pass
    return d


def _pci_name(addr):
    """'NVIDIA Corporation' + 'AD104 [GeForce RTX 4070]' -> 'NVIDIA GeForce RTX 4070' (as Windows names it)."""
    u = _udev("+pci:" + addr)
    vendor, model = u.get("ID_VENDOR_FROM_DATABASE", ""), u.get("ID_MODEL_FROM_DATABASE", "")
    if not model:
        try:
            out = subprocess.run(["lspci", "-mm", "-s", addr], capture_output=True, text=True, timeout=3).stdout
            parts = [p.strip('"') for p in out.strip().split('" "')]
            if len(parts) >= 3:
                vendor, model = parts[1], parts[2]
        except (OSError, subprocess.SubprocessError):
            pass
    if "[" in model and model.endswith("]"):
        model = model[model.rindex("[") + 1:-1]            # the marketing name in brackets
    short = {"NVIDIA Corporation": "NVIDIA", "Advanced Micro Devices, Inc. [AMD/ATI]": "AMD",
             "Advanced Micro Devices, Inc. [AMD]": "AMD", "Intel Corporation": "Intel"}.get(vendor, vendor)
    if not model:
        return ""
    if short and not model.lower().startswith(short.lower()):
        # "Radeon RX 7900 XTX / 7900 XT" -> "AMD Radeon RX 7900 XTX" (first of the names that share one id)
        model = model.split(" / ")[0]
        return "%s %s" % (short, model)
    return model.split(" / ")[0]


def _pci_loc(addr):
    try:
        _, bus, df = addr.split(":")
        dev, fn = df.split(".")
        return tr("PCI 버스 %d, 장치 %d, 기능 %d") % (int(bus, 16), int(dev, 16), int(fn, 16))
    except ValueError:
        return addr


# ---------------------------------------------------------------- CPU
# 주의(성능): 이걸 바꾸면 느려져요 — 바뀌지 않는 정보는 한 번만 읽고 기억해요 (_cpu, _mem, _disk, _nic, _gpus). 없애면 1초마다 sysfs 를 수백 번 읽어요
_cpu = None


def cpu_static():
    global _cpu
    if _cpu is not None:
        return _cpu
    base = "/sys/devices/system/cpu"
    flags, model = "", ""
    try:
        with open("/proc/cpuinfo") as f:
            for line in f:
                if not model and line.startswith("model name"):
                    model = line.split(":", 1)[1].strip()
                elif line.startswith("flags"):
                    flags = " " + line.split(":", 1)[1].strip() + " "
                    break
    except OSError:
        pass
    pkgs, cores = set(), set()
    caches = {}                                       # level -> {shared cpu list + type: size}
    cpus = sorted(d for d in os.listdir(base) if d.startswith("cpu") and d[3:].isdigit())
    for c in cpus:
        t = "%s/%s/topology/" % (base, c)
        pkgs.add(_r(t + "physical_package_id"))
        cores.add(_r(t + "physical_package_id") + ":" + (_r(t + "core_cpus_list") or _r(t + "thread_siblings_list") or c))
        cd = "%s/%s/cache" % (base, c)
        try:
            idx = os.listdir(cd)
        except OSError:
            idx = []
        for i in idx:
            if not i.startswith("index"):
                continue
            p = "%s/%s/" % (cd, i)
            lvl, typ, shared, sz = _r(p + "level"), _r(p + "type"), _r(p + "shared_cpu_list"), _r(p + "size")
            if not lvl or not sz:
                continue
            mult = 1024 * 1024 if sz.endswith("M") else 1024 if sz.endswith("K") else 1
            try:
                caches.setdefault(lvl, {})[shared + typ] = int(sz.rstrip("KMG")) * mult
            except ValueError:
                pass
    dmi = _dmi().get("cpu", {})
    basemhz = dmi.get("baseMHz") or 0
    if not basemhz:
        basemhz = (_int(base + "/cpu0/cpufreq/base_frequency") // 1000) or _int(base + "/cpu0/acpi_cppc/nominal_freq")
    # 어려운 부분: AMD(amd-pstate)는 "최대 속도" 값이 진짜 클럭이 아니라서 그 줄을 아예 보여 주지 않아요
    # Highest clock: only where the kernel knows the real one. amd-pstate derives cpuinfo_max_freq from the
    # CPPC "highest performance" value, which on Ryzen is a ranking number for the preferred cores and not
    # the boost clock (a 5.7 GHz Ryzen 9 9950X3D showed "6.00 GHz", round 19). Windows shows no such row.
    drvname = _r(base + "/cpu0/cpufreq/scaling_driver")
    maxmhz = 0 if drvname.startswith("amd") else _int(base + "/cpu0/cpufreq/cpuinfo_max_freq") // 1000
    virt = tr("사용,사용 안 함").split(",")[0 if (" vmx " in flags or " svm " in flags) else 1]
    if " hypervisor " in flags:
        virt = tr("가상 머신")
    info = []
    if basemhz:
        info.append([tr("기본 속도"), "%.2f GHz" % (basemhz / 1000.0)])
    if maxmhz and maxmhz != basemhz:
        info.append([tr("최대 속도"), "%.2f GHz" % (maxmhz / 1000.0)])
    info += [[tr("소켓"), str(dmi.get("sockets") or len(pkgs) or 1)], [tr("코어"), str(len(cores) or os.cpu_count())],
             [tr("논리 프로세서"), str(len(cpus) or os.cpu_count())], [tr("가상화"), virt]]
    for lvl in ("1", "2", "3", "4"):
        if lvl in caches:
            info.append([tr("L%s 캐시") % lvl, size_text(sum(caches[lvl].values()))])
    if dmi.get("socket"):
        info.append([tr("소켓 이름"), dmi["socket"]])
    _cpu = {"model": model, "info": info, "cores": len(cores) or os.cpu_count()}
    return _cpu


def handles():
    """Open file handles system-wide (Windows' 핸들): the first field of file-nr, one read."""
    try:
        return int(_r("/proc/sys/fs/file-nr", 128).split()[0])
    except (ValueError, IndexError):
        return 0


# ---------------------------------------------------------------- memory
_mem = None


def mem_static(memtotal):
    global _mem
    if _mem is not None:
        return _mem
    d = _dmi().get("mem", {})
    if not d.get("speed"):
        # /var/cache/delayos/dmi-memory (`dmidecode -t 17` text) when something root wrote it (nothing does yet)
        from sensors import dmi_memory
        d = dict(dmi_memory(), **{k: v for k, v in d.items() if v})
    installed = int(d.get("installedMB", 0)) * 1048576
    if not installed:
        try:                                          # memory blocks the kernel knows (no firmware tables)
            bs = int(_r("/sys/devices/system/memory/block_size_bytes"), 16)
            n = sum(1 for b in os.listdir("/sys/devices/system/memory")
                    if b.startswith("memory") and _r("/sys/devices/system/memory/%s/online" % b) == "1")
            installed = bs * n
        except (OSError, ValueError):
            installed = 0
    info = []
    if d.get("speed"):
        info.append([tr("속도"), "%d MT/s" % d["speed"]])
    if d.get("slotsUsed"):
        info.append([tr("사용된 슬롯"), "%d/%d" % (d["slotsUsed"], d.get("slots") or d["slotsUsed"])])
    if d.get("form"):
        info.append([tr("폼 팩터"), tr(d["form"])])         # delay-dmiinfo writes 기타/칩/다이 (data)
    if d.get("type"):
        info.append([tr("종류"), d["type"]])
    if installed > memtotal:
        info.append([tr("하드웨어 예약"), size_text(installed - memtotal)])
    _mem = {"installed": installed, "info": info,
            "model": ("%.0f GB %s" % (installed / GB, d.get("type", ""))).strip() if installed else ""}
    return _mem


def zram():
    """(original bytes, compressed bytes) stored in zram (Windows' 사용 중(압축))."""
    o = c = 0
    try:
        for z in os.listdir("/sys/block"):
            if z.startswith("zram"):
                f = _r("/sys/block/%s/mm_stat" % z, 256).split()
                if len(f) >= 2:
                    o += int(f[0])
                    c += int(f[1])
    except (OSError, ValueError):
        pass
    return o, c


# ---------------------------------------------------------------- disks
_disk = {}


def _parent_disks(dev):
    """/dev/nvme0n1p2 or /dev/mapper/x -> {'nvme0n1'} (through dm / LUKS slaves)."""
    name = os.path.basename(os.path.realpath(dev))
    out, todo = set(), [name]
    for _ in range(8):
        if not todo:
            break
        n = todo.pop()
        try:
            sl = os.listdir("/sys/class/block/%s/slaves" % n)
        except OSError:
            sl = []
        if sl:
            todo += sl
            continue
        p = os.path.realpath("/sys/class/block/" + n)
        parent = os.path.basename(os.path.dirname(p))
        out.add(parent if os.path.exists("/sys/block/%s/%s" % (parent, n)) else n)
    return out


def disk_static(name):
    if name in _disk:
        return _disk[name]
    b = "/sys/block/" + name
    rot = _r(b + "/queue/rotational") == "1"
    path = os.path.realpath(b)
    if name.startswith("nvme"):
        kind = "SSD(NVMe)"
    elif rot:
        kind = "HDD"
    elif "/usb" in path:
        kind = tr("이동식(USB)")
    elif name.startswith("mmcblk"):
        kind = "SD/eMMC"
    else:
        kind = "SSD"
    model = _r(b + "/device/model") or _r(b + "/device/name")
    cap = _int(b + "/size") * 512
    _disk[name] = {"kind": kind, "model": model or name, "cap": cap}
    return _disk[name]


def disk_mounts():
    """disk name -> (mount points, formatted bytes, holds '/', holds swap). Cheap enough for every 5 s."""
    res = {}
    try:
        with open("/proc/self/mounts") as f:
            for line in f:
                dev, mnt, fs = line.split()[:3]
                if not dev.startswith("/dev/"):
                    continue
                mnt = mnt.replace("\\040", " ")
                for d in _parent_disks(dev):
                    r = res.setdefault(d, [[], 0, False, False, set()])
                    if dev in r[4]:
                        continue                      # btrfs subvolumes: the same device mounted again
                    r[4].add(dev)
                    r[0].append(mnt)
                    try:
                        st = os.statvfs(mnt)
                        r[1] += st.f_blocks * st.f_frsize
                    except OSError:
                        pass
                    if mnt == "/":
                        r[2] = True
    except OSError:
        pass
    try:
        with open("/proc/swaps") as f:
            for line in list(f)[1:]:
                dev = line.split()[0]
                if dev.startswith("/dev/") and not os.path.basename(dev).startswith("zram"):
                    for d in _parent_disks(dev):
                        res.setdefault(d, [[], 0, False, False, set()])[3] = True
    except OSError:
        pass
    return res


# ---------------------------------------------------------------- network
_nic = {}


def nic_static(name):
    if name in _nic:
        return _nic[name]
    idx = _r("/sys/class/net/%s/ifindex" % name)
    u = _udev("n" + idx) if idx else {}
    model = u.get("ID_MODEL_FROM_DATABASE", "")
    vendor = u.get("ID_VENDOR_FROM_DATABASE", "")
    if not model:
        dev = os.path.realpath("/sys/class/net/%s/device" % name)
        if "/pci" in dev:
            model = _pci_name(os.path.basename(dev))
    elif vendor and not model.lower().startswith(vendor.split()[0].lower()):
        model = "%s %s" % (vendor.split(",")[0].replace(" Corporation", "").replace(" Semiconductor Co., Ltd.", ""), model)
    drv = os.path.basename(os.path.realpath("/sys/class/net/%s/device/driver" % name)) if os.path.exists(
        "/sys/class/net/%s/device/driver" % name) else ""
    _nic[name] = {"model": model or name, "driver": drv, "mac": _r("/sys/class/net/%s/address" % name)}
    return _nic[name]


def nic_addrs(name):
    """(IPv4, IPv6) of an interface; the global IPv6 address first (as Windows shows it)."""
    v4 = v6 = ""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            import fcntl
            # 어려운 부분: 커널에 직접 물어봐요(ioctl SIOCGIFADDR). 돌려받은 바이트의 20~23번째가 IPv4 주소예요
            r = fcntl.ioctl(s.fileno(), 0x8915, struct.pack("256s", name.encode()[:15]))   # SIOCGIFADDR
            v4 = socket.inet_ntoa(r[20:24])
        finally:
            s.close()
    except OSError:
        pass
    best = None
    try:
        with open("/proc/net/if_inet6") as f:
            for line in f:
                f6 = line.split()
                if len(f6) >= 6 and f6[5] == name:
                    a = ":".join(f6[0][i:i + 4] for i in range(0, 32, 4))
                    a = socket.inet_ntop(socket.AF_INET6, socket.inet_pton(socket.AF_INET6, a))
                    scope = int(f6[3], 16)
                    flags = int(f6[4], 16)
                    rank = (scope != 0, bool(flags & 0x01))   # global, then not temporary
                    if best is None or rank < best[0]:
                        best = (rank, a)
    except (OSError, ValueError):
        pass
    if best:
        v6 = best[1]
    return v4, v6


# 주의(성능): 이걸 바꾸면 느려져요 — iw 프로그램을 실행해요. main.py 가 5초에 한 번만 부르니(_addr_t) 더 자주 부르지 마세요
def wifi_ssid(name):
    """SSID of a Wi-Fi link (`iw dev X link`; called every few seconds at most): empty when unknown."""
    try:
        out = subprocess.run(["iw", "dev", name, "link"], capture_output=True, text=True, timeout=2).stdout
        for line in out.splitlines():
            line = line.strip()
            if line.startswith("SSID:"):
                return line[5:].strip()
    except (OSError, subprocess.SubprocessError):
        pass
    return ""


# ---------------------------------------------------------------- GPUs
_gpus = None


def gpus():
    """One entry per graphics device: name, driver, PCI address, sysfs path."""
    global _gpus
    if _gpus is not None:
        return _gpus
    res, seen = [], set()
    base = "/sys/class/drm"
    try:
        cards = sorted((c for c in os.listdir(base) if c.startswith("card") and c[4:].isdigit()), key=lambda c: int(c[4:]))
    except OSError:
        cards = []
    for c in cards:
        dev = os.path.realpath("%s/%s/device" % (base, c))
        addr = os.path.basename(dev)
        if addr in seen:
            continue
        seen.add(addr)
        drv = os.path.basename(os.path.realpath(dev + "/driver")) if os.path.exists(dev + "/driver") else ""
        # A GPU without a working driver is left out (round 19, real PC): no driver bound, only the firmware
        # framebuffer, or nouveau, which reports no load, clocks or memory on current NVIDIA cards (the live
        # session runs on it until delay-gpu-setup installs the NVIDIA driver). It shows once the driver is in.
        if drv in ("simpledrm", "efifb", "vkms", "nouveau", ""):
            continue
        name = _pci_name(addr) if addr.count(":") == 2 else ""
        if not name:
            name = {"virtio_gpu": "Virtio GPU", "vmwgfx": "VMware SVGA", "qxl": "QXL", "bochs-drm": "Bochs",
                    "simpledrm": tr("기본 디스플레이 어댑터")}.get(drv, drv or c)
        ver = ""
        if drv == "nvidia":
            ver = _r("/sys/module/nvidia/version")
        elif drv in ("amdgpu", "i915", "xe", "radeon"):
            ver = tr("%s (커널 %s)") % (drv, os.uname().release.split("-")[0])
        res.append({"card": c, "dev": dev, "addr": addr, "name": name, "driver": drv, "version": ver,
                    "loc": _pci_loc(addr) if addr.count(":") == 2 else ""})
    # the GPU that runs the desktop first is not known here; dedicated cards (most VRAM) after integrated ones
    _gpus = res
    return res


def _hwmon_temp(dev):
    try:
        for h in os.listdir(dev + "/hwmon"):
            t = _int("%s/hwmon/%s/temp1_input" % (dev, h), -1)
            if t > 0:
                return t / 1000.0
    except OSError:
        pass
    return None


def gpu_live_sysfs(g):
    """amdgpu (and others with the same files): busy %, dedicated and shared memory, temperature."""
    dev = g["dev"]
    busy = _int(dev + "/gpu_busy_percent", -1)
    vu, vt = _int(dev + "/mem_info_vram_used", -1), _int(dev + "/mem_info_vram_total", -1)
    gu, gt = _int(dev + "/mem_info_gtt_used", -1), _int(dev + "/mem_info_gtt_total", -1)
    return {"busy": busy if busy >= 0 else None,
            "vram": (vu, vt) if vt > 0 else None, "gtt": (gu, gt) if gt > 0 else None,
            "temp": _hwmon_temp(dev)}


class NvSmi:
    """`nvidia-smi --query-gpu ... -lms 2000`: one process, a line per GPU every 2 s, read by a thread (never by
    the GUI thread). Only while the 성능 page is shown in a visible window; not started without nvidia-smi."""

    def __init__(self):
        self.proc = None
        self.data = {}            # pci bus id (lower case, 0000:01:00.0) -> dict
        self.lock = threading.Lock()

    def start(self):
        # self.proc 의 뜻: None = 안 띄움, False = nvidia-smi 가 없어서 포기함, 그 밖 = 돌고 있는 프로세스
        if self.proc is False:                     # no nvidia-smi (or it could not start): not tried again
            return
        if self.proc is not None and self.proc.poll() is None:
            return
        try:
            self.proc = subprocess.Popen(
                ["nvidia-smi", "--query-gpu=pci.bus_id,utilization.gpu,memory.used,memory.total,temperature.gpu,driver_version,"
                 "power.draw,fan.speed,clocks.gr,clocks.mem", "--format=csv,noheader,nounits", "-lms", "2000"],
                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        except OSError:
            self.proc = False
            return
        threading.Thread(target=self._read, args=(self.proc,), daemon=True).start()

    def _read(self, p):
        for line in p.stdout:
            f = [x.strip() for x in line.split(",")]
            if len(f) < 6:
                continue
            bus = f[0].lower()
            if bus.count(":") == 2 and len(bus.split(":")[0]) == 8:
                bus = bus[4:]                          # 00000000:01:00.0 -> 0000:01:00.0
            try:
                d = {"busy": int(f[1]), "vram": (int(f[2]) * 1048576, int(f[3]) * 1048576),
                     "temp": float(f[4]), "version": f[5]}
            except ValueError:
                continue
            # "[N/A]" on laptops (no fan, no power reading): left out, not 0
            for k, i, cast in (("power", 6, float), ("fanpct", 7, int), ("sclk", 8, int), ("mclk", 9, int)):
                try:
                    d[k] = cast(float(f[i]))
                except (ValueError, IndexError):
                    pass
            if not 0 < d["temp"] <= 150:
                del d["temp"]
            with self.lock:
                self.data[bus] = d

    def get(self, addr):
        with self.lock:
            return self.data.get(addr.lower())

    def stop(self):
        p, self.proc = self.proc, None
        if p:
            try:
                p.terminate()
            except OSError:
                pass


nvsmi = NvSmi()
