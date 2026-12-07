# 하는 일: 창을 닫을 때의 크기와 최대화 상태를 저장해 두었다가 다음에 켤 때 그대로 돌려놓아요.
# 부르는 곳: common/delayapp.py의 run, syskit/syskit.py의 run_app.
"""Window size memory for the DelayOS apps: the size and the maximised state a window had when it was closed
come back at the next start, also after a restart of the PC.

KWin's "remember" window rules (/etc/xdg/kwinrulesrc) put a window back where it was while the session lasts,
but on Wayland KWin does not hand the remembered size to a new window (the first configure carries no size: the
app chooses) and it does not write the remembered values to disk (measured with KWin 6.8: gone after a logout).
A Wayland app cannot know or set its position, so the position stays with the KWin rule.

    winmem.attach(app, engine, "org.delayos.Notepad")      # after engine.load(), before app.exec()

State: ~/.local/state/delayos/windows.json, {"<app id>": {"w": 980, "h": 640, "max": false}}.
"""
import json
import os

# the apps with a "remember" rule in /etc/xdg/kwinrulesrc
APPS = {"org.delayos.Settings", "org.delayos.Store", "org.delayos.Files", "org.delayos.Notepad",
        "org.delayos.Calculator", "org.delayos.TaskManager", "org.delayos.Drivers", "org.delayos.AndroidApps",
        "org.delayos.delaystrap"}


def _path():
    return os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state"), "delayos", "windows.json")


def _load():
    try:
        with open(_path(), encoding="utf-8") as f:
            d = json.load(f)
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def attach(app, engine, app_id):
    if app_id not in APPS:
        return
    roots = engine.rootObjects()
    if not roots or not hasattr(roots[0], "visibility"):
        return
    from PySide6.QtCore import QTimer
    from PySide6.QtGui import QWindow
    win = roots[0]
    WINDOWED, MAXIMIZED = QWindow.Visibility.Windowed, QWindow.Visibility.Maximized
    m = _load().get(app_id) or {}
    st = {"w": 0, "h": 0, "max": False}
    try:
        w, h = int(m.get("w", 0)), int(m.get("h", 0))
    except (TypeError, ValueError):
        w = h = 0
    if w > 0 and h > 0:
        scr = win.screen()
        if scr is not None:
            g = scr.availableGeometry()
            w, h = min(w, g.width()), min(h, g.height())
        w, h = max(w, win.minimumWidth()), max(h, win.minimumHeight())
        # QQmlProperty로 써서 QML의 크기 바인딩을 끊어요. 그냥 쓰면 화면이 바뀔 때 기본 크기로 돌아가요.
        try:                      # a plain write keeps the QML binding (width: Math.min(1091, Screen...)), which
            from PySide6.QtQml import QQmlProperty      # would put the default size back when the screen changes
            QQmlProperty(win, "width").write(w)
            QQmlProperty(win, "height").write(h)
        except Exception:
            win.setWidth(w)
            win.setHeight(h)
        st["w"], st["h"] = w, h
        if m.get("max"):
            st["max"] = True
            win.showMaximized()

    timer = QTimer(win)
    timer.setSingleShot(True)
    timer.setInterval(200)        # after the state change that came with a resize has arrived

    def note():
        v = win.visibility()
        if v == WINDOWED and win.width() > 0 and win.height() > 0:
            st["w"], st["h"], st["max"] = win.width(), win.height(), False
        elif v == MAXIMIZED:
            st["max"] = True

    timer.timeout.connect(note)
    for sig in (win.widthChanged, win.heightChanged, win.visibilityChanged):
        sig.connect(lambda *_: timer.start())

    def save():
        if timer.isActive():
            note()
        if st["w"] <= 0 or st["h"] <= 0:
            return
        if (m.get("w"), m.get("h"), bool(m.get("max"))) == (st["w"], st["h"], st["max"]):
            return                # nothing changed: no write
        d = _load()
        d[app_id] = {"w": st["w"], "h": st["h"], "max": st["max"]}
        try:
            os.makedirs(os.path.dirname(_path()), exist_ok=True)
            tmp = _path() + ".%d" % os.getpid()
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(d, f)
            os.replace(tmp, _path())
        except OSError:
            pass

    # (not win.closing: PySide cannot convert its QQuickCloseEvent argument and logs a TypeError)
    win.visibleChanged.connect(lambda *_: None if win.isVisible() else save())
    app.aboutToQuit.connect(save)
    app._delay_winmem = (timer, save)
