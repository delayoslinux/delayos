# 하는 일: 고급 소리 설정의 뒷단이에요. 사운드 카드별 프로필, 장치별 포트와 볼륨, 100% 넘는 볼륨 허용,
# 시스템 소리(알림 소리) 볼륨과 켜기/끄기, 볼륨을 바꿀 때 나는 소리를 읽고 바꿔요. (12-10: KDE의 kcm_pulseaudio 창 대신)
# 부르는 곳: settings/qml/pages/SoundAdvanced.qml이 win.call("sb.soundadv.…")로 불러요.
"""Advanced sound: PipeWire through pactl (JSON), pw-metadata (stream restore) and plasmaparc."""
import json
import re
from syskit import sh, kread, parallel
from .sound import _list, _vol, _num

PARC = "plasmaparc"
# pipewire-pulse keeps plasma-pa's "system sounds" entry (sink-input-by-media-role:event) in the
# route-settings metadata under this key (ext-stream-restore maps the role "event" to "Notification")
EVENT_KEY = "restore.stream.Output/Audio.media.role:Notification"


def _bool(v, d):
    v = str(v).strip().lower()
    return d if v == "" else v in ("true", "1", "yes")


def _raise():
    return _bool(kread(PARC, "General", "RaiseMaximumVolume", ""), False)


def _ports(d):
    res = []
    for p in d.get("ports") or []:
        if not isinstance(p, dict) or not p.get("name"):
            continue
        res.append({"name": p["name"], "desc": p.get("description") or p["name"],
                    "off": p.get("availability") == "not available"})
    return res


def _dev(d, kind):
    p = d.get("properties", {}) or {}
    return {"kind": kind, "name": d.get("name", ""), "desc": d.get("description") or d.get("name", ""),
            "volume": _vol(d), "mute": bool(d.get("mute", False)), "ports": _ports(d),
            "port": d.get("active_port") or "",
            "_card": [str(d.get("card", "")), str(p.get("device.id", "")), str(p.get("device.name", ""))]}


def _event():
    """The system sounds entry: (key, volume 0..1.5 as pulse shows it, mute, channels) or (None, 1, False, [])."""
    rc, o = sh(["pw-metadata", "-n", "route-settings"], 5)
    for l in o.splitlines():
        m = re.search(r"key:'([^']*media\.role:(?:Notification|event))'\s+value:'(.*)'\s+type:", l)
        if not m:
            continue
        try:
            v = json.loads(m.group(2))
        except Exception:
            continue
        vols = v.get("volumes") or ([v["volume"]] if "volume" in v else [])
        lin = max([float(x) for x in vols]) if vols else 1.0
        # stored linear (cubic), pulse shows the cube root
        return m.group(1), round(max(0.0, lin) ** (1.0 / 3.0), 3), bool(v.get("mute", False)), v.get("channels") or []
    return None, 1.0, False, []


def state():
    """Cards with their profiles and devices (port, volume), the plasma-pa options, the system sounds entry."""
    cards, sinks, srcs, ev = parallel(lambda: _list("cards"), lambda: _list("sinks"), lambda: _list("sources"), _event)
    devs = [_dev(s, "sink") for s in sinks] + [_dev(s, "source") for s in srcs if not s.get("name", "").endswith(".monitor")]
    res, used = [], set()
    for c in cards:
        p = c.get("properties", {}) or {}
        ids = {str(c.get("index", "")), str(p.get("object.id", "")), str(c.get("name", ""))} - {""}
        act = c.get("active_profile") or ""
        profs = []
        for pn, pd in (c.get("profiles") or {}).items():
            if not isinstance(pd, dict) or (pn != act and pd.get("available") is False):
                continue
            profs.append({"name": pn, "desc": pd.get("description") or pn, "prio": _num(pd.get("priority"))})
        profs.sort(key=lambda x: (x["name"] == "off", -x["prio"]))
        mine = []
        for i, d in enumerate(devs):
            if i not in used and ids & set(d["_card"]):
                used.add(i)
                mine.append(d)
        res.append({"name": c.get("name", ""), "desc": p.get("device.description") or c.get("name", ""), "active": act,
                    "profiles": [{"name": x["name"], "desc": x["desc"]} for x in profs], "devices": mine})
    other = [d for i, d in enumerate(devs) if i not in used]      # virtual devices, Bluetooth before its card shows ...
    for d in devs:
        d.pop("_card", None)
    key, evol, emute, _ = ev
    return {"cards": res, "other": other, "raise": _raise(),
            "feedback": _bool(kread(PARC, "General", "AudioFeedback", ""), True),
            "event": {"known": key is not None, "volume": evol, "mute": emute}}


def set_port(kind, dev, port):
    if kind not in ("sink", "source"):
        return {"ok": False}
    rc, _ = sh(["pactl", "set-%s-port" % kind, str(dev), str(port)], 10)
    return {"ok": rc == 0}


def set_volume(kind, dev, v):
    if kind not in ("sink", "source"):
        return {"ok": False}
    top = 150 if _raise() else 100
    rc, _ = sh(["pactl", "set-%s-volume" % kind, str(dev), "%d%%" % max(0, min(top, int(round(float(v) * 100))))])
    return {"ok": rc == 0}


def _parc(key, on):
    # --notify: plasma-pa (tray volume, volume keys) reads it again
    rc, _ = sh(["kwriteconfig6", "--file", PARC, "--group", "General", "--key", key, "--type", "bool", "--notify",
                "true" if on else "false"])
    return rc == 0


def set_raise(on):
    ok = _parc("RaiseMaximumVolume", bool(on))
    if ok and not on:
        # turning it off: nothing stays above 100 %
        for kind, lst in (("sink", _list("sinks")), ("source", _list("sources"))):
            for d in lst:
                if _vol(d) > 1.0:
                    sh(["pactl", "set-%s-volume" % kind, d.get("name", ""), "100%"])
    return {"ok": ok}


def set_feedback(on):
    return {"ok": _parc("AudioFeedback", bool(on))}


def set_event(volume=None, mute=None):
    """System sounds volume (0..1) and mute, as plasma-pa's 'system sounds' slider does."""
    key, cur, cmute, ch = _event()
    v = cur if volume is None else max(0.0, min(1.0, float(volume)))
    m = cmute if mute is None else bool(mute)
    ch = ch or ["FL", "FR"]
    lin = round(v ** 3, 6)
    val = json.dumps({"mute": m, "volumes": [lin] * len(ch), "channels": ch})
    rc, _ = sh(["pw-metadata", "-n", "route-settings", "0", key or EVENT_KEY, val, "Spa:String:JSON"], 5)
    return {"ok": rc == 0}
