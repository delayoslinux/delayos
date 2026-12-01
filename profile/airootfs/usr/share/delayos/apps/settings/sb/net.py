"""Network through nmcli (terse mode), and the state of the DelayOS firewall."""
import os

from syskit import sh, out, parallel

FW_UNIT = "delay-firewall.service"


def firewall():
    """State of the DelayOS firewall (delay-firewall.service: nftables, inbound only, on by default), read
    without privileges. The switch itself is pkexec delay-sys-helper tools-service delay-firewall on|off.
      installed  the unit file is there
      on         active (the rules are loaded)
      other      "firewalld" | "ufw" | "nftables" when the owner enabled one: ours does not start then
      bootOff    delay.firewall=off on the kernel command line
      rules      number of the owner's own rule files in /etc/delay/firewall.d"""
    installed = os.path.exists("/usr/lib/systemd/system/" + FW_UNIT)
    kv = {}
    if installed:
        for line in sh(["systemctl", "show", "-p", "LoadState,ActiveState", FW_UNIT], 10, {"LC_ALL": "C"})[1].splitlines():
            k, _, v = line.partition("=")
            kv[k] = v
    other = ""
    for name, dirs in (("firewalld", ("multi-user",)), ("ufw", ("multi-user",)), ("nftables", ("multi-user", "sysinit"))):
        if any(os.path.lexists("/etc/systemd/system/%s.target.wants/%s.service" % (d, name)) for d in dirs):
            other = name
            break
    try:
        with open("/proc/cmdline") as f:
            boot_off = "delay.firewall=off" in f.read().split()
    except OSError:
        boot_off = False
    try:
        rules = len([n for n in os.listdir("/etc/delay/firewall.d") if n.endswith(".nft")])
    except OSError:
        rules = 0
    return {"installed": installed, "on": kv.get("ActiveState") == "active", "masked": kv.get("LoadState") == "masked",
            "other": other, "bootOff": boot_off, "rules": rules}


def _split(line):
    # nmcli -t escapes ':' as '\:'
    parts, cur, esc = [], "", False
    for ch in line:
        if esc:
            cur += ch
            esc = False
        elif ch == "\\":
            esc = True
        elif ch == ":":
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    parts.append(cur)
    return parts


def state():
    # the four independent nmcli calls run side by side (each is its own process and D-Bus round trip)
    # Radio switches in terse mode ("enabled:disabled"): the table of plain `nmcli radio all` is translated
    # (ko: "사용" / "사용 안 함"), so looking for "disabled" in it never matched on a Korean system. 비행기 모드
    # then read "off" right after it was switched on, and the switch could only send "on" again.
    radio, devlist, connected, conns, fw = parallel(
        lambda: out(["nmcli", "-t", "-f", "WIFI,WWAN", "radio", "all"]),
        lambda: out(["nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"]),
        lambda: out(["nmcli", "-t", "-f", "CONNECTIVITY", "general"]),
        lambda: out(["nmcli", "-t", "-f", "NAME,TYPE,ACTIVE", "connection"]), firewall)
    radio = radio.split(":")
    wifi_on = radio[0] == "enabled"
    devs = []
    for line in devlist.splitlines():
        p = _split(line)
        if len(p) >= 4 and p[1] in ("ethernet", "wifi"):
            devs.append({"dev": p[0], "type": p[1], "state": p[2], "conn": p[3]})
    has_wifi = any(d["type"] == "wifi" for d in devs)
    ip = ""
    active = next((d for d in devs if d["state"].startswith("connected")), None)
    if active:
        for l in out(["nmcli", "-t", "-f", "IP4.ADDRESS", "device", "show", active["dev"]]).splitlines():
            ip = l.split(":", 1)[-1]
            break
    airplane = len(radio) >= 2 and all(x == "disabled" for x in radio[:2])
    vpns = []
    for line in conns.splitlines():
        p = _split(line)
        if len(p) >= 3 and p[1] in ("vpn", "wireguard"):
            vpns.append({"name": p[0], "active": p[2] == "yes"})
    return {"wifiOn": wifi_on, "hasWifi": has_wifi, "devices": devs, "connectivity": connected,
            "active": active, "ip": ip, "airplane": airplane, "vpns": vpns, "firewall": fw}


def wifi_list(rescan=False):
    seen = {}
    args = ["nmcli", "-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list", "--rescan", "yes" if rescan else "auto"]
    known = set(_split(l)[0] for l in out(["nmcli", "-t", "-f", "NAME,TYPE", "connection"]).splitlines()
                if l.endswith("802-11-wireless"))
    for line in out(args, 25).splitlines():
        p = _split(line)
        if len(p) < 4 or not p[1]:
            continue
        ssid = p[1]
        sig = int(p[2] or 0)
        if ssid in seen and seen[ssid]["signal"] >= sig:
            continue
        seen[ssid] = {"ssid": ssid, "signal": sig, "secure": p[3] not in ("", "--"),
                      "inUse": p[0] == "*", "known": ssid in known}
    return sorted(seen.values(), key=lambda n: (not n["inUse"], -n["signal"]))


def set_wifi(on):
    sh(["nmcli", "radio", "wifi", "on" if on else "off"])
    return {"ok": True}


def set_airplane(on):
    rc, _ = sh(["nmcli", "radio", "all", "off" if on else "on"])
    sh(["rfkill", "block" if on else "unblock", "all"])
    return {"ok": rc == 0}


def connect(ssid, password=""):
    args = ["nmcli", "device", "wifi", "connect", ssid]
    if password:
        args += ["password", password]
    rc, o = sh(args, 45)
    return {"ok": rc == 0, "msg": o.strip()}


def disconnect(dev):
    rc, _ = sh(["nmcli", "device", "disconnect", dev])
    return {"ok": rc == 0}


def forget(ssid):
    rc, _ = sh(["nmcli", "connection", "delete", "id", ssid])
    return {"ok": rc == 0}


def vpn(name, on):
    rc, _ = sh(["nmcli", "connection", "up" if on else "down", "id", name], 30)
    return {"ok": rc == 0}
