# 하는 일: 온도, 팬, 전압, 전력, CPU 클럭, 배터리 값을 /sys 에서 읽어요 (관리자 권한 없이).
# 부르는 곳: taskmanager/main.py 의 Backend._sample_perf() 등 (lazy("sensors"): 성능 페이지에서만), hwinfo.py 의 mem_static() (dmi_memory).
"""Hardware sensors for 성능 and 센서 (temperatures, fans, voltages, power, clocks, battery).

Pure Python, no Qt, no root: everything is read from sysfs as the logged-in user.
  - hwmon chips (/sys/class/hwmon): coretemp, k10temp / zenpower, amdgpu, nvme, drivetemp, nct67xx / it87, acpitz ...
  - CPU clocks: /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq
  - CPU package power: RAPL energy_uj (delta between two reads). Root-only unless
    /usr/lib/udev/rules.d/70-delay-rapl.rules gave it to the group wheel and the user is in it.
  - GPUs: amdgpu (gpu_busy_percent, VRAM, pp_dpm_sclk / pp_dpm_mclk), Intel i915 / xe (GT frequency)
  - batteries: /sys/class/power_supply/BAT*
Every path is under `root` (default "/"), so the module can be tested against a fake sysfs tree.
Values that cannot be right (a temperature <= 0 or > 150 °C, 0 V, a fan at 0 RPM on a header without PWM) are
dropped: a missing sensor must never show as 0 °C.
"""
import os
import time

TEMP_MIN, TEMP_MAX = 0.0, 150.0
WARM, HOT = 80.0, 90.0


def _rd(path, n=4096):
    try:
        with open(path, "rb") as f:
            return f.read(n).decode("utf-8", "replace").strip()
    except (OSError, ValueError):
        return ""


def _num(path):
    """int value of a sysfs file, None when missing / unreadable / not a number."""
    s = _rd(path, 64)
    try:
        return int(s)
    except ValueError:
        return None


def _ls(path):
    try:
        return sorted(os.listdir(path))
    except OSError:
        return []


def _natkey(s):
    """temp2 < temp10, cpu2 < cpu10."""
    out, num = [], ""
    for ch in s:
        if ch.isdigit():
            num += ch
        else:
            if num:
                out.append((1, int(num), ""))
                num = ""
            out.append((0, 0, ch))
    if num:
        out.append((1, int(num), ""))
    return out


def use_fahrenheit(env=None):
    """°F for a US locale: LC_ALL, then LC_MEASUREMENT, then LANG (POSIX order) is en_US."""
    env = os.environ if env is None else env
    for k in ("LC_ALL", "LC_MEASUREMENT", "LANG"):
        v = env.get(k, "")
        if v:
            return v.split(".")[0].split("@")[0] == "en_US"
    return False


def fmt_temp(c, fahrenheit=False):
    if c is None:
        return ""
    if fahrenheit:
        return "%d °F" % round(c * 9 / 5 + 32)
    return "%d °C" % round(c)


def level(c, crit=None):
    """'hot' (> 90 °C or at the chip's own critical point), 'warm' (> 80 °C) or 'normal'."""
    if c is None:
        return "normal"
    if c > HOT or (crit and c >= crit):
        return "hot"
    if c > WARM:
        return "warm"
    return "normal"


def fmt_value(kind, v, fahrenheit=False):
    if v is None:
        return ""
    if kind == "temp":
        return fmt_temp(v, fahrenheit)
    if kind == "fan":
        return "%d RPM" % v
    if kind == "pwm":
        return "%d%%" % v
    if kind == "in":
        return "%.3f V" % v
    if kind == "power":
        return "%.1f W" % v
    if kind == "freq":
        return ("%.2f GHz" % (v / 1000.0)) if v >= 1000 else "%d MHz" % v
    if kind == "curr":
        return "%.2f A" % v
    return str(v)


# hwmon file prefix -> (kind, divisor to the shown unit)
_KINDS = {"temp": ("temp", 1000.0), "fan": ("fan", 1.0), "in": ("in", 1000.0), "power": ("power", 1e6),
          "freq": ("freq", 1e6), "curr": ("curr", 1000.0)}
_CPU_CHIPS = ("coretemp", "k10temp", "zenpower", "cpu_thermal", "soc_thermal")
_ORDER = {"temp": 0, "fan": 1, "power": 2, "curr": 3, "in": 4, "freq": 5}


class Sensors:
    def __init__(self, root="/", clock=time.monotonic):
        self.root = root.rstrip("/")
        self.clock = clock
        self._chips = None          # [(hwmon dir, name, device realpath)]
        self._scan_t = -1e9
        self._mm = {}               # sensor id -> [min, max] since the window opened
        self._rapl = None           # (time, energy_uj) of the previous read
        self._rapl_path = None      # False: not readable
        self._disk_map = None

    def p(self, path):
        return self.root + path

    # ------------------------------------------------------------ hwmon
    def _scan(self):
        now = self.clock()
        # 주의(성능): 이걸 바꾸면 느려져요 — 센서 칩 목록은 60초에 한 번만 다시 찾아요. 매번 찾으면 1초마다 폴더를 수십 개 훑어요
        if self._chips is not None and now - self._scan_t < 60:
            return self._chips
        self._scan_t = now
        chips = []
        base = self.p("/sys/class/hwmon")
        for h in sorted(_ls(base), key=_natkey):
            d = os.path.join(base, h)
            name = _rd(d + "/name", 128)
            if not name:
                continue
            dev = os.path.realpath(d + "/device") if os.path.exists(d + "/device") else ""
            files = _ls(d)
            # older drivers keep the inputs in hwmonN/device/
            if not any(f.endswith("_input") for f in files) and dev:
                d, files = d + "/device", _ls(d + "/device")
            chips.append((d, h, name, dev, files))
        self._chips = chips
        self._disk_map = None
        return chips

    def _chip_sensors(self, d, hid, files):
        out = []
        fs = set(files)
        # temperatures first, then fans, power, voltages, clocks (each in sensor order)
        for f in sorted(fs, key=lambda f: (_ORDER.get(f.split("_")[0].rstrip("0123456789"), 9), _natkey(f))):
            if not f.endswith("_input") and not (f.startswith("power") and f.endswith("_average")):
                continue
            stem = f.rsplit("_", 1)[0]                          # temp1, fan2, power1
            prefix = stem.rstrip("0123456789")
            if prefix not in _KINDS:
                continue
            if prefix == "power" and f.endswith("_input") and stem + "_average" in fs:
                continue                                        # amdgpu: one power figure (average wins)
            kind, div = _KINDS[prefix]
            raw = _num(os.path.join(d, f))
            if raw is None:
                continue
            v = raw / div
            idx = stem[len(prefix):]
            # 말이 안 되는 값은 버려요: 없는 센서가 0 °C 로 보이는 것보다 아예 안 보이는 게 나아요
            if kind == "temp" and not (TEMP_MIN < v <= TEMP_MAX):
                continue
            if kind == "fan" and (v < 0 or v > 30000 or (v == 0 and "pwm" + idx not in fs)):
                continue
            if kind == "in" and v <= 0:
                continue
            if kind == "power" and (v < 0 or v > 5000):
                continue
            label = _rd(os.path.join(d, stem + "_label"), 128) or stem
            crit = None
            if kind == "temp":
                c = _num(os.path.join(d, stem + "_crit"))
                if c is not None and TEMP_MIN < c / 1000.0 <= TEMP_MAX:
                    crit = c / 1000.0
            s = {"id": "%s/%s" % (hid, stem), "kind": kind,
                 "label": label, "value": v, "crit": crit}
            if kind == "fan" and "pwm" + idx in fs:
                pw = _num(os.path.join(d, "pwm" + idx))
                if pw is not None and 0 <= pw <= 255:
                    s["pwm"] = round(pw * 100 / 255)
            out.append(s)
        return out

    # ------------------------------------------------------------ disks: hwmon device -> block device
    def _disks(self):
        if self._disk_map is not None:
            return self._disk_map
        m = {}
        for b in _ls(self.p("/sys/block")):
            dl = self.p("/sys/block/%s/device" % b)
            if os.path.exists(dl):
                m.setdefault(os.path.realpath(dl), b)
        self._disk_map = m
        return m

    def _disk_of(self, name, dev):
        if not dev:
            return None
        m = self._disks()
        if dev in m:
            return m[dev]
        base = os.path.basename(dev)
        if name == "nvme" and base.startswith("nvme"):        # nvme0 -> nvme0n1 (multipath: no device link)
            for b in sorted(m.values()):
                if b.startswith(base + "n"):
                    return b
        for b in _ls(dev + "/block"):                          # drivetemp: scsi device -> block/sda
            return b
        return None

    # ------------------------------------------------------------ CPU
    def cpu_freqs(self):
        """MHz of each logical CPU, in CPU order (empty without cpufreq, as in most VMs)."""
        base = self.p("/sys/devices/system/cpu")
        out = []
        for c in sorted((c for c in _ls(base) if c.startswith("cpu") and c[3:].isdigit()), key=_natkey):
            v = _num("%s/%s/cpufreq/scaling_cur_freq" % (base, c))
            if v:
                out.append((c, v / 1000.0))
        return out

    def cpu_power(self):
        """Package power in W from RAPL (None when not readable or on the first read)."""
        if self._rapl_path is False:
            return None
        if self._rapl_path is None:
            path = self.p("/sys/class/powercap/intel-rapl:0/energy_uj")
            self._rapl_path = path if _num(path) is not None else False
            if self._rapl_path is False:
                return None
        # 어려운 부분: RAPL 은 지금까지 쓴 에너지(µJ)만 알려 줘요. 두 번 읽은 차이를 지난 시간으로 나눠서 W 를 구해요
        e = _num(self._rapl_path)
        if e is None:
            self._rapl_path = False
            return None
        now = self.clock()
        prev, self._rapl = self._rapl, (now, e)
        if prev is None or now - prev[0] <= 0.05:
            return None
        de = e - prev[1]
        if de < 0:                                             # the counter wrapped
            rng = _num(os.path.dirname(self._rapl_path) + "/max_energy_range_uj")
            if not rng:
                return None
            de += rng
        w = de / 1e6 / (now - prev[0])
        return w if 0 <= w < 2000 else None

    # ------------------------------------------------------------ GPUs (sysfs side; NVIDIA comes from nvidia-smi)
    @staticmethod
    def _dpm_current(path):
        """'1: 1800Mhz *' -> 1800."""
        for line in _rd(path, 2048).splitlines():
            if line.rstrip().endswith("*"):
                v = line.split(":", 1)[-1].strip().rstrip("*").strip().lower()
                v = v.replace("mhz", "").strip()
                try:
                    return int(float(v))
                except ValueError:
                    return None
        return None

    def gpu_extra(self):
        """PCI address -> busy, VRAM (bytes), core / memory clock (MHz) of amdgpu, Intel and others in sysfs."""
        out = {}
        base = self.p("/sys/class/drm")
        for c in _ls(base):
            if not (c.startswith("card") and c[4:].isdigit()):
                continue
            card = os.path.join(base, c)
            dev = os.path.realpath(card + "/device")
            addr = os.path.basename(dev)
            if addr in out:
                continue
            g = {}
            busy = _num(dev + "/gpu_busy_percent")
            if busy is not None and 0 <= busy <= 100:
                g["busy"] = busy
            vu, vt = _num(dev + "/mem_info_vram_used"), _num(dev + "/mem_info_vram_total")
            if vt:
                g["vram"] = (vu or 0, vt)
            s = self._dpm_current(dev + "/pp_dpm_sclk")
            if s:
                g["sclk"] = s
            m = self._dpm_current(dev + "/pp_dpm_mclk")
            if m:
                g["mclk"] = m
            for f in (card + "/gt_cur_freq_mhz", card + "/gt/gt0/rps_cur_freq_mhz",
                      dev + "/tile0/gt0/freq0/cur_freq"):          # i915, i915 (per GT), xe
                v = _num(f)
                if v:
                    g["sclk"] = v
                    break
            if g:
                out[addr] = g
        return out

    # ------------------------------------------------------------ batteries
    def batteries(self):
        out = []
        base = self.p("/sys/class/power_supply")
        for b in _ls(base):
            d = os.path.join(base, b)
            if not b.startswith("BAT") and _rd(d + "/type", 32) != "Battery":
                continue
            if _rd(d + "/scope", 32) == "Device":                  # a mouse or headset battery
                continue
            if _rd(d + "/present", 8) == "0":
                continue
            st = _rd(d + "/status", 32) or "Unknown"
            cap = _num(d + "/capacity")
            pw = _num(d + "/power_now")
            cur, volt = _num(d + "/current_now"), _num(d + "/voltage_now")
            watts = None
            if pw is not None:
                watts = abs(pw) / 1e6
            elif cur is not None and volt:
                watts = abs(cur) * volt / 1e12
            # energy (µWh) or charge (µAh): what is left, full now, full when new
            now, full, design, rate = None, None, None, None
            if _num(d + "/energy_full") is not None:
                now, full, design = _num(d + "/energy_now"), _num(d + "/energy_full"), _num(d + "/energy_full_design")
                rate = abs(pw) if pw is not None else (abs(cur) * volt / 1e6 if cur is not None and volt else None)
            elif _num(d + "/charge_full") is not None:
                now, full, design = _num(d + "/charge_now"), _num(d + "/charge_full"), _num(d + "/charge_full_design")
                rate = abs(cur) if cur is not None else None
            if cap is None and now is not None and full:
                cap = round(now * 100 / full)
            health = round(full * 100 / design) if full and design else None
            left = None                                            # minutes
            if rate and now is not None:
                if st == "Discharging":
                    left = int(now / rate * 60)
                elif st == "Charging" and full:
                    left = int(max(0, full - now) / rate * 60)
            if left is not None and left > 72 * 60:
                left = None
            out.append({"name": b, "capacity": cap, "status": st, "watts": watts, "health": health,
                        "left": left, "full": full, "design": design,
                        "unit": "Wh" if _num(d + "/energy_full") is not None else "Ah",
                        "model": " ".join(x for x in (_rd(d + "/manufacturer", 64), _rd(d + "/model_name", 64)) if x),
                        "tech": _rd(d + "/technology", 32)})
        return out

    # ------------------------------------------------------------ everything
    def read(self):
        """One sample of every sensor. Returns
          chips:   [{name, title, sensors: [{id, kind, label, value, crit, min, max, pwm?}]}]  (empty in a VM)
          cpu:     {temp, power, freqs: [(cpu, MHz)]}
          gpus:    PCI address -> {temp, hotspot, memtemp, fan, fanpct, power, busy, vram, sclk, mclk}
          disks:   block device -> °C
          batteries: [...] (see batteries())"""
        chips = []
        cpu = {"temp": None, "power": None, "freqs": self.cpu_freqs()}
        gpus = self.gpu_extra()
        disks = {}
        raw = self._scan()
        names = [c[2] for c in raw]
        for d, hid, name, dev, files in raw:
            ss = self._chip_sensors(d, hid, files)
            if not ss:
                continue
            title = name
            if names.count(name) > 1 and dev:
                title = "%s (%s)" % (name, os.path.basename(dev))
            temps = [s for s in ss if s["kind"] == "temp"]
            by_label = {s["label"].lower(): s["value"] for s in temps}
            if name in _CPU_CHIPS and temps:
                t = None
                if name == "coretemp":
                    t = next((v for k, v in by_label.items() if k.startswith("package id")), None)
                    if t is None:
                        t = max(s["value"] for s in temps)
                elif name in ("k10temp", "zenpower"):
                    t = by_label.get("tdie", by_label.get("tctl"))
                    if t is None:
                        t = temps[0]["value"]
                else:
                    t = temps[0]["value"]
                if cpu["temp"] is None or t > cpu["temp"]:
                    cpu["temp"] = t
            elif name in ("amdgpu", "radeon", "nouveau", "i915", "xe") and dev:
                g = gpus.setdefault(os.path.basename(dev), {})
                if "edge" in by_label or temps:
                    g["temp"] = by_label.get("edge", temps[0]["value"] if temps else None)
                if "junction" in by_label:
                    g["hotspot"] = by_label["junction"]
                if "mem" in by_label:
                    g["memtemp"] = by_label["mem"]
                fan = next((s for s in ss if s["kind"] == "fan"), None)
                if fan:
                    g["fan"] = fan["value"]
                    if "pwm" in fan:
                        g["fanpct"] = fan["pwm"]
                pw = next((s for s in ss if s["kind"] == "power"), None)
                if pw:
                    g["power"] = pw["value"]
            elif name in ("nvme", "drivetemp") and temps:
                b = self._disk_of(name, dev)
                if b:
                    # nvme: "Composite" is the drive's own figure
                    disks[b] = by_label.get("composite", temps[0]["value"])
                    title = "%s (%s)" % (name, b)
            for s in ss:
                mm = self._mm.get(s["id"])
                if mm is None:
                    mm = self._mm[s["id"]] = [s["value"], s["value"]]
                else:
                    mm[0], mm[1] = min(mm[0], s["value"]), max(mm[1], s["value"])
                s["min"], s["max"] = mm
            chips.append({"name": name, "title": title, "sensors": ss})
        cpu["power"] = self.cpu_power()
        return {"chips": chips, "cpu": cpu, "gpus": gpus, "disks": disks, "batteries": self.batteries()}

    def track(self, sid, v):
        """min / max of a value that does not come from hwmon (NVIDIA, CPU clocks, RAPL)."""
        mm = self._mm.get(sid)
        if mm is None:
            mm = self._mm[sid] = [v, v]
        else:
            mm[0], mm[1] = min(mm[0], v), max(mm[1], v)
        return mm


def dmi_memory(root="/"):
    """RAM speed and slots from /var/cache/delayos/dmi-memory (`dmidecode -t 17` text, written by root; nothing
    writes it yet). {} when it is missing."""
    txt = _rd(root.rstrip("/") + "/var/cache/delayos/dmi-memory", 1 << 20)
    if not txt:
        return {}
    slots = used = speed = 0
    mtype = ""
    for block in txt.split("Memory Device")[1:]:
        slots += 1
        kv = {}
        for line in block.splitlines():
            k, sep, v = line.strip().partition(":")
            if sep:
                kv[k.strip()] = v.strip()
        size = kv.get("Size", "")
        if not size or size.startswith(("No Module", "Not Installed", "0")):
            continue
        used += 1
        for k in ("Configured Memory Speed", "Configured Clock Speed", "Speed"):
            try:
                speed = max(speed, int(kv.get(k, "").split()[0]))
                break
            except (ValueError, IndexError):
                continue
        if kv.get("Type", "") not in ("", "Unknown", "Other"):
            mtype = kv["Type"]
    return {"slots": slots, "slotsUsed": used, "speed": speed, "type": mtype} if slots else {}
