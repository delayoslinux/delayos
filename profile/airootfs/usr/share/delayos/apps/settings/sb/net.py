# 하는 일: nmcli로 네트워크 상태와 Wi-Fi 목록을 읽고 연결·끊기를 해요. DelayOS 방화벽 상태도 읽어요.
# 부르는 곳: settings/qml/pages/Network.qml이 win.call("sb.net.…")로 불러요.
"""Network through nmcli (terse mode), and the state of the DelayOS firewall."""
import os

from syskit import sh, out, parallel, kread, kwrite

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


# nmcli -t 출력은 ':'로 칸을 나눠요. 값 안에 든 ':'는 앞에 역슬래시가 붙어 있어서 한 글자씩 읽어 나눠요.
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
    # 주의(성능): 이걸 바꾸면 느려져요 — nmcli 네 개와 방화벽 확인을 동시에 돌려요. 차례로 돌리면 걸리는 시간이 다 더해져요.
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
    # 주의(성능): 이걸 바꾸면 느려져요 — 저장된 연결 목록은 스캔과 동시에 읽어요 (스캔은 몇 초 걸릴 수 있어요).
    # the saved profiles are listed beside the scan (the scan waits for the radio, up to seconds with a rescan)
    profiles, scan = parallel(lambda: out(["nmcli", "-t", "-f", "NAME,TYPE", "connection"]), lambda: out(args, 25))
    known = set(_split(l)[0] for l in profiles.splitlines() if l.endswith("802-11-wireless"))
    for line in scan.splitlines():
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


def _key_mgmt(ssid):
    """key-mgmt for a new profile, from the security nmcli shows for the network (the choice
    `nmcli device wifi connect` makes). "" when the network is not in the scan list."""
    for line in out(["nmcli", "-t", "-f", "SSID,SECURITY", "device", "wifi", "list", "--rescan", "no"]).splitlines():
        p = _split(line)
        if len(p) < 2 or p[0] != ssid:
            continue
        sec = p[1].split()
        if "802.1X" in sec:
            return "wpa-eap"
        if any(s.startswith("WPA") and s != "WPA3" for s in sec):
            return "wpa-psk"                 # WPA1 / WPA2, and WPA2/WPA3 transition networks
        if "WPA3" in sec:
            return "sae"
        if "WEP" in sec:
            return "none"                    # static WEP: key-mgmt none + wep-key0
        return ""
    return ""


def connect(ssid, password=""):
    """Connect to a Wi-Fi network. The password never goes on a command line (where every local user can
    read it in /proc/PID/cmdline while nmcli waits, up to 45 s): it is written to a 0600 file in the user's
    runtime folder (tmpfs, itself 0700), handed to `nmcli connection up ... passwd-file`, whose secret agent
    answers NetworkManager's secret request from it, and removed when nmcli returns. NetworkManager stores a
    system-owned secret it got from an agent in the profile, as `device wifi connect ... password` did.
      known profile (name = SSID)  brought up with the file: the stored key is tried first, the new one is
                                   asked for (and saved) when it fails
      no profile                   a profile without a secret is added, brought up with the file, and
                                   deleted again when that fails (nothing half-made stays behind)"""
    if not password:
        rc, o = sh(["nmcli", "device", "wifi", "connect", ssid], 45)
        return {"ok": rc == 0, "msg": o.strip()}
    # 주의(성능): 이걸 바꾸면 느려져요 — re와 tempfile은 암호로 연결할 때만 불러와요 (맨 위에 두면 페이지 첫 호출이 늦어져요).
    import re
    import tempfile
    env = {"LC_ALL": "C"}
    rows = [_split(l) for l in out(["nmcli", "-t", "-f", "NAME,UUID,TYPE", "connection"]).splitlines()]
    uuid = next((p[1] for p in rows if len(p) >= 3 and p[0] == ssid and p[2] == "802-11-wireless"), "")
    added, km = False, ""
    if not uuid:
        km = _key_mgmt(ssid) or "wpa-psk"
        if km == "wpa-eap":
            return {"ok": False, "msg": "802.1X"}
        rc, o = sh(["nmcli", "connection", "add", "type", "wifi", "con-name", ssid, "ssid", ssid,
                    "wifi-sec.key-mgmt", km], 20, env)
        m = re.search(r"\(([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})\)", o)
        if rc != 0 or not m:
            return {"ok": False, "msg": o.strip()}
        uuid, added = m.group(1), True
    keys = ["802-11-wireless-security.wep-key0"] if km == "none" else ["802-11-wireless-security.psk"]
    if not km:
        keys.append("802-11-wireless-security.wep-key0")     # known profile: whichever it asks for
    # 암호는 명령줄에 넣지 않아요. 나만 읽을 수 있는 임시 파일에 써서 nmcli에 넘기고, 끝나면 바로 지워요.
    fd, path = tempfile.mkstemp(prefix=".delay-wifi-", dir=os.environ.get("XDG_RUNTIME_DIR") or None)  # 0600, O_EXCL
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write("".join("%s:%s\n" % (k, password) for k in keys))
        rc, o = sh(["nmcli", "--wait", "40", "connection", "up", "uuid", uuid, "passwd-file", path], 45, env)
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass
    if rc != 0 and added:
        sh(["nmcli", "connection", "delete", "uuid", uuid], 15)
    return {"ok": rc == 0, "msg": o.strip()}


def disconnect(dev):
    rc, _ = sh(["nmcli", "device", "disconnect", dev])
    return {"ok": rc == 0}


def forget(ssid):
    """Every saved Wi-Fi profile of this network: the one named after the SSID, and any other whose
    802-11-wireless.ssid is it (a profile renamed or made elsewhere was left behind before)."""
    uuids = []
    for l in out(["nmcli", "-t", "-f", "UUID,TYPE,NAME", "connection"]).splitlines():
        p = _split(l)
        if len(p) >= 3 and p[1] == "802-11-wireless":
            if p[2] == ssid or out(["nmcli", "-g", "802-11-wireless.ssid", "connection", "show", p[0]]).strip() == ssid:
                uuids.append(p[0])
    if not uuids:
        return {"ok": False}
    rc, _ = sh(["nmcli", "connection", "delete", "uuid"] + uuids, 30)
    return {"ok": rc == 0}


def vpn(name, on):
    rc, _ = sh(["nmcli", "connection", "up" if on else "down", "id", name], 30)
    return {"ok": rc == 0}


# ---- 네트워크 속성 (KDE's network window had these; 설정 › 네트워크 및 인터넷 › 속성) ------------------------
# The connection in use (Wi-Fi or Ethernet): IPv4 automatic / manual, DNS servers, metered. Changes go through
# `nmcli connection modify` and are applied to the device at once (`device reapply`, without dropping the link).
HOTSPOT = "DelayOS-Hotspot"


def _active():
    """(name, uuid, type, device) of the Wi-Fi / Ethernet connection in use, the hotspot left out."""
    for line in out(["nmcli", "-t", "-f", "NAME,UUID,TYPE,DEVICE", "connection", "show", "--active"]).splitlines():
        p = _split(line)
        if len(p) >= 4 and p[2] in ("802-11-wireless", "802-3-ethernet") and p[0] != HOTSPOT:
            return p[0], p[1], p[2], p[3]
    return None


def _fields(args):
    d = {}
    for line in out(args).splitlines():
        k, _, v = line.partition(":")
        v = v.replace("\\:", ":")          # nmcli -t escapes ':' inside values
        d.setdefault(k, v)
        if k.startswith("IP4.DNS"):
            d.setdefault("_dns", []).append(v)
    return d


def props():
    a = _active()
    if not a:
        return {"conn": None}
    name, uuid, typ, dev = a
    c, live = parallel(
        lambda: _fields(["nmcli", "-t", "-f", "ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns,ipv4.ignore-auto-dns,connection.metered",
                         "connection", "show", "uuid", uuid]),
        lambda: _fields(["nmcli", "-t", "-f", "IP4.ADDRESS,IP4.GATEWAY,IP4.DNS", "device", "show", dev]))
    addr = (c.get("ipv4.addresses") or "").split(",")[0].strip()
    ip, _, prefix = addr.partition("/")
    now_ip, _, now_prefix = (live.get("IP4.ADDRESS[1]") or "").partition("/")
    return {
        "conn": {"name": name, "uuid": uuid, "type": "wifi" if typ == "802-11-wireless" else "ethernet", "dev": dev},
        "manual": c.get("ipv4.method") == "manual",
        "ip": ip or now_ip, "prefix": int(prefix or now_prefix or 24), "gateway": c.get("ipv4.gateway") or live.get("IP4.GATEWAY", ""),
        "dns": [x.strip() for x in (c.get("ipv4.dns") or "").split(",") if x.strip()],
        "dnsNow": live.get("_dns", []),
        "metered": c.get("connection.metered") == "yes",
    }


def _ip4(s):
    import ipaddress
    try:
        return str(ipaddress.IPv4Address(str(s).strip()))
    except ValueError:
        return ""


def _apply(uuid, mods):
    """nmcli connection modify + device reapply (the link stays up; up again when reapply is refused)."""
    rc, o = sh(["nmcli", "connection", "modify", "uuid", uuid] + mods, 30, {"LC_ALL": "C"})
    if rc != 0:
        return {"ok": False, "msg": o.strip()}
    a = _active()
    if a and a[1] == uuid:
        if sh(["nmcli", "device", "reapply", a[3]], 30)[0] != 0:
            sh(["nmcli", "connection", "up", "uuid", uuid], 45)
    return {"ok": True}


def set_ipv4(uuid, manual, ip="", prefix=24, gateway=""):
    """IP 할당: automatic (DHCP) or a fixed address / prefix / gateway."""
    if not manual:
        return _apply(uuid, ["ipv4.method", "auto", "ipv4.addresses", "", "ipv4.gateway", ""])
    ip, gw = _ip4(ip), _ip4(gateway) if gateway else ""
    try:
        prefix = int(prefix)
    except (TypeError, ValueError):
        prefix = -1
    if not ip or not 1 <= prefix <= 32 or (gateway and not gw):
        return {"ok": False, "msg": "format"}
    return _apply(uuid, ["ipv4.method", "manual", "ipv4.addresses", "%s/%d" % (ip, prefix), "ipv4.gateway", gw])


def set_dns(uuid, servers):
    """DNS 서버: [] = the ones the network gives (DHCP); else these, and the network's own are ignored."""
    if isinstance(servers, str):
        servers = [x for x in servers.replace(",", " ").split() if x]
    ips = [_ip4(s) for s in servers]
    if not all(ips) or len(ips) > 3:
        return {"ok": False, "msg": "format"}
    if not ips:
        return _apply(uuid, ["ipv4.dns", "", "ipv4.ignore-auto-dns", "no"])
    return _apply(uuid, ["ipv4.dns", ",".join(ips), "ipv4.ignore-auto-dns", "yes"])


def set_metered(uuid, on):
    """데이터 통신 연결: apps that care (updates, Store downloads, Flatpak) hold back their big downloads."""
    rc, o = sh(["nmcli", "connection", "modify", "uuid", uuid, "connection.metered", "yes" if on else "no"], 30)
    return {"ok": rc == 0}


# ---- 프록시: KDE's system proxy (kioslaverc [Proxy Settings]), read by KDE apps, Chromium-based browsers and
# Firefox set to "use system proxy settings"
def proxy():
    t = kread("kioslaverc", "Proxy Settings", "ProxyType", "0")
    mode = {"1": "manual", "2": "pac"}.get(t, "none")
    # "http://host 8080" (KDE's own form) or "http://host:8080"
    hp = kread("kioslaverc", "Proxy Settings", "httpProxy", "").split("://", 1)[-1].strip()
    sep = " " if " " in hp else ":"
    host, _, port = hp.rpartition(sep) if sep in hp else (hp, "", "")
    return {"mode": mode, "host": host.strip(), "port": port.strip(),
            "pac": kread("kioslaverc", "Proxy Settings", "Proxy Config Script", ""),
            "noProxy": kread("kioslaverc", "Proxy Settings", "NoProxyFor", "")}


def set_proxy(mode, host="", port="", pac="", no_proxy=""):
    import re
    if mode not in ("none", "manual", "pac"):
        return {"ok": False}
    g = "Proxy Settings"
    if mode == "manual":
        host, port = str(host).strip(), str(port).strip()
        if not re.match(r"^[A-Za-z0-9.-]{1,253}$", host) or not port.isdigit() or not 0 < int(port) < 65536:
            return {"ok": False, "msg": "format"}
        if not re.match(r"^[A-Za-z0-9.,*_ -]*$", str(no_proxy)):      # checked before anything is written
            return {"ok": False, "msg": "format"}
        v = "http://%s %s" % (host, port)
        for k in ("httpProxy", "httpsProxy", "ftpProxy"):
            kwrite("kioslaverc", g, k, v)
        kwrite("kioslaverc", g, "NoProxyFor", str(no_proxy).strip() or "localhost,127.0.0.1")
    elif mode == "pac":
        pac = str(pac).strip()
        if not re.match(r"^(https?|file)://\S+$", pac):
            return {"ok": False, "msg": "format"}
        kwrite("kioslaverc", g, "Proxy Config Script", pac)
    ok = kwrite("kioslaverc", g, "ProxyType", {"none": 0, "manual": 1, "pac": 2}[mode])
    # running KDE programs read the proxy again
    sh(["dbus-send", "--session", "--type=signal", "/KIO/Scheduler", "org.kde.KIO.Scheduler.reparseSlaveConfiguration", "string:"], 5)
    return {"ok": bool(ok)}


# ---- 모바일 핫스팟: share this PC's connection over its Wi-Fi (a NetworkManager access point, shared IPv4) ----
def hotspot():
    devs = [_split(l) for l in out(["nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"]).splitlines()]
    wifi = [p for p in devs if len(p) >= 4 and p[1] == "wifi"]
    on = any(p[3] == HOTSPOT for p in wifi)
    import socket
    ssid = kread("delayosrc", "Hotspot", "SSID", "") or socket.gethostname() or "DelayOS"
    return {"hasWifi": bool(wifi), "on": on, "ssid": ssid,
            # with one Wi-Fi card the hotspot takes it over: the Wi-Fi connection drops while it is on
            "dropsWifi": len(wifi) < 2 and any(p[2].startswith("connected") and p[3] != HOTSPOT for p in wifi)}


def set_hotspot(on, ssid="", password=""):
    """Start (ssid, WPA2 password of 8-63 characters) or stop the hotspot. The password never goes on a command
    line: as in connect(), nmcli gets it from a 0600 file in the runtime folder and NetworkManager stores it."""
    if not on:
        rc, _ = sh(["nmcli", "connection", "down", "id", HOTSPOT], 20)
        return {"ok": rc == 0}
    ssid, password = str(ssid).strip(), str(password)
    if not 1 <= len(ssid.encode("utf-8")) <= 32 or not 8 <= len(password) <= 63 or "\n" in password:
        return {"ok": False, "msg": "format"}
    dev = next((p[0] for p in (_split(l) for l in out(["nmcli", "-t", "-f", "DEVICE,TYPE", "device"]).splitlines())
                if len(p) >= 2 and p[1] == "wifi"), "")
    if not dev:
        return {"ok": False, "msg": "nowifi"}
    import tempfile
    env = {"LC_ALL": "C"}
    sh(["nmcli", "connection", "delete", "id", HOTSPOT], 15)          # a new profile each time: new name / password
    rc, o = sh(["nmcli", "connection", "add", "type", "wifi", "ifname", dev, "con-name", HOTSPOT, "autoconnect", "no",
                "ssid", ssid, "802-11-wireless.mode", "ap", "802-11-wireless.band", "bg", "ipv4.method", "shared",
                "ipv6.method", "ignore", "wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.proto", "rsn",
                "wifi-sec.pairwise", "ccmp", "wifi-sec.group", "ccmp"], 20, env)
    if rc != 0:
        return {"ok": False, "msg": o.strip()}
    kwrite("delayosrc", "Hotspot", "SSID", ssid)
    fd, path = tempfile.mkstemp(prefix=".delay-hotspot-", dir=os.environ.get("XDG_RUNTIME_DIR") or None)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write("802-11-wireless-security.psk:%s\n" % password)
        rc, o = sh(["nmcli", "--wait", "40", "connection", "up", "id", HOTSPOT, "passwd-file", path], 45, env)
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass
    if rc != 0:
        sh(["nmcli", "connection", "delete", "id", HOTSPOT], 15)
    return {"ok": rc == 0, "msg": o.strip()}
