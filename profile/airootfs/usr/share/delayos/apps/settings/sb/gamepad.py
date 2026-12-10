# 하는 일: 연결된 게임 컨트롤러 목록(이름, 연결 방식, 배터리)을 읽고, 시험 화면이 열려 있는 동안 /dev/input/js* 를
#   읽어 축과 버튼 상태를 알려 줘요. (12-10: KDE의 kcm_gamecontroller 창 대신)
# 부르는 곳: settings/qml/pages/GameControllers.qml ("sb.gamepad.<함수>" 이름으로 불러요).
"""Game controllers through the joystick interface (/dev/input/jsN; uaccess gives the seat user read access).

The live test is one reader thread per opened device: start(js) opens it, poll(js) hands the page the
current axes/buttons, stop() ends it. A reader nobody polled for 3 s stops by itself (page gone)."""
import array
import glob
import os
import re
import struct
import threading
import time

JSIOCGAXES = 0x80016A11
JSIOCGBUTTONS = 0x80016A12
JSIOCGAXMAP = 0x80406A32          # __u8[ABS_CNT = 64]
JSIOCGBTNMAP = 0x84006A34         # __u16[KEY_MAX - BTN_MISC + 1 = 512]

AXES = {0: "LX", 1: "LY", 2: "LT", 3: "RX", 4: "RY", 5: "RT", 6: "Throttle", 7: "Rudder", 8: "Wheel", 9: "Gas",
        10: "Brake", 16: "D-pad X", 17: "D-pad Y", 18: "Hat1 X", 19: "Hat1 Y"}
BUTTONS = {0x130: "A", 0x131: "B", 0x132: "C", 0x133: "X", 0x134: "Y", 0x135: "Z", 0x136: "LB", 0x137: "RB",
           0x138: "LT", 0x139: "RT", 0x13a: "Back", 0x13b: "Start", 0x13c: "Home", 0x13d: "LS", 0x13e: "RS",
           0x220: "↑", 0x221: "↓", 0x222: "←", 0x223: "→", 0x120: "Trigger", 0x121: "Thumb", 0x122: "Thumb2",
           0x123: "Top", 0x124: "Top2", 0x125: "Pinkie", 0x126: "Base", 0x127: "Base2", 0x128: "Base3",
           0x129: "Base4", 0x12a: "Base5", 0x12b: "Base6", 0x2c0: "P1", 0x2c1: "P2", 0x2c2: "P3", 0x2c3: "P4"}


def _read(p, d=""):
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return f.read().strip()
    except Exception:
        return d


def _batteries():
    """Device-scope batteries (controllers, mice): (the HID device dir they belong to, percent or level)."""
    r = []
    for ps in glob.glob("/sys/class/power_supply/*"):
        if _read(ps + "/scope") != "Device":
            continue
        try:
            owner = os.path.realpath(ps + "/device")
        except OSError:
            continue
        cap = _read(ps + "/capacity")
        r.append((owner, int(cap) if cap.isdigit() else None, _read(ps + "/capacity_level"), _read(ps + "/status")))
    return r


def devices():
    pads, blk = [], {}
    bats = _batteries()
    for line in _read("/proc/bus/input/devices").splitlines() + [""]:
        if line.strip():
            k, _, v = line.partition(": ")
            if k == "I":
                blk["I"] = dict(re.findall(r"(\w+)=(\w+)", v))
            else:
                blk[k] = blk.get(k, "") + v if k != "N" else v
            continue
        js = re.findall(r"\bjs(\d+)\b", blk.get("H", ""))
        if js:
            name = re.sub(r'^Name="(.*)"$', r"\1", blk.get("N", "").strip())
            # a virtual pointer or a mouse with extra axes also gets a js node (VMware DnD UInput pointer): no controller
            if re.search(r"pointer|mouse|keyboard|touchpad|trackpoint", name, re.I):
                continue
            bus = (blk.get("I") or {}).get("Bus", "")
            sysfs = os.path.realpath("/sys" + re.sub(r"^Sysfs=", "", blk.get("S", "").strip()))
            bat = None
            for owner, cap, lvl, st in bats:
                if sysfs.startswith(owner + "/"):
                    bat = {"percent": cap, "level": lvl, "charging": st == "Charging"}
                    break
            pads.append({"js": "js" + js[0], "name": name or "js" + js[0],
                         "bus": {"0003": "usb", "0005": "bluetooth"}.get(bus, "other"),
                         "id": "%s:%s" % ((blk.get("I") or {}).get("Vendor", ""), (blk.get("I") or {}).get("Product", "")),
                         "battery": bat})
        blk = {}
    pads.sort(key=lambda p: int(p["js"][2:]))
    return pads


class _Reader(threading.Thread):
    def __init__(self, js):
        super().__init__(daemon=True)
        self.js, self.stop_flag, self.seen = js, False, time.monotonic()
        self.axes, self.buttons, self.amap, self.bmap, self.error = [], [], [], [], ""
        self.lock = threading.Lock()

    def run(self):
        import fcntl
        import select
        try:
            fd = os.open("/dev/input/" + self.js, os.O_RDONLY | os.O_NONBLOCK)
        except OSError:
            self.error = "open"
            return
        try:
            try:
                b = array.array("B", [0])
                fcntl.ioctl(fd, JSIOCGAXES, b, True)
                na = b[0]
                fcntl.ioctl(fd, JSIOCGBUTTONS, b, True)
                nb = b[0]
                am = array.array("B", [0] * 64)
                fcntl.ioctl(fd, JSIOCGAXMAP, am, True)
                bm = array.array("H", [0] * 512)
                fcntl.ioctl(fd, JSIOCGBTNMAP, bm, True)
                self.amap = [AXES.get(am[i], "Axis %d" % i) for i in range(na)]
                self.bmap = [BUTTONS.get(bm[i], "#%d" % (i + 1)) for i in range(nb)]
            except OSError:
                na, nb = 0, 0
            with self.lock:
                self.axes, self.buttons = [0] * na, [0] * nb
            while not self.stop_flag and time.monotonic() - self.seen < 3:
                rl, _, _ = select.select([fd], [], [], 0.25)
                if not rl:
                    continue
                try:
                    data = os.read(fd, 8 * 64)
                except BlockingIOError:
                    continue
                except OSError:
                    self.error = "gone"
                    break
                with self.lock:
                    for off in range(0, len(data) - 7, 8):
                        _, value, typ, num = struct.unpack_from("IhBB", data, off)
                        typ &= 0x7F                            # drop JS_EVENT_INIT
                        if typ == 1:
                            while num >= len(self.buttons):
                                self.buttons.append(0)
                            self.buttons[num] = 1 if value else 0
                        elif typ == 2:
                            while num >= len(self.axes):
                                self.axes.append(0)
                            self.axes[num] = value
        finally:
            os.close(fd)


_readers = {}
_rlock = threading.Lock()


def start(js):
    if not re.fullmatch(r"js\d+", js or ""):
        return {"ok": False}
    with _rlock:
        for k in [k for k in _readers if k != js]:              # one live test at a time
            _readers.pop(k).stop_flag = True
        r = _readers.get(js)
        if r is None or not r.is_alive():
            r = _Reader(js)
            _readers[js] = r
            r.start()
        r.seen = time.monotonic()
    return {"ok": True}


def poll(js):
    r = _readers.get(js)
    if r is None:
        return {"running": False}
    r.seen = time.monotonic()
    with r.lock:
        return {"running": r.is_alive(), "error": r.error, "axes": [round(a / 32767, 3) for a in r.axes],
                "buttons": list(r.buttons), "axisNames": r.amap, "buttonNames": r.bmap}


def stop():
    with _rlock:
        for k in list(_readers):
            _readers.pop(k).stop_flag = True
    return {"ok": True}
