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
