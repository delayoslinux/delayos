# 하는 일: 'Android 앱' 창과 게임 컨트롤 오버레이의 뒷단(앱 목록·상태·실행·제거, 키 배치 읽기/저장).
# 부르는 곳: android/qml/main.qml 과 GameControls.qml 이 sys.call("androidback.…")처럼 이름으로 불러요.
"""Android apps (Waydroid) backend for delay-android-apps and delay-gamecontrols.

The lists and the state are read from files (no Android process, so opening the window starts nothing); starting
Android, launching and installing go through androidctl (the same code as /usr/bin/delay-android-app): the container
and the session start with the first app and stop when its last window is closed.
"""
import glob
import json
import os
import re

import androidctl
from syskit import sh

LAYOUT_DIR = os.path.expanduser("~/.config/delayos/gamecontrols")
GC_FILE = os.path.expanduser("~/.config/delayos/gamecontrols.json")


def status():
    s = androidctl.state()
    return {"installed": s["installed"], "initialized": s["initialized"], "running": s["session"], "container": s["container"],
            "keepRunning": bool(androidctl.config().get("keepRunning")),
            "fdroid": os.path.exists(os.path.join(androidctl.APPS, "waydroid.%s.desktop" % androidctl.FDROID_PKG))}


def apps():
    res = androidctl.apps()
    for a in res:
        a["layout"] = os.path.exists(os.path.join(LAYOUT_DIR, a["pkg"] + ".json"))
    return res


def launch(pkg):
    """Starts Android when it is not running (the window shows a spinner on the app meanwhile)."""
    # 별도 프로그램(delay-android-app)으로 실행하고 끝날 때까지(최대 200초) 기다려요. 창은 그동안 멈추지 않아요.
    rc, _ = sh([androidctl.CLI, "launch", pkg], 200)
    return {"ok": rc == 0}


def full_ui():
    os.system(androidctl.CLI + " full-ui >/dev/null 2>&1 &")
    return {"ok": True}


def stop():
    rc, _ = sh([androidctl.CLI, "stop"], 90)
    return {"ok": rc == 0}


def keep_running(on):
    androidctl.set_config("keepRunning", bool(on))
    return {"ok": True}


def uninstall(pkg):
    rc, _ = sh([androidctl.CLI, "remove", pkg], 150)
    return {"ok": rc == 0}


def post_init():
    """After `waydroid init`: nothing to start (properties are set with the first app), only the entries."""
    androidctl.sync_entries()
    return {"ok": True}


# ---- game controls layouts ------------------------------------------------------------------
def settings():
    try:
        with open(GC_FILE, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {"enabled": True, "autoOn": True, "showKeys": True, "aimSpeed": 0.45, "games": []}


def load_layout(pkg):
    try:
        with open(os.path.join(LAYOUT_DIR, pkg + ".json"), encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        pass
    # shipped defaults (e.g. Free Fire MAX "DelayOS 배치")
    for p in glob.glob("/usr/share/delayos/gamecontrols/%s.json" % pkg):
        with open(p, encoding="utf-8") as f:
            return json.load(f)
    return {"package": pkg, "controls": []}


def save_layout(pkg, layout, name=""):
    os.makedirs(LAYOUT_DIR, exist_ok=True)
    layout["package"] = pkg
    _write(os.path.join(LAYOUT_DIR, pkg + ".json"), layout)
    s = settings()
    games = [g for g in s.get("games", []) if g.get("package") != pkg]
    games.append({"package": pkg, "name": name or pkg, "layout": "사용자 배치"})
    s["games"] = games
    os.makedirs(os.path.dirname(GC_FILE), exist_ok=True)
    _write(GC_FILE, s)
    return {"ok": True}

# ---- does the overlay still have a game under it ------------------------------------------------------------
_spid = 0


# 오버레이가 계속 떠 있어야 하는지: Android 가 켜져 있는지, 게임 창이 몇 개인지. 3초마다 불려요(파일 하나 + busctl 한 번).
def overlay_alive(pkg):
    """{"android": Android session runs, "game": windows of pkg (-1: KWin cannot be asked)}. The overlay leaves
    when Android stops or the game's window is gone; it holds 60-90 MB that nothing else frees."""
    global _spid
    if not (_spid and androidctl._is_session(_spid)):   # one file read; the /proc walk only when the pid changed
        _spid = androidctl.session_pid()
    if not _spid:
        return {"android": False, "game": 0}
    rc, o = androidctl.run(["busctl", "--user", "call", "org.kde.KWin", "/WindowsRunner", "org.kde.krunner1", "Match", "s",
                            "waydroid." + pkg], 5)
    m = re.match(r"a\(sssida\{sv\}\)\s+(\d+)", o) if rc == 0 else None
    return {"android": True, "game": int(m.group(1)) if m else -1}


def _write(path, data):
    # whole file or nothing: Settings > 키 매핑 and a game start (androidctl.gamecontrols_auto) read it meanwhile
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=1)
    os.replace(tmp, path)


# ---- overlay window placement (Wayland: a client cannot position itself) ------------------------
OVERLAY_JS = r"""
var prev = null;          // the last window in front that is not the overlay (the game)
function isOv(w) { return w && ("" + w.caption).indexOf("delay-gamecontrols") === 0; }
function editing(w) { return ("" + w.caption).indexOf("delay-gamecontrols edit") === 0; }
// outside edit mode the overlay never keeps the keyboard: KWin gives a new window the focus, the game had it
function back(w) { if (!editing(w) && prev && workspace.activeWindow === w) workspace.activeWindow = prev; }
function fit(w) {
    if (!isOv(w)) return;
    w.noBorder = true; w.keepAbove = true; w.skipTaskbar = true; w.skipSwitcher = true; w.skipPager = true;
    w.onAllDesktops = true;
    w.frameGeometry = workspace.clientArea(KWin.FullScreenArea, w);
    w.captionChanged.connect(function() { back(w); });
}
workspace.windowList().forEach(fit);
workspace.windowAdded.connect(fit);
workspace.windowRemoved.connect(function(w) { if (w === prev) prev = null; });
// the active window, for the input helper: keys become touches only while an Android window is in front
function rep(w) {
    if (isOv(w)) { if (!editing(w) && prev) { back(w); return; } }
    else if (w) prev = w;
    callDBus("org.delayos.GameControls", "/gc", "org.delayos.GameControls", "active", w ? "" + w.resourceClass : "");
}
workspace.windowActivated.connect(rep);
if (isOv(workspace.activeWindow)) {       // the overlay came up before this script: the game is the window under it
    var so = workspace.stackingOrder;
    for (var i = so.length - 1; i >= 0; i--)
        if (!isOv(so[i]) && so[i].normalWindow && !so[i].minimized) { prev = so[i]; break; }
}
rep(workspace.activeWindow);
"""


# Wayland에서는 창이 자기 자리를 못 정해요. 그래서 KWin에 작은 스크립트를 넣어 오버레이를 전체 화면·항상 위로 둬요.
def overlay_setup():
    """Load a tiny KWin script that keeps the game-controls overlay full screen, above and out of the task list."""
    import re as _re
    import tempfile
    name = "delay-gamecontrols"
    kwin = ["busctl", "--user", "call", "org.kde.KWin"]
    sh(kwin + ["/Scripting", "org.kde.kwin.Scripting", "unloadScript", "s", name], 5)
    fd, path = tempfile.mkstemp(prefix="delay-gamecontrols-", suffix=".js")
    with os.fdopen(fd, "w") as f:
        f.write(OVERLAY_JS)
    try:
        rc, o = sh(kwin + ["/Scripting", "org.kde.kwin.Scripting", "loadScript", "ss", path, name], 5)
        m = _re.search(r"i\s+(-?\d+)", o)
        if rc != 0 or not m or int(m.group(1)) < 0:
            return {"ok": False}
        rc, _ = sh(kwin + ["/Scripting/Script" + m.group(1), "org.kde.kwin.Script", "run"], 5)
        return {"ok": rc == 0}
    finally:
        try:
            os.unlink(path)
        except OSError:
            pass
