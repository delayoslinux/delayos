# 하는 일: 전역 단축키를 읽고 바꿔요. kglobalaccel(D-Bus)에 물어서 목록을 만들고, 키를 바꾸면 로그아웃 없이 바로 적용돼요.
# 명령 단축키(이름 + 명령 + 키)는 ~/.local/share/kglobalaccel 에 .desktop 파일을 만들어 kglobalaccel에 등록해요.
# (12-11: KDE의 kcm_keys 창 대신)
# 부르는 곳: settings/qml/pages/ShortcutEdit.qml이 win.call("sb.keys.…")로 불러요.
"""Global shortcut editor backend (org.kde.kglobalaccel over busctl).

D-Bus API used (KF6 kglobalacceld; on Wayland the service lives inside kwin_wayland):
  /kglobalaccel  org.kde.KGlobalAccel
      allComponents() -> ao
      setForeignShortcutKeys(as actionId, a(ai) keys)     what kcm_keys calls; the owner is told (yourShortcutsChanged)
      shortcutKeys(as actionId) -> a(ai)
      doRegister(as actionId), unregister(s component, s action) -> b
      blockGlobalShortcuts(b)                             while a key is being recorded
  /component/<name>  org.kde.kglobalaccel.Component
      allShortcutInfos() -> a(ssssssaiai)   action, friendly, component, component friendly, context, context friendly,
                                            keys, default keys (one Qt key int per key)
actionId = [component unique, action unique, component friendly, action friendly].
A key sequence is the struct (ai) with 4 ints (Qt key | modifiers, then 0 0 0).
Keys travel between QML and here as these ints; names ("Meta+Shift+S") are only made for showing and for files.
"""
import json
import os
import re
import threading

from syskit import sh, kwrite, parallel

DEST = "org.kde.kglobalaccel"
KGA = "org.kde.KGlobalAccel"
COMP = "org.kde.kglobalaccel.Component"
SKEL = "/etc/skel/.config/kglobalshortcutsrc"       # the DelayOS default keys (Windows 11 keys)
CMD_PREFIX = "delayos-cmd-"
_CMD_RE = re.compile(r"^delayos-cmd-[0-9a-f]{1,16}\.desktop$")

_SHIFT, _CTRL, _ALT, _META = 0x02000000, 0x04000000, 0x08000000, 0x10000000
_MODS = ((_META, "Meta"), (_CTRL, "Ctrl"), (_ALT, "Alt"), (_SHIFT, "Shift"))     # QKeySequence's order
_MODKEYS = {0x01000020: "Shift", 0x01000021: "Ctrl", 0x01000022: "Meta", 0x01000023: "Alt"}
_KEYMASK = 0x01FFFFFF
_UNKNOWN = 0x01FFFFFF

_lock = threading.RLock()          # one change at a time (the pool has several threads)
_cache = {}                        # id -> item (with the raw names and the current keys)
_blk = {"seq": -1, "on": False, "hook": False}

# Korean names of the actions we know (Windows 11 Settings wording, as on the 키보드 단축키 page)
_KO = {
    "kwin": {
        "Overview": "작업 보기",
        "Grid View": "격자 보기",
        "Walk Through Windows": "창 전환",
        "Walk Through Windows (Reverse)": "창 전환 (반대 방향)",
        "Walk Through Windows of Current Application": "같은 앱의 창 전환",
        "Walk Through Windows of Current Application (Reverse)": "같은 앱의 창 전환 (반대 방향)",
        "Window Close": "창 닫기",
        "Kill Window": "응답 없는 창 강제 종료",
        "Window Maximize": "창 최대화",
        "Window Maximize Vertical": "세로로 최대화",
        "Window Maximize Horizontal": "가로로 최대화",
        "Window Minimize": "창 최소화",
        "Window Fullscreen": "전체 화면",
        "Window Above Other Windows": "항상 위에 표시",
        "Window Below Other Windows": "항상 아래에 표시",
        "Window Operations Menu": "창 메뉴",
        "Window Move": "창 이동",
        "Window Resize": "창 크기 조절",
        "Window Quick Tile Left": "화면 왼쪽 절반에 맞추기",
        "Window Quick Tile Right": "화면 오른쪽 절반에 맞추기",
        "Window Quick Tile Top": "화면 위쪽 절반에 맞추기",
        "Window Quick Tile Bottom": "화면 아래쪽 절반에 맞추기",
        "Window Quick Tile Top Left": "화면 왼쪽 위에 맞추기",
        "Window Quick Tile Top Right": "화면 오른쪽 위에 맞추기",
        "Window Quick Tile Bottom Left": "화면 왼쪽 아래에 맞추기",
        "Window Quick Tile Bottom Right": "화면 오른쪽 아래에 맞추기",
        "Window to Next Screen": "다음 모니터로 옮기기",
        "Window to Previous Screen": "이전 모니터로 옮기기",
        "Window One Screen Up": "위쪽 모니터로 옮기기",
        "Window One Screen Down": "아래쪽 모니터로 옮기기",
        "Window One Screen to the Left": "왼쪽 모니터로 옮기기",
        "Window One Screen to the Right": "오른쪽 모니터로 옮기기",
        "Window to Next Desktop": "창을 다음 데스크톱으로",
        "Window to Previous Desktop": "창을 이전 데스크톱으로",
        "Edit Tiles": "창 배치 레이아웃 편집",
        "Show Desktop": "바탕 화면 보기",
        "Switch to Next Desktop": "다음 데스크톱으로 전환",
        "Switch to Previous Desktop": "이전 데스크톱으로 전환",
        "Switch One Desktop to the Left": "왼쪽 데스크톱으로 전환",
        "Switch One Desktop to the Right": "오른쪽 데스크톱으로 전환",
        "Switch One Desktop Up": "위쪽 데스크톱으로 전환",
        "Switch One Desktop Down": "아래쪽 데스크톱으로 전환",
        "Switch to Desktop 1": "데스크톱 1로 전환",
        "Switch to Desktop 2": "데스크톱 2로 전환",
        "Switch to Desktop 3": "데스크톱 3으로 전환",
        "Switch to Desktop 4": "데스크톱 4로 전환",
        "Switch to Next Screen": "다음 모니터로 포커스 이동",
        "Switch to Previous Screen": "이전 모니터로 포커스 이동",
        "Activate Window Demanding Attention": "알림이 온 창으로 전환",
        "Expose": "현재 데스크톱의 창 모두 보기",
        "ExposeAll": "모든 데스크톱의 창 보기",
        "ExposeClass": "같은 앱의 창 보기",
        "Invert": "색 반전",
        "InvertWindow": "창 색 반전",
        "MoveMouseToFocus": "마우스를 활성 창으로 옮기기",
        "MoveMouseToCenter": "마우스를 화면 가운데로 옮기기",
        "view_zoom_in": "돋보기 확대",
        "view_zoom_out": "돋보기 축소",
        "view_actual_size": "돋보기 끄기 (원래 크기)",
        "DelayOS Restore or Minimize": "창 복원 또는 최소화",
        "DelayOS Minimize All": "모든 창 최소화",
        "DelayOS Restore Minimized": "최소화한 창 복원",
        "DelayOS Minimize Others": "다른 창 모두 최소화",
        "DelayOS New Desktop": "새 데스크톱",
        "DelayOS Close Desktop": "현재 데스크톱 닫기",
    },
    "plasmashell": {
        "activate application launcher": "시작 메뉴",
        "show dashboard": "바탕 화면 위젯 보기",
        "show-on-mouse-pos": "클립보드 항목을 마우스 위치에 표시 (KDE)",
        "clipboard_action": "클립보드 자동 동작 메뉴 (KDE)",
        "repeat_action": "클립보드 동작 다시 실행 (KDE)",
        "clear-history": "클립보드 기록 지우기",
        "cycleNextAction": "다음 클립보드 항목",
        "cyclePrevAction": "이전 클립보드 항목",
        "manage activities": "활동 전환기 (KDE)",
        "next activity": "다음 활동 (KDE)",
        "previous activity": "이전 활동 (KDE)",
        "stop current activity": "현재 활동 끝내기 (KDE)",
        "show system tray": "시스템 트레이 보기",
        "cycle-panels": "패널로 포커스 이동",
        "toggle do not disturb": "방해 금지 켜기 또는 끄기",
        "activate task manager entry 1": "작업 관리자 항목 1 (KDE)",
        "activate task manager entry 2": "작업 관리자 항목 2 (KDE)",
        "activate task manager entry 3": "작업 관리자 항목 3 (KDE)",
        "activate task manager entry 4": "작업 관리자 항목 4 (KDE)",
        "activate task manager entry 5": "작업 관리자 항목 5 (KDE)",
        "activate task manager entry 6": "작업 관리자 항목 6 (KDE)",
        "activate task manager entry 7": "작업 관리자 항목 7 (KDE)",
        "activate task manager entry 8": "작업 관리자 항목 8 (KDE)",
        "activate task manager entry 9": "작업 관리자 항목 9 (KDE)",
        "activate task manager entry 10": "작업 관리자 항목 10 (KDE)",
    },
    "ksmserver": {
        "Lock Session": "PC 잠금",
        "Log Out": "잠금, 로그아웃, 다시 시작, 시스템 종료 화면",
        "LogOut": "로그아웃",
        "Reboot": "다시 시작",
        "Shut Down": "시스템 종료",
        "Log Out Without Confirmation": "확인 없이 로그아웃",
        "Reboot Without Confirmation": "확인 없이 다시 시작",
        "Halt Without Confirmation": "확인 없이 시스템 종료",
    },
    "kmix": {
        "mute": "음소거",
        "increase_volume": "볼륨 높이기",
        "decrease_volume": "볼륨 낮추기",
        "increase_volume_small": "볼륨 조금 높이기",
        "decrease_volume_small": "볼륨 조금 낮추기",
        "mic_mute": "마이크 켜기 또는 끄기",
        "increase_microphone_volume": "마이크 볼륨 높이기",
        "decrease_microphone_volume": "마이크 볼륨 낮추기",
    },
    "mediacontrol": {
        "playpausemedia": "재생 또는 일시 중지",
        "playmedia": "재생",
        "pausemedia": "일시 중지",
        "stopmedia": "정지",
        "nextmedia": "다음 곡",
        "previousmedia": "이전 곡",
        "mediavolumeup": "미디어 볼륨 높이기",
        "mediavolumedown": "미디어 볼륨 낮추기",
    },
    "org_kde_powerdevil": {
        "Sleep": "절전",
        "Hibernate": "최대 절전",
        "PowerOff": "전원 버튼",
        "PowerDown": "시스템 종료",
        "Turn Off Screen": "화면 끄기",
        "Increase Screen Brightness": "화면 밝기 높이기",
        "Decrease Screen Brightness": "화면 밝기 낮추기",
        "Increase Screen Brightness Small": "화면 밝기 조금 높이기",
        "Decrease Screen Brightness Small": "화면 밝기 조금 낮추기",
        "Increase Keyboard Brightness": "키보드 밝기 높이기",
        "Decrease Keyboard Brightness": "키보드 밝기 낮추기",
        "Toggle Keyboard Backlight": "키보드 백라이트 켜기 또는 끄기",
        "powerProfile": "전원 모드 전환",
    },
    "KDE Keyboard Layout Switcher": {
        "Switch to Next Keyboard Layout": "다음 키보드 레이아웃",
        "Switch to Last-Used Keyboard Layout": "마지막으로 쓴 키보드 레이아웃",
    },
    "kaccess": {
        "Toggle Screen Reader On and Off": "화면 읽기 켜기 또는 끄기",
    },
    "org.kde.spectacle.desktop": {
        "_launch": "Spectacle 열기",
        "ActiveWindowScreenShot": "활성 창 스크린샷",
        "FullScreenScreenShot": "전체 화면 스크린샷",
        "CurrentMonitorScreenShot": "현재 모니터 스크린샷",
        "RectangularRegionScreenShot": "영역 스크린샷",
        "WindowUnderCursorScreenShot": "커서 아래 창 스크린샷",
        "OpenWithoutScreenshot": "캡처하지 않고 열기",
        "RecordScreen": "화면 녹화 시작 또는 중지",
        "RecordRegion": "영역 녹화",
        "RecordWindow": "창 녹화",
    },
}

# component -> group id (the page has the group names); other components are their own group
_GROUP = {"kwin": "kwin", "plasmashell": "plasmashell", "ksmserver": "ksmserver", "kmix": "kmix",
          "mediacontrol": "mediacontrol", "org_kde_powerdevil": "power", "kaccess": "access",
          "KDE Keyboard Layout Switcher": "kbd", "org.kde.spectacle.desktop": "capture"}
_ORDER = ["delayos", "kwin", "plasmashell", "capture", "kmix", "mediacontrol", "ksmserver", "power", "kbd",
          "access", "apps"]


# ---- key int <-> name ----

def _name(code):
    """Portable name of a Qt key int ("Meta+Shift+S"); "" when the key has no name."""
    code = int(code)
    key = code & _KEYMASK
    if key == 0 or key in _MODKEYS:                # a modifier alone (Meta = Start): QKeySequence has no name for it
        parts = [n for m, n in _MODS if code & m]
        if key and _MODKEYS[key] not in parts:
            parts.append(_MODKEYS[key])
        return "+".join(parts)
    if key == _UNKNOWN:
        return ""
    from PySide6.QtGui import QKeySequence
    try:
        from PySide6.QtCore import QKeyCombination
        seq = QKeySequence(QKeyCombination.fromCombined(code))
    except Exception:
        seq = QKeySequence(code)
    return seq.toString(QKeySequence.SequenceFormat.PortableText)


def _code(name):
    """Qt key int of a portable name; 0 when it is no key, None for a modifier alone (two ints are possible)."""
    name = str(name).strip()
    if not name or name == "none":
        return 0
    if all(p in ("Meta", "Ctrl", "Alt", "Shift") for p in name.split("+")):
        return None
    from PySide6.QtGui import QKeySequence
    # ("Meta+," is one key: Qt takes a last comma as the key, not as a separator)
    seq = QKeySequence.fromString(name, QKeySequence.SequenceFormat.PortableText)
    if seq.count() != 1:
        return 0
    kc = seq[0]
    try:
        code = int(kc.toCombined())
    except AttributeError:
        code = int(kc)
    if code & _KEYMASK in (0, _UNKNOWN):
        return 0
    return code


def _names(codes):
    return [n for n in (_name(c) for c in codes) if n]


def name_of(code):
    """Name of the key the page recorded (s is "" when it cannot be a shortcut)."""
    try:
        code = int(code)
    except (TypeError, ValueError):
        return {"k": 0, "s": ""}
    return {"k": code, "s": _name(code) if 0 < code <= 0x1FFFFFFF else ""}


# ---- D-Bus ----

def _call(path, iface, method, *args):
    """One busctl call. None when it failed, else the reply's data list ([] for an empty reply)."""
    rc, o = sh(["busctl", "--user", "--timeout=5", "--json=short", "--", "call", DEST, path, iface, method]
               + [str(a) for a in args], 8)
    if rc != 0:
        return None
    o = o.strip()
    if not o:
        return []
    try:
        d = json.loads(o).get("data", [])
        return d if isinstance(d, list) else []
    except (ValueError, AttributeError):
        return None


def _aid(it):
    return ["4", it["c"], it["a"], it["cn0"], it["n0"]]


def _seqs(codes):
    a = [str(len(codes))]
    for c in codes:
        a += ["4", str(int(c)), "0", "0", "0"]
    return a


def _live_keys(it):
    """The keys kglobalaccel has for the action now, or None when it cannot be asked."""
    r = _call("/kglobalaccel", KGA, "shortcutKeys", "as", *_aid(it))
    if r is None or not r:
        return None
    res = []
    try:
        for st in r[0]:                            # each (ai) struct is [[k, 0, 0, 0]]
            k = int(st[0][0])
            if k:
                res.append(k)
    except (TypeError, IndexError, ValueError):
        return None
    return res


def _unblock():
    _blk["on"] = False
    _call("/kglobalaccel", KGA, "blockGlobalShortcuts", "b", "false")


def block(on, seq=0):
    """Global shortcuts off while the page records a key (else Win+E opens Files instead of being recorded).
    seq: the page's counter; an older call that arrives late is dropped, so "off" never ends up last."""
    with _lock:
        try:
            seq = int(seq)
        except (TypeError, ValueError):
            seq = 0
        if seq < _blk["seq"]:
            return {"ok": True, "on": _blk["on"]}
        _blk["seq"] = seq
        if on:
            if not _blk["hook"]:                   # the app closed while recording: shortcuts must come back
                import atexit
                atexit.register(_unblock)
                _blk["hook"] = True
            _blk["on"] = True
            _call("/kglobalaccel", KGA, "blockGlobalShortcuts", "b", "true")
        else:
            _unblock()
        return {"ok": True, "on": _blk["on"]}


# ---- the DelayOS defaults (/etc/skel) ----

def _unesc(v):
    """KConfig file escapes (\\t \\n \\s \\\\); "\\," stays, the list split below needs it."""
    res, i, n = [], 0, len(v)
    while i < n:
        ch = v[i]
        if ch == "\\" and i + 1 < n:
            nx = v[i + 1]
            i += 2
            if nx == "t":
                res.append("\t")
            elif nx == "n":
                res.append("\n")
            elif nx == "r":
                res.append("\r")
            elif nx == "s":
                res.append(" ")
            elif nx == ",":
                res.append("\\,")
            else:
                res.append(nx)
            continue
        res.append(ch)
        i += 1
    return "".join(res)


def _first(v):
    """First element of a KConfig list ("active,default,name"; a comma inside an element is "\\,")."""
    res, i, n = [], 0, len(v)
    while i < n:
        ch = v[i]
        if ch == "\\" and i + 1 < n:
            res.append(v[i + 1])
            i += 2
            continue
        if ch == ",":
            break
        res.append(ch)
        i += 1
    return "".join(res)


def _skel():
    """(component, action) -> key names DelayOS ships as the default."""
    res = {}
    try:
        f = open(SKEL, encoding="utf-8")
    except OSError:
        return res
    with f:
        groups = []
        for line in f:
            line = line.rstrip("\r\n")
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            if s.startswith("["):
                groups = re.findall(r"\[([^\]]*)\]", s)
                continue
            if "=" not in line or not groups:
                continue
            key, val = line.split("=", 1)
            key, val = key.strip(), _unesc(val)
            if groups[0] == "services":
                if len(groups) != 2:
                    continue
                comp, keys = groups[1], val.replace("\\,", ",")
            elif len(groups) == 1:
                comp, keys = groups[0], _first(val)
            else:
                continue
            res[(comp, key)] = [k for k in keys.split("\t") if k and k != "none"]
    return res


def _resolve(names, known):
    """Key ints of default names. A modifier alone is taken from the ints kglobalaccel already has for the
    action (`known`); None when that is not possible (the caller keeps kglobalaccel's own default then)."""
    res = []
    for nm in names:
        c = _code(nm)
        if c is None:
            c = next((k for k in known if _name(k) == nm), None)
            if c is None:
                return None
        if c and c not in res:
            res.append(c)
    return res


# ---- list ----

def _cmd_dir():
    return os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share"), "kglobalaccel")


def _cmd_entry(fname):
    """Name and command of one of our command files, or None."""
    name, cmd, mine = "", "", False
    try:
        with open(os.path.join(_cmd_dir(), fname), encoding="utf-8") as f:
            for line in f:
                line = line.rstrip("\r\n")
                if line.startswith("Name="):
                    name = line[5:]
                elif line.startswith("Exec="):
                    cmd = line[5:].replace("%%", "%")
                elif line.startswith("X-DelayOS-Command="):
                    mine = True
    except (OSError, UnicodeDecodeError):
        return None
    return {"name": name or fname, "cmd": cmd} if mine else None


def _group_of(c):
    if c.startswith(CMD_PREFIX):
        return "custom"
    if c in _GROUP:
        return _GROUP[c]
    if c.startswith("org.delayos.") or c.startswith("delay-"):
        return "delayos"
    if c.endswith(".desktop"):
        return "apps"
    return "c:" + c


def _public(it):
    return {"id": it["id"], "c": it["c"], "a": it["a"], "n": it["n"], "s": it["s"], "g": it["g"],
            "gn": it["gn"], "d": it["d"], "ds": _names(it["d"]), "has": bool(it["k"] or it["d"]),
            "cmd": it["cmd"], "x": it["x"]}


def _state(it):
    return {"id": it["id"], "k": it["k"], "ks": _names(it["k"]), "relogin": bool(it.get("relogin"))}


def list_all():
    """Every global shortcut: items (static part), cur (id -> keys now) and the groups in page order."""
    comps = _call("/kglobalaccel", KGA, "allComponents")
    if comps is None or not comps:
        return {"ok": False, "items": [], "cur": {}, "groups": []}
    paths = [p for p in comps[0] if isinstance(p, str)]
    infos = parallel(*[(lambda p=p: _call(p, COMP, "allShortcutInfos")) for p in paths]) if paths else []
    from i18n import locale_code
    ko = locale_code().startswith("ko")
    skel = _skel()
    items = {}
    for info in infos:
        if not info:
            continue
        for row in info[0]:
            try:
                a, n0, c, cn0 = str(row[0]), str(row[1]), str(row[2]), str(row[3])
                keys = [int(k) for k in row[6] if int(k)]
                defs = [int(k) for k in row[7] if int(k)]
            except (IndexError, TypeError, ValueError):
                continue
            if not a or not c:
                continue
            svc = c.endswith(".desktop")
            cmd = c.startswith(CMD_PREFIX)
            cn = cn0 or (c[:-8] if svc else c)
            kn = _KO.get(c, {}).get(a) if ko else None
            if cmd or (svc and a == "_launch" and not kn):
                n = cn
            elif svc:
                n = "%s · %s" % (cn, kn or n0 or a)
            else:
                n = kn or n0 or a
            d = defs
            if (c, a) in skel:
                r = _resolve(skel[(c, a)], keys + defs)
                if r is not None:
                    d = r
            g = _group_of(c)
            it = {"id": c + "|" + a, "c": c, "a": a, "cn0": cn0, "n0": n0, "n": n,
                  "s": " ".join(x for x in (n0, cn0, c) if x), "g": g, "gn": cn if g.startswith("c:") else "",
                  "k": keys, "d": [] if cmd else d, "kd": defs, "cmd": cmd, "x": ""}
            items[it["id"]] = it
    # our command files: the name and command come from the file; one kglobalaccel does not have yet is listed too
    try:
        files = sorted(f for f in os.listdir(_cmd_dir()) if _CMD_RE.match(f))
    except OSError:
        files = []
    for f in files:
        e = _cmd_entry(f)
        if not e:
            continue
        it = items.get(f + "|_launch")
        if it is None:
            it = {"id": f + "|_launch", "c": f, "a": "_launch", "cn0": e["name"], "n0": e["name"], "g": "custom",
                  "gn": "", "k": [], "d": [], "kd": [], "cmd": True, "loaded": False}
            items[it["id"]] = it
        it["n"], it["x"], it["s"] = e["name"], e["cmd"], e["name"] + " " + e["cmd"]
    for i in [i for i, it in items.items() if it["cmd"] and it["c"] not in files]:
        del items[i]                               # a removed command kglobalaccel still remembers
    with _lock:
        _cache.clear()
        _cache.update(items)
    lst = sorted(items.values(), key=lambda it: (0 if it["k"] else 1, it["n"].lower()))
    have = set(it["g"] for it in lst)
    groups = [{"g": g, "gn": ""} for g in _ORDER if g in have]
    other = {}
    for it in lst:
        if it["g"].startswith("c:"):
            other[it["g"]] = it["gn"]
    groups += [{"g": g, "gn": other[g]} for g in sorted(other, key=lambda g: other[g].lower())]
    return {"ok": True, "items": [_public(it) for it in lst], "cur": {it["id"]: _state(it) for it in lst},
            "groups": groups}


# ---- change ----

def _clean(keys):
    res = []
    for k in keys or []:
        try:
            k = int(k)
        except (TypeError, ValueError):
            continue
        if 0 < k <= 0x1FFFFFFF and k not in res:
            res.append(k)
    return res


def _esc(v):
    return v.replace("\\", "\\\\").replace(",", "\\,")


def _write_rc(it, keys):
    """Fallback when kglobalaccel does not answer: the same entry it writes itself, read at the next login."""
    cfg = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "kglobalshortcutsrc")
    act = "\t".join(_names(keys)) or "none"
    if it["c"].endswith(".desktop"):
        return kwrite(cfg, ["services", it["c"]], it["a"], act)
    dfl = "\t".join(_names(it["kd"])) or "none"
    return kwrite(cfg, [it["c"]], it["a"], ",".join(_esc(x) for x in (act, dfl, it["n0"])))


def _register(it):
    """Make kglobalaccel load a .desktop file it does not have yet (what kcm_keys does for a new entry):
    a dummy action creates the component from the file, then the dummy goes away."""
    _call("/kglobalaccel", KGA, "doRegister", "as", "4", it["c"], "", it["cn0"], "")
    _call("/kglobalaccel", KGA, "unregister", "ss", it["c"], "")
    it["loaded"] = True


def _apply(it, keys):
    """Give the action these keys now. True when kglobalaccel has exactly that many keys afterwards
    (it drops a key another action holds); it["relogin"] when only the file could be written."""
    if it.get("loaded") is False:
        _register(it)
    r = _call("/kglobalaccel", KGA, "setForeignShortcutKeys", "asa(ai)", *(_aid(it) + _seqs(keys)))
    got = _live_keys(it) if r is not None else None
    if got is None:
        ok = _write_rc(it, keys)
        if ok:
            it["k"] = list(keys)
            it["relogin"] = True
        return ok
    it["k"] = got
    it["relogin"] = False
    return len(got) == len(keys)


def _owners(it, keys):
    return [o for o in _cache.values() if o is not it and any(k in o["k"] for k in keys)]


def set_keys(c, a, keys, steal=False):
    """Set the keys (Qt key ints; [] = no key) of one action. A key another action has is refused
    ({"conflict": its name}) unless steal: then that action loses the key first."""
    with _lock:
        _unblock()                                 # recording is over: shortcuts back on before they change
        if not _cache:
            list_all()
        it = _cache.get("%s|%s" % (c, a))
        if it is None:
            return {"ok": False, "changed": []}
        keys = _clean(keys)
        owners = _owners(it, keys)
        if owners and not steal:
            return {"ok": False, "conflict": owners[0]["n"], "changed": []}
        changed = []
        for o in owners:
            _apply(o, [k for k in o["k"] if k not in keys])
            changed.append(_state(o))
        ok = _apply(it, keys)
        changed.append(_state(it))
        return {"ok": ok, "relogin": bool(it.get("relogin")), "changed": changed}


def reset_all():
    """Every action back to the DelayOS default (the command shortcuts stay). Two passes: all changed
    actions give up their keys first, so the order does not matter."""
    with _lock:
        _unblock()
        if not _cache:
            list_all()
        todo = [it for it in _cache.values() if not it["cmd"] and set(it["k"]) != set(it["d"])]
        ok, relogin = True, False
        for it in todo:
            if it["k"]:
                _apply(it, [])
        for it in todo:
            taken = set(k for o in _cache.values() if o is not it for k in o["k"])
            want = [k for k in it["d"] if k not in taken]      # a default another action holds stays there
            if want or it["k"]:
                ok = _apply(it, want) and ok
            relogin = relogin or bool(it.get("relogin"))
        return {"ok": ok, "n": len(todo), "relogin": relogin, "changed": [_state(it) for it in todo]}


# ---- command shortcuts ----

def add_command(name, cmd):
    """A new command shortcut without a key yet (the page records the key next and calls set_keys)."""
    name = " ".join(str(name or "").split())[:80]
    cmd = str(cmd or "").strip()
    if not name or not cmd or "\n" in cmd or "\r" in cmd:
        return {"ok": False}
    import time
    d = _cmd_dir()
    fname = "%s%x.desktop" % (CMD_PREFIX, int(time.time() * 1000))
    lines = ["[Desktop Entry]", "Type=Application", "Name=" + name, "Exec=" + cmd.replace("%", "%%"),
             "Icon=system-run", "StartupNotify=false", "X-KDE-GlobalAccel-CommandShortcut=true",
             "X-DelayOS-Command=true"]
    try:
        os.makedirs(d, exist_ok=True)
        tmp = os.path.join(d, fname + ".tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        os.replace(tmp, os.path.join(d, fname))
    except OSError:
        return {"ok": False}
    it = {"id": fname + "|_launch", "c": fname, "a": "_launch", "cn0": name, "n0": name, "n": name,
          "s": name + " " + cmd, "g": "custom", "gn": "", "k": [], "d": [], "kd": [], "cmd": True, "x": cmd,
          "loaded": False}
    with _lock:
        if not _cache:
            list_all()
        _cache[it["id"]] = it
        _register(it)
    return {"ok": True, "item": _public(it), "changed": [_state(it)]}


def remove_command(c):
    """Take a command shortcut away: its key, its kglobalaccel entry and its file."""
    c = str(c)
    if not _CMD_RE.match(c):
        return {"ok": False}
    with _lock:
        _unblock()
        it = _cache.pop(c + "|_launch", None)
        if it is not None and it.get("loaded") is not False:
            _call("/kglobalaccel", KGA, "setForeignShortcutKeys", "asa(ai)", *(_aid(it) + _seqs([])))
            _call("/kglobalaccel", KGA, "unregister", "ss", c, "_launch")
        try:
            os.remove(os.path.join(_cmd_dir(), c))
        except FileNotFoundError:
            pass
        except OSError:
            return {"ok": False}
    return {"ok": True}
