# 하는 일: 화면 설정을 읽고 바꿔요. 해상도, 주사율, 배율, 방향, VRR, HDR, 야간 모드, 밝기.
# 부르는 곳: settings/qml/pages/Display.qml ("sb.display.<함수>" 이름으로 불러요).
"""Display: kscreen-doctor (outputs, modes, scale, rotation), KWin night light, brightness."""
import json
import os
import re
import subprocess
import time
from syskit import sh, out, kread, kwrite, parallel

ROT = {1: "normal", 2: "left", 4: "inverted", 8: "right"}

# Every common resolution (16:9, 16:10, 4:3, 5:4, 21:9, 32:9). A size the monitor does not list itself is offered
# too, up to the monitor's largest size, and added as a KWin custom mode (CVT reduced blanking) when picked
# (kscreen-doctor addCustomMode, Plasma 6.4+). The monitor gets the same refresh rate as now, so a 1440 × 1080
# stretched mode on a 240 Hz screen stays at 240 Hz. A picked mode that the monitor shows as black goes back by itself
# after REVERT_S seconds unless it is kept (confirm_mode), like Windows' "Keep these display settings?".
COMMON = [
    (640, 480), (720, 480), (720, 576), (800, 600), (1024, 576), (1024, 768), (1152, 648), (1152, 864),
    (1176, 664), (1280, 720), (1280, 768), (1280, 800), (1280, 960), (1280, 1024), (1360, 768), (1366, 768),
    (1440, 900), (1440, 1080), (1600, 900), (1600, 1024), (1600, 1200), (1680, 1050), (1720, 1080), (1768, 992),
    (1920, 1080), (1920, 1200), (1920, 1440), (2048, 1152), (2048, 1536), (2160, 1440), (2256, 1504),
    (2304, 1440), (2560, 1080), (2560, 1440), (2560, 1600), (2560, 1920), (2560, 2048), (2880, 1620),
    (2880, 1800), (3000, 2000), (3200, 1800), (3440, 1440), (3840, 1080), (3840, 1600), (3840, 2160),
    (3840, 2400), (4096, 2160), (5120, 1440), (5120, 2160), (5120, 2880), (7680, 2160), (7680, 4320),
]
REVERT_S = 20   # the page counts down 15 s and reverts itself; this is the fallback when Settings is gone


def _json():
    rc, o = sh(["kscreen-doctor", "-j"], 10)
    try:
        return json.loads(o)
    except Exception:
        return None


def _out(data, name):
    for op in (data or {}).get("outputs", []):
        if op.get("name") == name:
            return op
    return None


def _size(m):
    return m["size"]["width"], m["size"]["height"]


def _pick(modes, w, h, rate):
    """the mode of size w×h nearest to `rate` (a tie goes to the faster one); None when the size has none"""
    c = [m for m in modes if _size(m) == (int(w), int(h))]
    if not c:
        return None
    rate = float(rate or 0)
    if rate <= 0:
        return max(c, key=lambda m: m.get("refreshRate", 0))
    return min(c, key=lambda m: (abs(m.get("refreshRate", 0) - rate), -m.get("refreshRate", 0)))


def _geom(op):
    """an output's place on the desktop in logical pixels: x, y, width, height (mode size / scale, turned for portrait)"""
    allm = op.get("modes", [])
    cur = str(op.get("currentModeId"))
    m = next((m for m in allm if str(m["id"]) == cur), None)
    if m is None:
        pref = (op.get("preferredModes") or [""])[0] if isinstance(op.get("preferredModes"), list) else ""
        m = next((m for m in allm if str(m["id"]) == str(pref)), allm[0] if allm else None)
    w, h = _size(m) if m else (1920, 1080)
    sc = float(op.get("scale", 1.0) or 1.0)
    if op.get("rotation", 1) in (2, 8):
        w, h = h, w
    pos = op.get("pos") or {}
    return int(pos.get("x", 0)), int(pos.get("y", 0)), int(round(w / sc)), int(round(h / sc))


def _side(g, p):
    """where output g is next to the main output p: left / right / above / below, "" when they overlap (mirrored)"""
    x, y, w, h = g
    px, py, pw, ph = p
    if x >= px + pw: return "right"
    if x + w <= px: return "left"
    if y >= py + ph: return "below"
    if y + h <= py: return "above"
    return ""


def outputs():
    data = _json()
    if data is None:
        return {"outputs": [], "error": "kscreen-doctor"}
    conn = [op for op in data.get("outputs", []) if op.get("connected", True)]
    prim = next((op for op in conn if op.get("priority", 0) == 1), conn[0] if conn else None)
    pg = _geom(prim) if prim else None
    res = []
    for op in data.get("outputs", []):
        if not op.get("connected", True):
            continue
        allm = op.get("modes", [])
        cur = str(op.get("currentModeId"))
        curm = next((m for m in allm if str(m["id"]) == cur), None)
        curmode = None
        if curm:
            w, h = _size(curm)
            curmode = {"id": curm["id"], "w": w, "h": h, "r": round(curm.get("refreshRate", 60), 2),
                       "label": "%d × %d" % (w, h)}
        # One entry per size. It used to be the first mode kscreen-doctor listed for that size, and that is
        # usually the 60 Hz one: picking a resolution dropped a 144/165/240 Hz screen to 60 Hz. The rate is now
        # chosen when the size is set (set_mode: the current rate, else the nearest, else the fastest).
        # 해상도마다 가장 빠른 주사율의 모드 하나만 남겨요.
        sizes = {}
        for m in allm:
            k = _size(m)
            if k not in sizes or m.get("refreshRate", 0) > sizes[k].get("refreshRate", 0):
                sizes[k] = m
        maxw = max([k[0] for k in sizes] or [0])
        maxh = max([k[1] for k in sizes] or [0])
        modes = [{"id": m["id"], "w": k[0], "h": k[1], "r": round(m.get("refreshRate", 60), 2),
                  "label": "%d × %d" % k, "custom": False} for k, m in sizes.items()]
        for (w, h) in COMMON:
            if (w, h) not in sizes and w <= maxw and h <= maxh:
                modes.append({"id": "", "w": w, "h": h, "r": 0, "label": "%d × %d" % (w, h), "custom": True})
        modes.sort(key=lambda m: (-(m["w"] * m["h"]), -m["w"]))
        # the native (preferred) size first, as "권장"
        pref = str((op.get("preferredModes") or [""])[0]) if isinstance(op.get("preferredModes"), list) else ""
        prefm = next((m for m in allm if str(m["id"]) == pref), None)
        if prefm:
            pk = _size(prefm)
            modes.sort(key=lambda m: 0 if (m["w"], m["h"]) == pk else 1)
        rates = []
        if curmode:
            seen = set()
            for m in sorted(allm, key=lambda m: -m.get("refreshRate", 0)):
                if _size(m) != (curmode["w"], curmode["h"]):
                    continue
                r = round(m.get("refreshRate", 60))
                if r in seen:
                    continue
                seen.add(r)
                rates.append(r)
        res.append({
            "name": op.get("name"), "id": op.get("id"),
            "enabled": op.get("enabled", True),
            "primary": op.get("priority", 0) == 1,
            "scale": op.get("scale", 1.0),
            "rotation": ROT.get(op.get("rotation", 1), "normal"),
            "current": curmode, "modes": modes, "rates": rates,
            # kscreen-doctor -j writes "vrrPolicy", "hdr" and "wcg" only for an output that has the capability
            # (libkscreen ConfigSerializer): their presence is the capability
            "vrr": op.get("vrrPolicy", 0), "vrrCapable": "vrrPolicy" in op,
            "hdr": bool(op.get("hdr", False)), "hdrCapable": "hdr" in op,
            "wcg": bool(op.get("wcg", False)), "wcgCapable": "wcg" in op,
            "type": op.get("type", ""),
            # several displays: where this one is next to the main display (the page's "위치" list)
            "side": _side(_geom(op), pg) if pg and op is not prim and op.get("enabled", True) else "",
        })
    return {"outputs": res}


def _keep_file(token):
    return os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "delay-display-keep." + token)


# 되돌리기는 따로 띄운 작은 셸이 맡아요. 화면이 까맣게 나오거나 설정 창이 닫혀도 예전 화면으로 돌아와요.
def _arm_revert(name, old_id):
    """puts mode old_id back on `name` after REVERT_S s unless confirm_mode(token) ran; a process of its own, so
    it also runs when the screen is black and Settings is closed"""
    token = "%d%d" % (os.getpid(), int(time.time() * 1000))
    keep = _keep_file(token)
    script = 'sleep %d; if [ -e "$1" ]; then rm -f "$1"; else kscreen-doctor "output.$2.mode.$3"; fi' % REVERT_S
    try:
        subprocess.Popen(["sh", "-c", script, "delay-display-revert", keep, name, str(old_id)],
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         start_new_session=True)
    except Exception:
        return ""
    return token


def confirm_mode(token):
    if token and re.fullmatch(r"[0-9]+", str(token)):
        try:
            open(_keep_file(str(token)), "w").close()
        except Exception:
            return {"ok": False}
    return {"ok": True}


def revert_mode(name, old_id):
    rc, _ = sh(["kscreen-doctor", "output.%s.mode.%s" % (name, old_id)], 15)
    return {"ok": rc == 0}


# 순서가 중요해요: 지금 모드를 기억 → (모니터에 없는 해상도면 먼저 추가) → 바꾸기 → 되돌리기 예약.
def set_mode(name, w, h, rate):
    """size w×h at the rate nearest to `rate` (pass the current rate: a resolution change keeps 144/165/240 Hz).
    A size the monitor does not list is added as a custom mode first. Returns the mode it was on before and a
    revert token: the page asks "keep?" and calls confirm_mode, else the old mode comes back after REVERT_S s."""
    data = _json()
    op = _out(data, name)
    if not op:
        return {"ok": False, "error": "no output"}
    old = str(op.get("currentModeId"))
    oldm = next((m for m in op.get("modes", []) if str(m["id"]) == old), None)
    if not rate and oldm:
        rate = oldm.get("refreshRate", 0)
    m = _pick(op.get("modes", []), w, h, rate)
    custom = False
    if m is None:
        mhz = int(round(float(rate or (oldm or {}).get("refreshRate", 60)) * 1000))
        rc, _ = sh(["kscreen-doctor", "output.%s.addCustomMode.%d.%d.%d.reduced" % (name, int(w), int(h), mhz)], 15)
        if rc != 0:
            return {"ok": False, "error": "custom mode"}
        op = _out(_json(), name)
        m = _pick((op or {}).get("modes", []), w, h, rate)
        if m is None:
            return {"ok": False, "error": "custom mode"}
        custom = True
    if str(m["id"]) == old:
        return {"ok": True, "old": old, "token": ""}
    rc, _ = sh(["kscreen-doctor", "output.%s.mode.%s" % (name, m["id"])], 15)
    if rc != 0:
        return {"ok": False}
    token = _arm_revert(name, old)
    return {"ok": True, "old": old, "token": token, "custom": custom,
            "rate": round(m.get("refreshRate", 0))}


def set_rate(name, rate):
    """same size, another refresh rate (by mode id: "WxH@R" matched 59.94 and 60 alike)"""
    data = _json()
    op = _out(data, name)
    if not op:
        return {"ok": False}
    old = str(op.get("currentModeId"))
    oldm = next((m for m in op.get("modes", []) if str(m["id"]) == old), None)
    if not oldm:
        return {"ok": False}
    w, h = _size(oldm)
    m = _pick(op.get("modes", []), w, h, rate)
    if m is None or str(m["id"]) == old:
        return {"ok": m is not None, "old": old, "token": ""}
    rc, _ = sh(["kscreen-doctor", "output.%s.mode.%s" % (name, m["id"])], 15)
    if rc != 0:
        return {"ok": False}
    return {"ok": True, "old": old, "token": _arm_revert(name, old)}


def set_scale(name, scale):
    rc, _ = sh(["kscreen-doctor", "output.%s.scale.%s" % (name, scale)], 15)
    return {"ok": rc == 0}


def set_rotation(name, rot):
    rc, _ = sh(["kscreen-doctor", "output.%s.rotation.%s" % (name, rot)], 15)
    return {"ok": rc == 0}


def set_vrr(name, policy):
    rc, _ = sh(["kscreen-doctor", "output.%s.vrrpolicy.%s" % (name, policy)], 15)
    return {"ok": rc == 0}


def _onoff(name, key, on):
    """HDR / wide colour gamut (kscreen-doctor output.<name>.hdr|wcg.enable|disable); only for an output that reports
    the capability (the page shows the switch only then). Off by default: KWin gives a new output HDR off (generateConfig)."""
    op = _out(_json(), name)
    if not op or key not in op:
        return {"ok": False, "error": "unsupported"}
    rc, _ = sh(["kscreen-doctor", "output.%s.%s.%s" % (name, key, "enable" if on else "disable")], 15)
    return {"ok": rc == 0}


def set_hdr(name, on):
    return _onoff(name, "hdr", on)


def set_wcg(name, on):
    return _onoff(name, "wcg", on)


def set_primary(name, on=True):
    """the main display: the taskbar, new windows and full-screen games go there (KScreen priority 1)"""
    rc, _ = sh(["kscreen-doctor", "output.%s.priority.1" % name], 15)
    return {"ok": rc == 0}


def set_enabled(name, on):
    """turn a display on or off; the last display that is on cannot be turned off (the screen would go black)"""
    data = _json()
    op = _out(data, name)
    if not op:
        return {"ok": False, "error": "unknown"}
    if not on:
        others = [o for o in data.get("outputs", []) if o.get("connected", True) and o.get("enabled", True) and o.get("name") != name]
        if not others:
            return {"ok": False, "error": "last"}
    rc, _ = sh(["kscreen-doctor", "output.%s.%s" % (name, "enable" if on else "disable")], 15)
    return {"ok": rc == 0}


def set_position(name, side):
    """put a display left of / right of / above / below the main display, edges touching and tops (or left edges)
    lined up, like dragging it there in Windows. All displays are then moved together so none is at a negative
    position (KWin's own arrangement starts at 0,0)."""
    if side not in ("left", "right", "above", "below"):
        return {"ok": False, "error": "side"}
    data = _json()
    conn = [op for op in (data or {}).get("outputs", []) if op.get("connected", True) and op.get("enabled", True)]
    me = next((op for op in conn if op.get("name") == name), None)
    prim = next((op for op in conn if op.get("priority", 0) == 1), None)
    if not me or not prim or me is prim:
        return {"ok": False, "error": "unknown"}
    px, py, pw, ph = _geom(prim)
    _, _, w, h = _geom(me)
    new = {"left": (px - w, py), "right": (px + pw, py), "above": (px, py - h), "below": (px, py + ph)}[side]
    pos = {op["name"]: _geom(op)[:2] for op in conn}
    pos[name] = new
    dx = -min(p[0] for p in pos.values())
    dy = -min(p[1] for p in pos.values())
    args = ["output.%s.position.%d,%d" % (n, x + dx, y + dy) for n, (x, y) in pos.items()]
    rc, _ = sh(["kscreen-doctor"] + args, 15)
    return {"ok": rc == 0}


def nightlight():
    active = kread("kwinrc", "NightColor", "Active", "false") == "true"
    try:
        temp = int(kread("kwinrc", "NightColor", "NightTemperature", "4500") or 4500)
    except ValueError:
        temp = 4500
    mode = kread("kwinrc", "NightColor", "Mode", "Automatic")
    return {"active": active, "temp": temp, "mode": mode}


def set_nightlight(active, temp=None):
    kwrite("kwinrc", "NightColor", "Active", "true" if active else "false")
    if temp:
        kwrite("kwinrc", "NightColor", "NightTemperature", int(temp))
    sh(["qdbus6", "org.kde.KWin", "/KWin", "reconfigure"])
    return {"ok": True}


def _bright_path():
    return ["qdbus6", "org.kde.Solid.PowerManagement",
            "/org/kde/Solid/PowerManagement/Actions/BrightnessControl"]


def brightness():
    p = _bright_path()
    # 주의(성능): 이걸 바꾸면 느려져요 — 최대 밝기와 지금 밝기를 동시에 물어봐요. 차례로 물으면 두 배로 걸려요.
    mx, cur = parallel(lambda: out(p + ["brightnessMax"]), lambda: out(p + ["brightness"]))
    try:
        return {"available": int(mx) > 0, "value": int(cur) / int(mx)}
    except Exception:
        return {"available": False, "value": 1.0}


def set_brightness(v):
    p = _bright_path()
    try:
        mx = int(out(p + ["brightnessMax"]))
        sh(p + ["setBrightnessSilent", str(int(round(float(v) * mx)))])
    except Exception:
        pass
    return {"ok": True}
