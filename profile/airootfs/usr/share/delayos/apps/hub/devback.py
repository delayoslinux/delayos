"""Delay Hub (org.delayos.Hub) backend: 기기 page (mice, keyboards, headsets). sys.call("devback.<fn>", ...).

What is real and where it comes from:
  - the devices: /sys/class/input (+ the udev database /run/udev/data, readable by users), grouped by the USB /
    Bluetooth device they belong to; a gaming mouse's extra keyboard interface stays part of the mouse.
  - polling rate as the device asks for it: the HID IN endpoint's interval in sysfs (ep_8x/interval: "125us" = 8000 Hz).
  - polling rate as measured: devback.measure() reads the mouse's /dev/input/eventN for a few seconds (the DelayOS
    user is in the group "input") and takes the median time between reports while it moves.
  - battery: /sys/class/power_supply entries of scope Device that sit under the same USB / HID device.
  - mouse DPI, DPI stages and report rate on the device itself: libratbag (ratbagd over D-Bus, through ratbagctl);
    a mouse libratbag does not know is shown without those controls (we never pretend).
  - pointer speed and flat acceleration: KWin's libinput device over D-Bus (org.kde.KWin.InputDevice); KWin keeps
    them in kcminputrc itself.
  - keyboard repeat delay / rate: kcminputrc [Keyboard], written with --notify (KWin applies it at once).
  - headsets: HeadsetControl (battery, sidetone, lights, equalizer preset, auto-off) for the models it supports.
DELAY_HUB_FAKE=1: three sample devices (UI work outside DelayOS)."""
import json
import os
import re
import select
import struct
import subprocess
import time

FAKE = os.environ.get("DELAY_HUB_FAKE") == "1"
try:
    from i18n import tr
except Exception:                  # noqa
    def tr(s):
        return s


def _r(path, n=4096):
    try:
        with open(path, "rb") as f:
            return f.read(n).decode("utf-8", "replace").strip()
    except (OSError, ValueError):
        return ""


def _run(argv, timeout=6):
    try:
        p = subprocess.run(argv, capture_output=True, text=True, timeout=timeout, env=dict(os.environ, LC_ALL="C"))
        return p.returncode, p.stdout.strip(), p.stderr.strip()
    except (OSError, subprocess.SubprocessError) as e:
        return 127, "", str(e)


def _udev(dev_t):
    d = {}
    try:
        with open("/run/udev/data/" + dev_t, encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("E:"):
                    k, _, v = line[2:].rstrip("\n").partition("=")
                    d[k] = v
    except OSError:
        pass
    return d


def _usb_root(path):
    """The USB device directory (the one with idVendor) above a sysfs path, or None."""
    p = os.path.realpath(path)
    while p and p != "/":
        if os.path.exists(p + "/idVendor") and os.path.exists(p + "/bDeviceClass"):
            return p
        p = os.path.dirname(p)
    return None


def _interval_hz(s):
    """'125us' -> 8000, '1ms' -> 1000, '8ms' -> 125."""
    m = re.match(r"^\s*([\d.]+)\s*(us|ms)\s*$", s or "")
    if not m:
        return 0
    us = float(m.group(1)) * (1000 if m.group(2) == "ms" else 1)
    return round(1e6 / us) if us > 0 else 0


def _usb_poll(usb):
    """Fastest HID IN endpoint interval of the device, as Hz (what the device asks the host for)."""
    best = 0
    try:
        for itf in os.listdir(usb):
            ip = os.path.join(usb, itf)
            if ":" not in itf or _r(ip + "/bInterfaceClass") != "03":
                continue
            for ep in os.listdir(ip):
                if ep.startswith("ep_8"):                     # IN endpoints: 0x81, 0x82 ...
                    best = max(best, _interval_hz(_r(os.path.join(ip, ep, "interval"))))
    except OSError:
        pass
    return best


def _battery_for(paths):
    """(percent, charging) of a device battery under any of these sysfs paths."""
    base = "/sys/class/power_supply"
    try:
        names = os.listdir(base)
    except OSError:
        return None
    for b in names:
        d = os.path.join(base, b)
        if _r(d + "/scope") != "Device":
            continue
        real = os.path.realpath(d)
        if any(p and real.startswith(p + "/") for p in paths):
            cap = _r(d + "/capacity")
            if cap.isdigit():
                return {"level": int(cap), "charging": _r(d + "/status") == "Charging"}
            lvl = _r(d + "/capacity_level")
            if lvl:
                return {"level": {"Full": 100, "High": 80, "Normal": 55, "Low": 20, "Critical": 5}.get(lvl, 50), "charging": _r(d + "/status") == "Charging", "rough": True}
    return None


_SKIP = re.compile(r"(Power Button|Sleep Button|Video Bus|PC Speaker|HDA |HD-Audio|Lid Switch|WMI|Consumer Control$|System Control$|"
                   r"ydotool|uinput|virtual|Virtual|DelayOS|Delay |gamepad|Gamepad|Controller|Xbox|DualSense|Wacom|Touchscreen)")


def _input_devices():
    """{group key: {...}} for every keyboard / mouse input node that belongs to real hardware."""
    groups = {}
    base = "/sys/class/input"
    try:
        nodes = sorted(n for n in os.listdir(base) if n.startswith("event"))
    except OSError:
        return groups
    for ev in nodes:
        sp = os.path.join(base, ev)
        dev = os.path.realpath(sp + "/device")
        name = _r(dev + "/name")
        if not name or _SKIP.search(name):
            continue
        dev_t = _r(sp + "/dev")                      # "13:68"
        u = _udev("c" + dev_t) if dev_t else {}
        mouse = u.get("ID_INPUT_MOUSE") == "1"
        kbd = u.get("ID_INPUT_KEYBOARD") == "1"
        touchpad = u.get("ID_INPUT_TOUCHPAD") == "1"
        if not (mouse or kbd or touchpad):
            continue
        bus = _r(dev + "/id/bustype")
        vid, pid = _r(dev + "/id/vendor"), _r(dev + "/id/product")
        usb = _usb_root(dev) if bus == "0003" else None
        key = usb or ("bt:" + _r(dev + "/uniq") if bus == "0005" else dev)
        g = groups.setdefault(key, {"names": [], "events": [], "mouse": [], "kbd": [], "touchpad": [], "bus": bus, "vid": vid, "pid": pid,
                                    "usb": usb, "paths": set()})
        g["names"].append(name)
        g["events"].append(ev)
        g["paths"].add(os.path.dirname(dev))
        if usb:
            g["paths"].add(usb)
        (g["touchpad"] if touchpad else g["mouse"] if mouse else g["kbd"]).append(ev)
    return groups


def _product(g):
    if g["usb"]:
        man, prod = _r(g["usb"] + "/manufacturer"), _r(g["usb"] + "/product")
        if prod:
            if man and not prod.lower().startswith(man.split()[0].lower()) and len(man) < 24:
                return man.strip(), prod.strip()
            return man.strip(), prod.strip()
    n = min(g["names"], key=len)
    for suf in (" Mouse", " Keyboard", " Consumer Control", " System Control"):
        if n.endswith(suf) and len(n) > len(suf) + 3 and n[:-len(suf)] in " ".join(g["names"]):
            n = n[:-len(suf)]
    return "", n


def _kind(g):
    allnames = " ".join(g["names"]).lower()
    if g["touchpad"] and not g["mouse"]:
        return "touchpad"
    if g["mouse"] and g["kbd"]:
        # a gaming mouse has a keyboard interface for its macro keys; a keyboard can have a mouse one (knob, trackpoint)
        return "kbd" if "keyboard" in allnames and "mouse" not in allnames else "mouse"
    return "mouse" if g["mouse"] else "kbd"


# ---------------------------------------------------------------- libratbag (ratbagctl)
_ratbag_cache = {"t": 0, "list": None}


def _ratbag_list():
    now = time.monotonic()
    if _ratbag_cache["list"] is not None and now - _ratbag_cache["t"] < 20:
        return _ratbag_cache["list"]
    out = []
    rc, o, _e = _run(["ratbagctl", "list"], 8)
    if rc == 0:
        for line in o.splitlines():
            if ":" in line:
                k, _, n = line.partition(":")
                out.append((k.strip(), n.strip()))
    _ratbag_cache.update(t=now, list=out)
    return out


def _ratbag_for(name, vid, pid):
    for key, rname in _ratbag_list():
        rc, o, _e = _run(["ratbagctl", key, "info"], 6)
        if rc == 0 and ("usb:%s:%s" % (vid, pid)).lower() in o.lower():
            return key
    for key, rname in _ratbag_list():
        if rname and (rname.lower() in name.lower() or name.lower() in rname.lower()):
            return key
    return None


def _ratbag_state(key):
    rc, o, _e = _run(["ratbagctl", key, "info"], 6)
    if rc != 0:
        return None
    st = {"key": key, "rate": 0, "rates": [], "dpis": [], "dpiList": [], "active": 0, "buttons": 0}
    prof_active = False
    for line in o.splitlines():
        s = line.strip()
        if s.startswith("Number of Buttons:"):
            st["buttons"] = int(s.split(":")[1]) if s.split(":")[1].strip().isdigit() else 0
        if s.startswith("Profile "):
            prof_active = "(active)" in s
            continue
        if not prof_active:
            continue
        m = re.match(r"Report Rate:\s*(\d+)", s)
        if m:
            st["rate"] = int(m.group(1))
        m = re.match(r"(\d+):\s*(\d+)(?:x\d+)?dpi(.*)", s)
        if m:
            st["dpis"].append(int(m.group(2)))
            if "(active)" in m.group(3):
                st["active"] = int(m.group(1))
    rc, o, _e = _run(["ratbagctl", key, "rate", "get-all"], 6)
    if rc == 0:
        st["rates"] = sorted({int(x) for x in re.findall(r"\d+", o)})
    rc, o, _e = _run(["ratbagctl", key, "dpi", "get-all"], 6)
    if rc == 0:
        st["dpiList"] = sorted({int(x) for x in re.findall(r"(\d+)dpi", o)})
    return st


# ---------------------------------------------------------------- KWin input devices (pointer speed, flat acceleration)
def _kwin_prop(ev, prop):
    rc, o, _e = _run(["busctl", "--user", "--json=short", "get-property", "org.kde.KWin", "/org/kde/KWin/InputDevice/" + ev,
                      "org.kde.KWin.InputDevice", prop], 3)
    if rc != 0:
        return None
    try:
        return json.loads(o).get("data")
    except ValueError:
        return None


def _kwin_set(ev, prop, sig, value):
    v = ("true" if value else "false") if sig == "b" else str(value)
    rc, _o, e = _run(["busctl", "--user", "set-property", "org.kde.KWin", "/org/kde/KWin/InputDevice/" + ev,
                      "org.kde.KWin.InputDevice", prop, sig, v], 4)
    return rc == 0


# ---------------------------------------------------------------- HeadsetControl
def _headsets():
    rc, o, _e = _run(["headsetcontrol", "-o", "json"], 6)
    if rc not in (0, 1) or not o:
        return []
    try:
        j = json.loads(o[o.index("{"):])
    except ValueError:
        return []
    out = []
    for d in j.get("devices", []):
        caps = d.get("capabilities_str") or d.get("capabilities") or []
        caps = [c if isinstance(c, str) else str(c) for c in caps]
        bat = d.get("battery") or {}
        out.append({"id": "hs:%s:%s" % (d.get("id_vendor", ""), d.get("id_product", "")), "kind": "head",
                    "vendor": d.get("vendor", ""), "name": d.get("product") or d.get("device", tr("헤드셋")), "model": d.get("device", ""),
                    "bus": "usb", "conn": tr("무선") if "wireless" in (d.get("device", "") + d.get("product", "")).lower() or bat else "USB",
                    "battery": {"level": bat.get("level"), "charging": bat.get("status") == "BATTERY_CHARGING"} if isinstance(bat.get("level"), int) and bat.get("level", -1) >= 0 else None,
                    "caps": caps, "eqPresets": d.get("equalizer_presets_count") or 0,
                    "idx": len(out)})
    return out


# ---------------------------------------------------------------- the list
def _fake():
    return [
        {"id": "usb:1532:00b2", "kind": "mouse", "vendor": "Razer", "name": "DeathAdder V4 Pro", "conn": tr("무선 · 8K 동글"), "bus": "usb",
         "pollHz": 8000, "battery": {"level": 99, "charging": False}, "events": ["event7"], "mouseEv": "event7",
         "ratbag": {"key": "fake", "rate": 8000, "rates": [125, 250, 500, 1000, 2000, 4000, 8000], "dpis": [400, 800, 1600, 3200, 6400], "dpiList": list(range(100, 45001, 50)), "active": 1, "buttons": 7},
         "pointer": {"speed": 0.0, "flat": True}},
        {"id": "usb:3434:0a50", "kind": "kbd", "vendor": "Geon", "name": "VENOM60HE RGB", "conn": "USB", "bus": "usb", "pollHz": 8000, "battery": None,
         "events": ["event4"], "repeat": {"delay": 600, "rate": 25}},
        {"id": "hs:046d:0afe", "kind": "head", "vendor": "Logitech", "name": "G735", "conn": tr("무선"), "bus": "usb", "battery": {"level": 72, "charging": False},
         "caps": ["CAP_SIDETONE", "CAP_BATTERY_STATUS", "CAP_LIGHTS", "CAP_INACTIVE_TIME", "CAP_EQUALIZER_PRESET"], "eqPresets": 4, "idx": 0}]


def devices():
    """[{id, kind: mouse|kbd|touchpad|head, vendor, name, conn, pollHz, battery, ratbag?, pointer?, repeat?, caps?}]"""
    if FAKE:
        return _fake()
    out = []
    for key, g in _input_devices().items():
        kind = _kind(g)
        vendor, name = _product(g)
        d = {"id": "usb:%s:%s:%s" % (g["vid"], g["pid"], os.path.basename(g["usb"])) if g["usb"] else key, "kind": kind,
             "vendor": vendor, "name": name, "bus": {"0003": "usb", "0005": "bt", "0011": "internal", "0018": "internal"}.get(g["bus"], "other"),
             "events": g["events"], "mouseEv": (g["mouse"] or g["touchpad"] or [None])[0], "vid": g["vid"], "pid": g["pid"]}
        if g["usb"]:
            hz = _usb_poll(g["usb"])
            d["pollHz"] = hz
            lname = (name + " " + " ".join(g["names"])).lower()
            wireless = any(w in lname for w in ("receiver", "dongle", "wireless", "lightspeed", "hyperspeed", "2.4"))
            d["conn"] = (tr("무선 · %s 동글") % ("8K" if hz >= 8000 else "4K" if hz >= 4000 else "USB")) if wireless else "USB"
        else:
            d["conn"] = tr("블루투스") if g["bus"] == "0005" else tr("내장")
        d["battery"] = _battery_for(g["paths"])
        if kind == "mouse":
            rk = _ratbag_for(name, g["vid"], g["pid"])
            d["ratbag"] = _ratbag_state(rk) if rk else None
        if kind in ("mouse", "touchpad") and d["mouseEv"]:
            flat = _kwin_prop(d["mouseEv"], "pointerAccelerationProfileFlat")
            spd = _kwin_prop(d["mouseEv"], "pointerAcceleration")
            if flat is not None or spd is not None:
                d["pointer"] = {"flat": bool(flat), "speed": float(spd or 0.0)}
        if kind == "kbd":
            d["repeat"] = _repeat()
        out.append(d)
    out += _headsets()
    order = {"mouse": 0, "kbd": 1, "head": 2, "touchpad": 3}
    out.sort(key=lambda d: (order.get(d["kind"], 9), d["bus"] == "internal", d["name"]))
    return out


# ---------------------------------------------------------------- changes
def ratbag_set(key, what, value, idx=-1):
    """what: rate | dpi (the active stage) | stage (idx = which stage)."""
    if FAKE:
        return {"ok": True}
    value = int(value)
    if what == "rate":
        argv = ["ratbagctl", key, "rate", "set", str(value)]
    elif what == "dpi":
        argv = ["ratbagctl", key, "dpi", "set", str(value)]
    elif what == "stage":
        argv = ["ratbagctl", key, "resolution", str(int(idx)), "dpi", "set", str(value)]
    else:
        return {"ok": False}
    rc, _o, e = _run(argv, 12)
    _ratbag_cache["t"] = 0
    return {"ok": rc == 0, "error": e[:200] if rc else ""}


def pointer_set(ev, speed=None, flat=None):
    if FAKE:
        return {"ok": True}
    if not re.match(r"^event\d+$", ev or ""):
        return {"ok": False}
    ok = True
    if flat is not None:
        ok &= _kwin_set(ev, "pointerAccelerationProfileFlat", "b", bool(flat))
        ok &= _kwin_set(ev, "pointerAccelerationProfileAdaptive", "b", not bool(flat))
    if speed is not None:
        ok &= _kwin_set(ev, "pointerAcceleration", "d", max(-1.0, min(1.0, float(speed))))
    return {"ok": ok}


def _repeat():
    def rd(k, d):
        rc, o, _e = _run(["kreadconfig6", "--file", "kcminputrc", "--group", "Keyboard", "--key", k, "--default", str(d)], 3)
        try:
            return int(float(o)) if rc == 0 and o else d
        except ValueError:
            return d
    return {"delay": rd("RepeatDelay", 600), "rate": rd("RepeatRate", 25)}


def repeat_set(delay, rate):
    if FAKE:
        return {"ok": True}
    delay, rate = max(100, min(2000, int(delay))), max(1, min(100, int(rate)))
    ok = True
    for k, v in (("RepeatDelay", delay), ("RepeatRate", rate)):
        rc, _o, _e = _run(["kwriteconfig6", "--notify", "--file", "kcminputrc", "--group", "Keyboard", "--key", k, str(v)], 3)
        ok &= rc == 0
    return {"ok": ok}


def headset_set(idx, what, value):
    """what: sidetone (0-128) | lights (0/1) | inactive (minutes 0-90) | eq (preset number)."""
    if FAKE:
        return {"ok": True}
    flag = {"sidetone": "-s", "lights": "-l", "inactive": "-i", "eq": "-p"}.get(what)
    if not flag:
        return {"ok": False}
    rc, _o, e = _run(["headsetcontrol", "-d", str(int(idx)), flag, str(int(value))], 8)
    if rc != 0:                       # older HeadsetControl has no -d: the first headset is the one
        rc, _o, e = _run(["headsetcontrol", flag, str(int(value))], 8)
    return {"ok": rc == 0, "error": e[:200] if rc else ""}


# ---------------------------------------------------------------- live polling-rate measurement
_EV_FMT = "llHHi"                      # struct input_event on 64-bit: timeval (2 longs), type, code, value
_EV_SIZE = struct.calcsize(_EV_FMT)


def measure(ev, seconds=4.0):
    """Reads /dev/input/<ev> while the user moves the mouse: the median gap between two SYN_REPORTs that both carry
    motion is the real polling interval. Returns {hz, samples} or {error}."""
    if FAKE:
        time.sleep(min(seconds, 2))
        return {"hz": 7960, "samples": 30500, "best": 8000}
    if not re.match(r"^event\d+$", ev or ""):
        return {"error": "bad device"}
    try:
        fd = os.open("/dev/input/" + ev, os.O_RDONLY | os.O_NONBLOCK)
    except OSError as e:
        return {"error": "permission" if e.errno in (1, 13) else str(e)}
    times, moved, last_rel = [], False, False
    end = time.monotonic() + float(seconds)
    try:
        buf = b""
        while time.monotonic() < end:
            r, _w, _x = select.select([fd], [], [], 0.2)
            if not r:
                continue
            try:
                buf += os.read(fd, _EV_SIZE * 256)
            except BlockingIOError:
                continue
            n = len(buf) // _EV_SIZE
            for i in range(n):
                sec, usec, typ, code, val = struct.unpack_from(_EV_FMT, buf, i * _EV_SIZE)
                if typ == 2:                 # EV_REL (movement)
                    last_rel = True
                elif typ == 0 and code == 0:  # SYN_REPORT
                    if last_rel:
                        times.append(sec + usec / 1e6)
                        moved = True
                    last_rel = False
            buf = buf[n * _EV_SIZE:]
    finally:
        os.close(fd)
    if not moved or len(times) < 20:
        return {"hz": 0, "samples": len(times)}
    gaps = sorted(b - a for a, b in zip(times, times[1:]) if 0 < b - a < 0.05)
    if not gaps:
        return {"hz": 0, "samples": len(times)}
    med = gaps[len(gaps) // 2]
    best = gaps[max(0, len(gaps) // 20)]
    return {"hz": round(1 / med) if med > 0 else 0, "best": round(1 / best) if best > 0 else 0, "samples": len(times)}
