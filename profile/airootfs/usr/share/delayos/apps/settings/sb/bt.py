"""Bluetooth through bluetoothctl."""
import os
import re
from syskit import sh, out, parallel

ICONS = {"audio-headset": "audio-headset", "audio-headphones": "audio-headphones", "input-mouse": "input-mouse",
         "input-keyboard": "input-keyboard", "input-gaming": "input-gaming", "phone": "phone",
         "audio-card": "audio-speakers"}


def _info(mac):
    o = out(["bluetoothctl", "info", mac], 5)
    d = {"mac": mac}
    for line in o.splitlines():
        line = line.strip()
        if ":" in line:
            k, v = line.split(":", 1)
            d[k.strip()] = v.strip()
    return {"mac": mac, "name": d.get("Alias") or d.get("Name") or mac,
            "paired": d.get("Paired") == "yes", "connected": d.get("Connected") == "yes",
            "icon": ICONS.get(d.get("Icon", ""), "preferences-system-bluetooth"),
            "battery": (re.findall(r"\((\d+)\)", d.get("Battery Percentage", "")) or [""])[0]}


def _adapter():
    """True when the kernel has a Bluetooth controller. Without one bluetooth.service does not run
    (ConditionPathIsDirectory=/sys/class/bluetooth) and every bluetoothctl call would wait for it
    until its timeout: the page stood still for 5 seconds on PCs without Bluetooth."""
    try:
        return any(n.startswith("hci") for n in os.listdir("/sys/class/bluetooth"))
    except OSError:
        return False


def state():
    if not _adapter():
        return {"available": False, "powered": False, "devices": []}
    rc, show = sh(["bluetoothctl", "show"], 5)
    if rc != 0 or "Controller" not in show:
        return {"available": False, "powered": False, "devices": []}
    powered = "Powered: yes" in show
    macs = []
    for line in out(["bluetoothctl", "devices"], 5).splitlines():
        m = re.match(r"Device ([0-9A-F:]{17}) (.*)", line.strip())
        if m:
            macs.append(m.group(1))
    devs = parallel(*[(lambda mac=mac: _info(mac)) for mac in macs])     # one bluetoothctl per device, side by side
    devs.sort(key=lambda d: (not d["connected"], not d["paired"], d["name"].lower()))
    return {"available": True, "powered": powered, "devices": devs}


def power(on):
    if not _adapter():
        return state()
    if on:
        sh(["rfkill", "unblock", "bluetooth"])
    sh(["bluetoothctl", "power", "on" if on else "off"], 8)
    return state()


def scan(seconds=8):
    if not _adapter():
        return state()
    sh(["bluetoothctl", "--timeout", str(int(seconds)), "scan", "on"], int(seconds) + 5)
    return state()


_ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|[\x01\x02]")
# what bluetoothctl's agent prints when the device wants a code typed or confirmed
_ASKS = ("enter pin code", "enter passkey", "confirm passkey", "passkey:", "pin code:")


def _pair(mac, timeout=25):
    """Pair `mac` with an agent. The one-shot `bluetoothctl pair MAC` runs without one (bluetoothctl only
    registers its agent in interactive mode), so every device that has to ask something while pairing failed
    ("No agent" / AuthenticationFailed) and the page only said 연결하지 못했습니다.
    Here bluetoothctl reads its commands from stdin with a NoInputNoOutput agent as the default agent: what
    pairs without a code ("Just Works": headsets, mice, game pads, most keyboards) goes through; a device
    that wants a PIN or passkey typed or confirmed is answered "pin" and the attempt is dropped (no code is
    guessed, and no code ever goes on a command line). Returns "ok", "pin" or "fail"."""
    import select
    import subprocess
    import time
    try:
        p = subprocess.Popen(["bluetoothctl", "--agent", "NoInputNoOutput"], stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=dict(os.environ, LC_ALL="C"))
    except OSError:
        return "fail"
    buf = [""]

    def send(line):
        try:
            p.stdin.write((line + "\n").encode())
            p.stdin.flush()
            return True
        except OSError:
            return False

    def wait(pats, secs):
        """Read until one of `pats` (lower case) is in the output: that text is used up and returned.
        "" at the deadline or when bluetoothctl ends."""
        end = time.monotonic() + secs
        while True:
            low = buf[0].lower()
            hits = [(low.find(x), x) for x in pats if x in low]
            if hits:
                at, x = min(hits)
                buf[0] = buf[0][at + len(x):]
                return x
            left = end - time.monotonic()
            if left <= 0:
                return ""
            r, _, _ = select.select([p.stdout], [], [], min(left, 0.5))
            if r:
                chunk = os.read(p.stdout.fileno(), 4096)
                if not chunk:
                    return ""
                buf[0] += _ANSI.sub("", chunk.decode("utf-8", "replace"))

    res = "fail"
    try:
        # (an agent registered by --agent answers "already registered" here; both ways it becomes the default)
        send("agent NoInputNoOutput")
        send("default-agent")
        wait(["default agent request successful", "no agent is registered", "failed to request default agent"], 5)
        if not send("pair " + mac):
            return "fail"
        end = time.monotonic() + timeout
        ok_pats = ["pairing successful", "alreadyexists", "device %s paired: yes" % mac.lower()]
        while True:
            hit = wait(ok_pats + ["failed to pair", "not available", "authorize service"] + list(_ASKS),
                       end - time.monotonic())
            if hit == "authorize service":
                send("yes")              # a service of the device the user is pairing with right now
                continue
            res = "ok" if hit in ok_pats else "pin" if hit in _ASKS else "fail"
            break
    finally:
        # ended, not "quit": with a code prompt open, "quit" would be sent to the device as the code
        try:
            p.terminate()
            p.wait(3)
        except Exception:
            p.kill()
    return res


def connect(mac):
    i = _info(mac)
    if not i["paired"]:
        r = _pair(mac)
        if r == "pin":
            return {"ok": False, "pin": True}
        if r == "ok":
            sh(["bluetoothctl", "trust", mac], 5)
    rc, o = sh(["bluetoothctl", "--timeout", "15", "connect", mac], 20)
    return {"ok": "successful" in o.lower() or _info(mac)["connected"]}


def disconnect(mac):
    sh(["bluetoothctl", "disconnect", mac], 10)
    return {"ok": True}


def remove(mac):
    sh(["bluetoothctl", "remove", mac], 10)
    return {"ok": True}
