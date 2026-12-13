# 하는 일: CUPS 명령(lpstat, lpoptions, lpadmin, lpinfo, cancel, lp)으로 프린터 목록, 기본 프린터, 대기열, 테스트 페이지,
#   프린터 추가·제거를 맡고, sane이 있으면 스캐너 목록을 읽어요. (12-10: KDE의 kcm_printer_manager 창 대신)
# 부르는 곳: settings/qml/pages/Printers.qml ("sb.printers.<함수>" 이름으로 불러요).
"""Printers through the CUPS command line tools (cupsd is socket-activated: the first call starts it)."""
import os
import re
from syskit import have, parallel, HELPER

C_ENV = {"LANG": "C", "LC_ALL": "C"}
TESTPAGE = "/usr/share/cups/data/testprint"


def _run(cmd, timeout=15):
    """(rc, stdout, stderr) in the C locale; stdin closed so lpadmin can never wait for a password."""
    import subprocess
    try:
        e = dict(os.environ)
        e.update(C_ENV)
        p = subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           text=True, timeout=timeout, env=e)
        return p.returncode, p.stdout, p.stderr.strip()
    except Exception as ex:
        return 127, "", str(ex)


def _admin(args, helper_args):
    """lpadmin as the user first (members of CUPS' SystemGroup: sys root wheel on Arch), then the helper."""
    rc, _, err = _run(["lpadmin"] + args, 60)
    if rc == 0:
        return {"ok": True}
    if helper_args:
        # not allowed as this user (not in CUPS' SystemGroup): the same change as root after the password
        # prompt (delay-sys-helper printer-add / printer-remove; this fallback never ran before: the check
        # looked for helper commands that did not exist)
        rc, _, err2 = _run(["pkexec", HELPER] + helper_args, 600)
        if rc == 0:
            return {"ok": True}
        if rc in (126, 127):
            return {"ok": False, "cancelled": True}
        err = err2 or err
    return {"ok": False, "msg": err}


def state():
    if not have("lpstat"):
        return {"cups": False, "printers": [], "default": "", "sane": have("scanimage")}
    (_, plist, _), (_, rest, _) = parallel(lambda: _run(["lpstat", "-l", "-p"]),
                                           lambda: _run(["lpstat", "-d", "-o", "-v"]))
    printers, cur = [], None
    for line in plist.splitlines():
        m = re.match(r"printer (\S+) (?:is (idle)|(now printing)|(disabled))", line)
        if m:
            cur = {"name": m.group(1), "state": "idle" if m.group(2) else "printing" if m.group(3) else "stopped",
                   "desc": "", "location": "", "model": "", "uri": "", "jobs": 0, "reason": ""}
            printers.append(cur)
            continue
        if cur is None:
            continue
        s = line.strip()
        if s.startswith("Description:"):
            cur["desc"] = s.split(":", 1)[1].strip()
        elif s.startswith("Location:"):
            cur["location"] = s.split(":", 1)[1].strip()
        elif s.startswith("Interface:"):
            cur["model"] = os.path.basename(s.split(":", 1)[1].strip())
        elif line.startswith("\t") and not line.startswith("\t\t") and ":" not in s and s and cur["state"] == "stopped":
            cur["reason"] = s          # the line under a disabled printer says why
    byname = {p["name"]: p for p in printers}
    default = ""
    for line in rest.splitlines():
        m = re.match(r"system default destination: (\S+)", line)
        if m:
            default = m.group(1)
            continue
        m = re.match(r"device for (\S+): (\S+)", line)
        if m:
            if m.group(1) in byname:
                byname[m.group(1)]["uri"] = m.group(2)
            continue
        m = re.match(r"(\S+)-\d+\s", line)             # a job: "<printer>-<id>  user  size  date"
        if m and m.group(1) in byname:
            byname[m.group(1)]["jobs"] += 1
    for p in printers:
        u = p["uri"]
        p["kind"] = "usb" if u.startswith("usb:") else "net" if re.match(r"(ipps?|dnssd|socket|lpd|http)", u) else "other"
    printers.sort(key=lambda p: (p["name"] != default, p["name"].lower()))
    return {"cups": True, "printers": printers, "default": default, "sane": have("scanimage")}


def set_default(name):
    rc, _, _ = _run(["lpoptions", "-d", name])         # per user (~/.cups/lpoptions), no rights needed
    return {"ok": rc == 0}


def clear_queue(name):
    rc, _, err = _run(["cancel", "-a", name])
    return {"ok": rc == 0, "msg": err}


def test_page(name):
    src = TESTPAGE if os.path.exists(TESTPAGE) else None
    if not src:
        return {"ok": False, "msg": "no test page"}
    rc, _, err = _run(["lp", "-d", name, "-t", "DelayOS test page", src])
    return {"ok": rc == 0, "msg": err}


def remove(name):
    return _admin(["-x", name], ["printer-remove", name])


def _safe_name(s):
    n = re.sub(r"[^A-Za-z0-9_-]+", "_", s).strip("_")[:120]
    return n or "Printer"


def discover():
    """Printers the CUPS backends can see right now (network via mDNS / IPP, USB), not yet added."""
    if not have("lpinfo"):
        return {"ok": False, "devices": []}
    rc, o, _ = _run(["lpinfo", "-l", "--timeout", "6", "--include-schemes", "dnssd,ipp,ipps,usb", "-v"], 30)
    devs, cur = [], None
    for line in o.splitlines():
        m = re.match(r"Device: uri = (\S+)", line)
        if m:
            cur = {"uri": m.group(1), "info": "", "make": "", "id": ""}
            devs.append(cur)
            continue
        if cur is None:
            continue
        k, _, v = line.strip().partition(" = ")
        if k == "info":
            cur["info"] = v
        elif k == "make-and-model":
            cur["make"] = v
        elif k == "device-id":
            cur["id"] = v
    have_uris = set(p["uri"] for p in state()["printers"])
    out, seen = [], set()
    for d in devs:
        u = d["uri"]
        if "://" not in u or u in have_uris:
            continue                                 # bare backend names ("usb", "ipp") and printers already added
        label = d["info"] or d["make"] or u
        key = (label, u.split(":", 1)[0])
        if key in seen:
            continue
        seen.add(key)
        out.append({"uri": u, "name": label, "make": d["make"] if d["make"] != "Unknown" else "",
                    "id": d["id"], "kind": "usb" if u.startswith("usb:") else "net",
                    "driverless": u.startswith(("dnssd:", "ipp:", "ipps:")) or "IPP" in d["id"].upper()})
    out.sort(key=lambda d: (not d["driverless"], d["name"].lower()))
    return {"ok": rc == 0 or bool(out), "devices": out}


def _driver_for(dev_id):
    """First driver CUPS offers for a printer's IEEE 1284 device id (USB printers without IPP)."""
    if not dev_id:
        return ""
    rc, o, _ = _run(["lpinfo", "--device-id", dev_id, "-m"], 30)
    for line in o.splitlines():
        m = line.split(" ", 1)[0]
        if m and m not in ("raw", "everywhere"):
            return m
    return ""


def add(uri, name, dev_id=""):
    pname = _safe_name(name)
    existing = set(p["name"] for p in state()["printers"])
    base, i = pname, 2
    while pname in existing:
        pname = "%s_%d" % (base, i)
        i += 1
    models = ["everywhere"]
    if uri.startswith("usb:"):
        d = _driver_for(dev_id)
        models = ([d] if d else []) + models
    r = {"ok": False, "msg": ""}
    for m in models:
        r = _admin(["-p", pname, "-E", "-v", uri, "-m", m, "-D", name[:120]], ["printer-add", pname, uri, m, name[:120]])
        if r.get("cancelled"):
            return r                                  # password prompt closed: no second prompt for the next model
        if r["ok"]:
            if not state()["default"]:
                set_default(pname)
            return {"ok": True, "name": pname}
    return {"ok": False, "msg": r.get("msg", ""), "noDriver": True}


def scanners():
    if not have("scanimage"):
        return {"sane": False, "devices": []}
    rc, o, _ = _run(["scanimage", "-f", "%d\t%v %m\t%t%n"], 30)
    devs = []
    for line in o.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and parts[0]:
            devs.append({"dev": parts[0], "name": parts[1].strip(), "type": parts[2] if len(parts) > 2 else ""})
    return {"sane": True, "devices": devs}
