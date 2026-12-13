# 하는 일: pactl로 소리 장치 목록을 읽고 볼륨, 음소거, 기본 장치를 바꿔요.
# 부르는 곳: settings/qml/pages/Sound.qml이 win.call("sb.sound.…")로 불러요.
"""Sound: PipeWire through pactl (JSON output)."""
import json
from syskit import sh, out, parallel


def _list(kind):
    rc, o = sh(["pactl", "-f", "json", "list", kind], 8)
    try:
        return json.loads(o)
    except Exception:
        return []


def _vol(d):
    try:
        vals = [int(str(v["value_percent"]).rstrip("%")) for v in d.get("volume", {}).values()]
        return max(vals) / 100.0 if vals else 0
    except Exception:
        return 0


def devices():
    # 주의(성능): 이걸 바꾸면 느려져요 — pactl 네 개를 동시에 돌려요. 차례로 돌리면 페이지가 그만큼 늦게 채워져요.
    # four pactl processes, side by side
    dsink, dsrc, lsinks, lsrcs = parallel(lambda: out(["pactl", "get-default-sink"]), lambda: out(["pactl", "get-default-source"]),
                                          lambda: _list("sinks"), lambda: _list("sources"))
    sinks = [{"name": s["name"], "desc": s.get("description", s["name"]), "volume": _vol(s),
              "mute": s.get("mute", False), "default": s["name"] == dsink}
             for s in lsinks]
    srcs = [{"name": s["name"], "desc": s.get("description", s["name"]), "volume": _vol(s),
             "mute": s.get("mute", False), "default": s["name"] == dsrc}
            for s in lsrcs if not s["name"].endswith(".monitor")]
    return {"sinks": sinks, "sources": srcs}


def set_volume(kind, name, v):
    sh(["pactl", "set-%s-volume" % kind, name, "%d%%" % int(round(float(v) * 100))])
    return {"ok": True}


def set_mute(kind, name, m):
    sh(["pactl", "set-%s-mute" % kind, name, "1" if m else "0"])
    return {"ok": True}


def set_default(kind, name):
    sh(["pactl", "set-default-%s" % kind, name])
    return {"ok": True}


# ---- 앱별 볼륨, 장치 프로필 (KDE 소리 창에 있던 것; 설정 › 시스템 › 소리) ----------------------------------
def _num(x):
    """pactl JSON gives the index as a number (or, in older builds, a string)."""
    try:
        return int(x)
    except (TypeError, ValueError):
        return -1


def apps():
    """Every stream that plays now (pactl sink-inputs), one row each: id, app name, icon, volume, mute.
    Streams of the sound system itself (event sounds, the volume feedback beep) are left out."""
    res = []
    for s in _list("sink-inputs"):
        p = s.get("properties", {}) or {}
        if p.get("media.role") == "event" or p.get("application.id") == "org.kde.plasma.volumefeedback":
            continue
        i = _num(s.get("index"))
        if i < 0:
            continue
        name = p.get("application.name") or p.get("application.process.binary") or p.get("media.name") or "?"
        res.append({"id": i, "name": name, "icon": p.get("application.icon_name") or "",
                    "media": p.get("media.name") or "", "volume": _vol(s), "mute": bool(s.get("mute", False))})
    res.sort(key=lambda a: a["name"].lower())
    return res


def set_app_volume(i, v):
    rc, _ = sh(["pactl", "set-sink-input-volume", str(int(i)), "%d%%" % max(0, min(150, int(round(float(v) * 100))))])
    return {"ok": rc == 0}


def set_app_mute(i, m):
    rc, _ = sh(["pactl", "set-sink-input-mute", str(int(i)), "1" if m else "0"])
    return {"ok": rc == 0}


def cards():
    """Sound cards and the profiles they can use now (stereo, surround 5.1, HDMI, headset with microphone,
    off ...): name, description, active profile, profiles [{name, desc}]. Profiles the card reports as
    not available (nothing plugged in) are left out, the active one always stays."""
    res = []
    for c in _list("cards"):
        p = c.get("properties", {}) or {}
        act = c.get("active_profile") or ""
        profs = []
        for pn, pd in (c.get("profiles") or {}).items():
            if not isinstance(pd, dict):
                continue
            if pn != act and pd.get("available") is False:
                continue
            profs.append({"name": pn, "desc": pd.get("description") or pn, "prio": _num(pd.get("priority"))})
        # "off" last, the others by the card's own priority (highest first)
        profs.sort(key=lambda x: (x["name"] == "off", -x["prio"]))
        if len(profs) < 2:
            continue                     # one profile: nothing to choose
        res.append({"name": c.get("name", ""), "desc": p.get("device.description") or c.get("name", ""),
                    "active": act, "profiles": [{"name": x["name"], "desc": x["desc"]} for x in profs]})
    return res


def set_profile(card, profile):
    rc, _ = sh(["pactl", "set-card-profile", str(card), str(profile)], 15)
    return {"ok": rc == 0}
