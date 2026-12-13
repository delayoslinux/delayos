# 하는 일: 마우스와 터치패드 설정을 읽고 바꿔요. 포인터 속도, 스크롤, 왼손 버튼, 탭 클릭, 가속 끄기.
# 부르는 곳: settings/qml/pages/Mouse.qml ("sb.inputdev.<함수>" 이름으로 불러요).
"""Mouse & touchpad via KWin's InputDevice D-Bus API (live) + kcminputrc (persistent).

KWin reads kcminputrc group [Libinput][<vendor>][<product>][<name>] at start; we set the D-Bus
properties for immediate effect and write the same keys so they survive a re-login.
Pointer speed: KWin pointerAcceleration -1..1. Scrolling speed: scrollFactor 0.1..3 (we map 0..1).
"""
import json
import os
import re
from syskit import sh, out, kwrite, parallel

IFACE = "org.kde.KWin.InputDevice"


def _get(path, prop):
    o = out(["busctl", "--user", "get-property", "org.kde.KWin", path, IFACE, prop])
    # e.g. 'b true', 'd 0.2', 's "name"', 'u 1133'
    parts = o.split(" ", 1)
    if len(parts) < 2:
        return None
    t, v = parts
    if t == "b":
        return v == "true"
    if t == "d":
        return float(v)
    if t in ("u", "i", "x", "t"):
        return int(v)
    if t == "s":
        return v.strip('"')
    return v


def _set(path, prop, typ, val):
    if typ == "b":
        val = "true" if val else "false"
    sh(["busctl", "--user", "set-property", "org.kde.KWin", path, IFACE, prop, typ, str(val)])


def _all(path):
    """Every property of one device in one busctl call (Properties.GetAll), or None when that fails."""
    rc, o = sh(["busctl", "--user", "--json=short", "call", "org.kde.KWin", path,
                "org.freedesktop.DBus.Properties", "GetAll", "s", IFACE], 10)
    if rc != 0:
        return None
    try:
        return {k: v["data"] for k, v in json.loads(o)["data"][0].items()}
    except Exception:
        return None


def _val(d, prop):
    """A property of a device from _devices(): from its GetAll answer, else one busctl call for it."""
    props = d.get("props")
    if props is not None and prop in props:
        return props[prop]
    return _get(d["path"], prop)


def _devices():
    # One GetAll per device, side by side (a PC has 10 to 20 input devices). It was one busctl process per
    # property: "pointer" for every device, then name, vendor, product, touchpad and four settings per
    # pointer, one after the other.
    o = out(["busctl", "--user", "get-property", "org.kde.KWin", "/org/kde/KWin/InputDevice",
             "org.kde.KWin.InputDeviceManager", "devicesSysNames"])
    names = re.findall(r'"([^"]+)"', o)
    paths = ["/org/kde/KWin/InputDevice/" + n for n in names]
    # 주의(성능): 이걸 바꾸면 느려져요 — 장치마다 값을 한 번에(GetAll) 동시에 읽어요. 값마다 따로 부르면 수십 번 실행돼요.
    alls = parallel(*[(lambda p=p: _all(p)) for p in paths])
    devs = []
    for n, p, props in zip(names, paths, alls):
        d = {"path": p, "props": props}
        if not _val(d, "pointer"):
            continue
        d.update({"sys": n, "name": _val(d, "name") or n,
                  "vendor": _val(d, "vendor") or 0, "product": _val(d, "product") or 0,
                  "touchpad": bool(_val(d, "touchpad"))})
        devs.append(d)
    return devs


def _group(d):
    return ["Libinput", str(d["vendor"]), str(d["product"]), d["name"]]


def state():
    devs = _devices()
    mice = [d for d in devs if not d["touchpad"]]
    pads = [d for d in devs if d["touchpad"]]
    res = {"hasMouse": bool(mice), "hasTouchpad": bool(pads)}
    if mice:
        d = mice[0]
        res["mouse"] = {
            "leftHanded": bool(_val(d, "leftHanded")),
            "accel": _val(d, "pointerAcceleration") or 0.0,
            "natural": bool(_val(d, "naturalScroll")),
            "scroll": _val(d, "scrollFactor") or 1.0,
            # 게이밍(원시 입력): libinput's flat acceleration profile = the pointer moves exactly as far as the mouse
            # reports (speed slider still scales it), no acceleration curve
            "flat": bool(_val(d, "pointerAccelerationProfileFlat")),
            "flatSupported": any(bool(_val(m, "supportsPointerAccelerationProfileFlat")) for m in mice),
            # left + right pressed together = middle click (mice without a wheel button)
            "middle": bool(_val(d, "middleEmulation")),
            "middleSupported": any(bool(_val(m, "supportsMiddleEmulation")) for m in mice),
        }
    if pads:
        d = pads[0]
        res["touchpad"] = {
            "tap": bool(_val(d, "tapToClick")),
            "accel": _val(d, "pointerAcceleration") or 0.0,
            "natural": bool(_val(d, "naturalScroll")),
            "scroll": _val(d, "scrollFactor") or 1.0,
            "dwt": bool(_val(d, "disableWhileTyping")),
            "dwtSupported": any(bool(_val(p, "supportsDisableWhileTyping")) for p in pads),
        }
    return res


KEYS = {  # prop -> (dbus type, kcminputrc key)
    "leftHanded": ("b", "LeftHanded"),
    "pointerAcceleration": ("d", "PointerAcceleration"),
    "naturalScroll": ("b", "NaturalScroll"),
    "scrollFactor": ("d", "ScrollFactor"),
    "tapToClick": ("b", "TapToClick"),
    "middleEmulation": ("b", "MiddleButtonEmulation"),
    "disableWhileTyping": ("b", "DisableWhileTyping"),
}


# 바로 적용하고(D-Bus) 설정 파일(kcminputrc)에도 써요. 그래야 다시 로그인해도 남아요.
def set_prop(touchpad, prop, value):
    typ, key = KEYS[prop]
    for d in _devices():
        if d["touchpad"] != bool(touchpad):
            continue
        _set(d["path"], prop, typ, value)
        kwrite("kcminputrc", _group(d), key, ("true" if value else "false") if typ == "b" else round(float(value), 3))
    return {"ok": True}


def set_flat(on):
    """Flat ("게이밍(원시 입력)") or adaptive acceleration for every mouse that offers both (not touchpads). KWin
    writes the choice to kcminputrc itself (PointerAccelerationProfile), so it stays after a re-login.
    Game mode (delay-gamemode) switches adaptive mice to flat while it is on and back when it ends; a choice made
    here meanwhile wins: its "flat=" lines go from game mode's state file, so ending game mode does not undo it."""
    ok = False
    for d in _devices():
        if d["touchpad"] or not _val(d, "supportsPointerAccelerationProfileFlat"):
            continue
        _set(d["path"], "pointerAccelerationProfileFlat", "b", bool(on))
        ok = True
    # 게임 모드 상태 파일에서 flat= 줄을 지워요. 게임 모드가 끝날 때 여기서 고른 값을 되돌리지 않게 하려는 거예요.
    st = os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/run/user/%d" % os.getuid(), "delay-gaming")
    try:
        with open(st) as f:
            lines = f.readlines()
        keep = [l for l in lines if not l.startswith("flat=")]
        if keep != lines:
            with open(st, "w") as f:
                f.writelines(keep)
    except OSError:
        pass
    return {"ok": ok}
