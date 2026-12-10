# 하는 일: 고급 네트워크 설정이에요. VPN(WireGuard, 플러그인이 있으면 OpenVPN) 목록·가져오기·연결·이름 바꾸기·삭제,
#   연결별 IPv6 켜기/끄기, 회사 Wi-Fi(802.1X) 연결, 저장된 모든 연결 목록과 삭제를 nmcli로 해요.
# 부르는 곳: settings/qml/pages/NetworkAdvanced.qml이 win.call("sb.netadv.…")로 불러요.
"""Advanced network settings through nmcli (KDE's kcm_networkmanagement window had these).
Secrets (802.1X passwords, WireGuard keys) never go on a command line and are never logged."""
import os
import re

from syskit import sh, out, parallel
from .net import _split, HOTSPOT

VPN_DIRS = ("/usr/lib/NetworkManager/VPN", "/etc/NetworkManager/VPN")
_UUID = re.compile(r"\(([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})\)")
_ENV = {"LC_ALL": "C"}
# connection types shown in the lists (nmcli TYPE -> Korean label is done in QML from these ids)
_SKIP = ("loopback",)


def _plugins():
    """VPN import types this PC can handle: WireGuard is built into NetworkManager; OpenVPN only with the
    NetworkManager-openvpn plugin (networkmanager-openvpn, not in the DelayOS package list)."""
    res = ["wireguard"]
    if any(os.path.exists(os.path.join(d, "nm-openvpn-service.name")) for d in VPN_DIRS):
        res.append("openvpn")
    return res


def _conns():
    """Every saved connection: [name, uuid, type, device, active]."""
    rows = []
    for line in out(["nmcli", "-t", "-f", "NAME,UUID,TYPE,DEVICE,ACTIVE", "connection", "show"]).splitlines():
        p = _split(line)
        if len(p) >= 5 and p[2] not in _SKIP:
            rows.append(p)
    return rows


def _vpn_kind(uuid):
    st = out(["nmcli", "-t", "-g", "vpn.service-type", "connection", "show", "uuid", uuid])
    return st.rsplit(".", 1)[-1] if st else "vpn"        # org.freedesktop.NetworkManager.openvpn -> openvpn


def state():
    """vpns: VPN / WireGuard profiles; ipv6: the connections in use with their IPv6 switch;
    all: every saved connection; plugins: what 'VPN 추가' may import; hasWifi for the 802.1X form."""
    rows, devs = parallel(_conns, lambda: out(["nmcli", "-t", "-f", "DEVICE,TYPE", "device"]))
    vrows = [p for p in rows if p[2] in ("vpn", "wireguard")]
    arows = [p for p in rows if p[4] == "yes" and p[3] and p[2] not in ("vpn",) and p[0] != HOTSPOT]
    calls = [(lambda u=p[1]: _vpn_kind(u)) for p in vrows if p[2] == "vpn"]
    calls += [(lambda u=p[1]: out(["nmcli", "-t", "-g", "ipv6.method", "connection", "show", "uuid", u])) for p in arows]
    res = parallel(*calls) if calls else []
    kinds, methods = res[:len(calls) - len(arows)], res[len(calls) - len(arows):]
    vpns, k = [], 0
    for p in vrows:
        kind = "wireguard"
        if p[2] == "vpn":
            kind, k = kinds[k], k + 1
        vpns.append({"name": p[0], "uuid": p[1], "kind": kind, "active": p[4] == "yes"})
    ipv6 = [{"name": p[0], "uuid": p[1], "type": p[2], "dev": p[3], "method": m,
             "on": m not in ("disabled", "ignore")} for p, m in zip(arows, methods)]
    alls = [{"name": p[0], "uuid": p[1], "type": p[2], "active": p[4] == "yes", "dev": p[3]} for p in rows]
    has_wifi = any(len(q) >= 2 and q[1] == "wifi" for q in (_split(l) for l in devs.splitlines()))
    return {"vpns": vpns, "ipv6": ipv6, "all": alls, "plugins": _plugins(), "hasWifi": has_wifi}


def _uuid_ok(uuid):
    return bool(re.match(r"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$", str(uuid)))


def up(uuid, on):
    """Connect / disconnect a profile. A VPN that needs a password asks for it through the session's
    secret agent (plasma-nm)."""
    if not _uuid_ok(uuid):
        return {"ok": False}
    rc, _ = sh(["nmcli", "--wait", "60", "connection", "up" if on else "down", "uuid", uuid], 90, _ENV)
    return {"ok": rc == 0}


def delete(uuid):
    if not _uuid_ok(uuid):
        return {"ok": False}
    rc, _ = sh(["nmcli", "connection", "delete", "uuid", uuid], 20, _ENV)
    return {"ok": rc == 0}


def rename(uuid, name):
    name = str(name).strip()
    if not _uuid_ok(uuid) or not name or len(name) > 100 or "\n" in name:
        return {"ok": False, "msg": "format"}
    rc, _ = sh(["nmcli", "connection", "modify", "uuid", uuid, "connection.id", name], 20, _ENV)
    return {"ok": rc == 0}


def vpn_import(path):
    """VPN 추가: a WireGuard .conf or (with the plugin) an OpenVPN .ovpn file. The profile is added with
    autoconnect off (the owner connects it here). WireGuard names the interface after the file, which must be
    a valid interface name (15 characters): the file is copied under such a name to a private folder first."""
    path = str(path)
    try:
        if not os.path.isfile(path) or os.path.getsize(path) > 1 << 20:
            return {"ok": False, "msg": "file"}
    except OSError:
        return {"ok": False, "msg": "file"}
    ext = os.path.splitext(path)[1].lower()
    kind = "wireguard" if ext == ".conf" else "openvpn" if ext == ".ovpn" else ""
    if not kind:
        return {"ok": False, "msg": "type"}
    if kind not in _plugins():
        return {"ok": False, "msg": "plugin"}
    src, tmpdir = path, None
    if kind == "wireguard":
        import shutil
        import tempfile
        base = re.sub(r"[^A-Za-z0-9_-]", "", os.path.splitext(os.path.basename(path))[0])[:15] or "wg0"
        taken = {p[0] for p in _conns()} | set(os.listdir("/sys/class/net") if os.path.isdir("/sys/class/net") else [])
        name, n = base, 1
        while name in taken:
            n += 1
            name = base[:15 - len(str(n))] + str(n)
        tmpdir = tempfile.mkdtemp(prefix=".delay-vpn-", dir=os.environ.get("XDG_RUNTIME_DIR") or None)   # 0700
        src = os.path.join(tmpdir, name + ".conf")
        try:
            shutil.copyfile(path, src)
            os.chmod(src, 0o600)
        except OSError:
            shutil.rmtree(tmpdir, ignore_errors=True)
            return {"ok": False, "msg": "file"}
    try:
        rc, o = sh(["nmcli", "connection", "import", "type", kind, "file", src], 30, _ENV)
    finally:
        if tmpdir:
            import shutil
            shutil.rmtree(tmpdir, ignore_errors=True)
    m = _UUID.search(o)
    if rc != 0 or not m:
        return {"ok": False, "msg": "import"}
    sh(["nmcli", "connection", "modify", "uuid", m.group(1), "connection.autoconnect", "no"], 20, _ENV)
    return {"ok": True, "uuid": m.group(1)}


def set_ipv6(uuid, on):
    """IPv6 of one connection: auto (on) or disabled (off), applied to its device at once."""
    if not _uuid_ok(uuid):
        return {"ok": False}
    rc, _ = sh(["nmcli", "connection", "modify", "uuid", uuid, "ipv6.method", "auto" if on else "disabled"], 30, _ENV)
    if rc != 0:
        return {"ok": False}
    for p in (_split(l) for l in out(["nmcli", "-t", "-f", "UUID,DEVICE", "connection", "show", "--active"]).splitlines()):
        if len(p) >= 2 and p[0] == uuid and p[1]:
            if sh(["nmcli", "device", "reapply", p[1]], 30, _ENV)[0] != 0:
                sh(["nmcli", "--wait", "40", "connection", "up", "uuid", uuid], 45, _ENV)
            break
    return {"ok": True}


def enterprise(ssid, eap, identity, password, anon="", ca="system"):
    """회사 Wi-Fi (WPA2/3-Enterprise, 802.1X): PEAP or TTLS with MSCHAPv2 inside. The password goes to nmcli in a
    0600 file in the runtime folder (as sb.net.connect does) and NetworkManager stores it in the profile; a
    profile that could not connect is deleted again."""
    ssid, identity, anon = str(ssid).strip(), str(identity).strip(), str(anon).strip()
    password = str(password)
    eap = str(eap).lower()
    if (not 1 <= len(ssid.encode("utf-8")) <= 32 or eap not in ("peap", "ttls") or not identity or not password
            or any("\n" in s for s in (ssid, identity, anon, password)) or ca not in ("none", "system")):
        return {"ok": False, "msg": "format"}
    import tempfile
    names = {p[0] for p in _conns()}
    name, n = ssid, 1
    while name in names:
        n += 1
        name = "%s %d" % (ssid, n)
    args = ["nmcli", "connection", "add", "type", "wifi", "con-name", name, "ssid", ssid,
            "wifi-sec.key-mgmt", "wpa-eap", "802-1x.eap", eap, "802-1x.phase2-auth", "mschapv2",
            "802-1x.identity", identity, "802-1x.password-flags", "0",
            "802-1x.system-ca-certs", "yes" if ca == "system" else "no"]
    if anon:
        args += ["802-1x.anonymous-identity", anon]
    rc, o = sh(args, 20, _ENV)
    m = _UUID.search(o)
    if rc != 0 or not m:
        return {"ok": False, "msg": "add"}
    uuid = m.group(1)
    fd, path = tempfile.mkstemp(prefix=".delay-8021x-", dir=os.environ.get("XDG_RUNTIME_DIR") or None)  # 0600
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write("802-1x.password:%s\n" % password)
        rc, _ = sh(["nmcli", "--wait", "40", "connection", "up", "uuid", uuid, "passwd-file", path], 45, _ENV)
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass
    if rc != 0:
        sh(["nmcli", "connection", "delete", "uuid", uuid], 15, _ENV)
        return {"ok": False, "msg": "connect"}
    return {"ok": True}
