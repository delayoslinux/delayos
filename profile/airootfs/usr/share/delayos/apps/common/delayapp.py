# 하는 일: 계산기, 메모장, 캡처 도구, 파일 탐색기, 작업 관리자가 같이 쓰는 시작 코드예요. 테마, 아이콘 찾기, 창 띄우기를 맡아요.
# 부르는 곳: calc/notepad/snip/files/taskmanager의 main.py(run, lazy), syskit/syskit.py(icon_resolver, MotionSync, open_gate_after_first_frame).
"""Shared bootstrap for DelayOS PySide6 + QML apps.

    from delayapp import run
    run("org.delayos.Notepad", "/usr/share/delayos/apps/notepad/qml/Main.qml",
        context={"backend": backend_obj}, widgets=True)      # context may also be a callable returning the dict

- forces the Basic Qt Quick Controls style (DelayUI controls are built on QtQuick.Templates)
- sets the Wayland app_id / desktop file name so the dock and decoration find the right icon
- syncs Theme.dark / Theme.accent with ~/.config/kdeglobals (live, via a file watcher; no polling)
- optional single instance: a second launch forwards its argv to the running one (signal `activated`)
"""
import os
import sys
import threading

os.environ.setdefault("QT_QUICK_CONTROLS_STYLE", "Basic")


# 주의(성능): 이걸 바꾸면 느려져요 — 모듈을 처음 쓸 때 불러와서 시작할 때 import 시간을 아껴요.
class lazy:
    """A module that is imported at its first use instead of at start-up.

        subprocess = lazy("subprocess")        # in place of `import subprocess`
        subprocess.Popen(...)                  # imported here

    For modules an app needs only after its window is up (subprocess, json, hashlib, shlex, ...): every
    import on the way to the first frame is time the user waits for the window. run() imports whatever is
    still pending in a background thread half a second after the window is up (lazy.warm), so the first
    click that needs one of them does not pay for the import either."""
    __slots__ = ("_n", "_m")
    _all = []

    def __init__(self, name):
        self._n = name
        self._m = None
        lazy._all.append(self)

    def __getattr__(self, attr):
        m = self._m
        if m is None:
            import importlib
            m = self._m = importlib.import_module(self._n)
        return getattr(m, attr)

    @staticmethod
    def warm():
        for mod in list(lazy._all):
            if mod._m is None:
                try:
                    mod.__getattr__("__name__")
                except Exception:
                    pass


def software_render():
    """True when the CPU draws everything (no usable GPU); decided at boot by delay-render-detect."""
    v = os.environ.get("DELAY_SOFTWARE_RENDER")
    if v in ("0", "1") and not os.path.exists("/run/delay/render"):
        return v == "1"
    try:
        with open("/run/delay/render") as f:
            return f.read().strip() == "software"
    except OSError:
        return False


if software_render():
    # Qt Quick's CPU scene graph instead of OpenGL on llvmpipe: it repaints only what changed. Measured on
    # 파일 탐색기 in a VM without 3D: scrolling 33 % -> 17 % of a core, pointer hover 26 % -> 4 %, 137 MB less
    # memory, first frame 218 -> 182 ms. No DelayOS app uses shaders or layers.
    os.environ.setdefault("QT_QUICK_BACKEND", "software")


def light_platform_theme():
    """Use Qt's built-in platform theme instead of the KDE one (plasma-integration) for this process.

    For apps that draw everything themselves (DelayUI, icons through iconResolver) and open no native
    file/colour dialog (계산기, 작업 관리자; not the syskit apps, whose Kirigami icons need the KDE theme): the KDE theme
    plugin loads about 130 KDE Frameworks mappings and reads the Plasma configuration before the first
    window, which measured 18-20 ms of every start and 14 MB RSS / 5 MB PSS per app. Fonts (Inter is set
    explicitly), colours (Theme tokens), icons (own lookup) and the mouse cursor (drawn by KWin through the
    cursor-shape protocol) do not come from it; a calculator screenshot is pixel-identical either way.
    Must run before the QGuiApplication is created. Apps with a FileDialog must not call it: the native
    (portal) dialog comes from the KDE theme. A user's own QT_QPA_PLATFORMTHEME wins.
    Returns True when it set the variable: the caller removes it again once the application object exists
    (Qt has read it by then), so programs started from the app do not inherit it."""
    if "QT_QPA_PLATFORMTHEME" in os.environ:
        return False
    os.environ["QT_QPA_PLATFORMTHEME"] = "generic"
    return True


from PySide6.QtCore import QObject, Signal, Slot, Property, QFileSystemWatcher, QTimer, QUrl, Qt  # noqa: E402
from PySide6.QtGui import QFont, QGuiApplication, QColor, QIcon  # noqa: E402
from PySide6.QtQml import QQmlApplicationEngine  # noqa: E402

KDEGLOBALS = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.expanduser("~/.config")), "kdeglobals")


ANIM_DEFAULT = 0.25          # [KDE] AnimationDurationFactor of /etc/xdg/kdeglobals = Theme.motion 1


def _anim_factor(path, cur):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            section = ""
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    section = line
                elif section == "[KDE]" and line.startswith("AnimationDurationFactor"):
                    k, sep, v = line.partition("=")
                    if sep and k.strip() == "AnimationDurationFactor":
                        cur = max(0.0, float(v))
    except (OSError, ValueError):
        pass
    return cur


def read_motion():
    """Theme.motion: KDE's animation speed (user kdeglobals over /etc/xdg) relative to the DelayOS default;
    0 while 게임 모드 (delay-gamemode sets the factor to 0) or with "즉시" animations."""
    # KConfig's cascade: $XDG_CONFIG_DIRS from the last (lowest) to the first, then the user's file. The
    # hardware tier puts its layer first (delay-hwtier.sh: low 0.15, potato 0 = no animation at all).
    f = ANIM_DEFAULT
    for d in reversed((os.environ.get("XDG_CONFIG_DIRS") or "/etc/xdg").split(":")):
        if d:
            f = _anim_factor(os.path.join(d, "kdeglobals"), f)
    f = _anim_factor(KDEGLOBALS, f)
    return min(2.0, f / ANIM_DEFAULT)


def read_perfmode():
    """Theme.perfMode: the performance mode delay-perfmode wrote to the user's kdeglobals ([DelayOS] PerfMode)."""
    try:
        with open(KDEGLOBALS, encoding="utf-8", errors="replace") as f:
            section, mode = "", "balanced"
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    section = line
                elif section == "[DelayOS]" and line.startswith("PerfMode="):
                    mode = line[9:].strip()
    except OSError:
        return "balanced"
    # 최고 성능 / 균형 / 절전 since round 17; the older names (normal, gaming, minimal) read as their new mode
    mode = {"normal": "balanced", "gaming": "balanced", "minimal": "saver"}.get(mode, mode)
    return mode if mode in ("performance", "balanced", "saver") else "balanced"


def read_kde_theme():
    """Return (dark: bool, accent: '#rrggbb' | None) from kdeglobals."""
    dark, accent = True, None
    section = ""
    try:
        with open(KDEGLOBALS, encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    section = line
                    continue
                if "=" not in line:
                    continue
                k, v = line.split("=", 1)
                k, v = k.strip(), v.strip()
                if section == "[General]" and k == "ColorScheme":
                    low = v.lower()
                    dark = not ("light" in low and "dark" not in low)
                elif section == "[General]" and k == "AccentColor" and v:
                    parts = v.split(",")
                    if len(parts) >= 3:
                        try:
                            accent = "#%02X%02X%02X" % tuple(int(p) for p in parts[:3])
                        except ValueError:
                            pass
                    elif v.startswith("#"):
                        accent = v
                elif section == "[DelayOS]" and k == "Dark":
                    dark = v.lower() in ("true", "1", "yes")
                elif section == "[DelayOS]" and k == "Accent" and v:
                    accent = v
    except OSError:
        pass
    return dark, accent


# 파이썬으로 이미지 제공자를 만들면 안 돼요. 그리기 스레드와 GIL이 서로 기다리다 멈춰요(교착).
# No Python image providers (image://icon, image://thumb): Qt Quick calls a provider in its pixmap-reader
# thread, which then needs the GIL, while the GUI thread may hold the GIL inside a Python call that makes QML
# load an image (a model update, a callback) and wait for the reader: a deadlock, the window froze ("응답 없음",
# seen in the Store; a minimal PySide test locks up within seconds, sync and async providers alike).
# Instead Python finds the file in a thread of its own and QML loads a plain file:// URL (Qt's reader, no
# Python). `rev` changes (at most every 30 ms) when lookups have finished, so bindings that read it ask again.
_RESOLVER = None
# 주의(성능): 이걸 바꾸면 느려져요 — 아이콘 찾기를 첫 화면 뒤로 미뤄요. 먼저 돌리면 첫 화면이 약 20ms 늦어져요.
# set after the first frame (open_gate_after_first_frame, from run() and syskit.run_app): the lookup and
# thumbnail threads start their work then, so they do not take CPU from the first frame (파일 탐색기 started
# ~20 ms later while the threads ran during its start-up)
STARTUP_GATE = threading.Event()


def open_gate_after_first_frame(engine):
    """Let the background icon / thumbnail threads start once the window has shown its first frame (or after
    1 s at the latest): before that they only take CPU from the start-up."""
    QTimer.singleShot(1000, STARTUP_GATE.set)
    try:
        win = engine.rootObjects()[0]

        fired = []

        def first_frame():          # queued: runs on this thread; disconnected at once (no Python call per frame)
            if fired:               # a second frame was already queued: it is not connected any more
                return              # (disconnecting twice printed "libpyside: Failed to disconnect" in the journal)
            fired.append(1)
            STARTUP_GATE.set()
            try:
                win.frameSwapped.disconnect(first_frame)
            except (RuntimeError, TypeError):
                pass
        win.frameSwapped.connect(first_frame, Qt.ConnectionType.QueuedConnection)
    except Exception:
        pass


def icon_resolver():
    """The shared IconResolver (exposed to QML as `iconResolver`)."""
    global _RESOLVER
    if _RESOLVER is None:
        _RESOLVER = _make_icon_resolver()
    return _RESOLVER


def _make_icon_resolver():
    import threading
    import time
    from iconpath import find_icon, _HIT, _MISS

    class IconResolver(QObject):
        revChanged = Signal()
        _found = Signal()

        def __init__(self):
            super().__init__()
            self._rev = 0
            self._pending = set()
            self._queue = []
            self._cv = threading.Condition()
            self._thread = None
            self._bump = QTimer(self)
            self._bump.setSingleShot(True)
            self._bump.setInterval(30)
            self._bump.timeout.connect(self._next_rev)
            self._found.connect(self._bump.start)     # queued: emitted in the lookup thread

        def _next_rev(self):
            self._rev += 1
            self.revChanged.emit()

        def _get_rev(self):
            return self._rev
        rev = Property(int, _get_rev, notify=revChanged)

        def lookup(self, name):
            """Path, "" while it is being looked up, "-" when there is none."""
            if not name:
                return "-"
            if name.startswith("/"):
                return name
            p = _HIT.get(name)
            if p:
                return p
            t = _MISS.get(name)
            if t is not None and time.monotonic() - t < 30:
                return "-"
            with self._cv:
                if name not in self._pending:
                    self._pending.add(name)
                    self._queue.append(name)
                    if self._thread is None:
                        self._thread = threading.Thread(target=self._work, name="icon-lookup", daemon=True)
                        self._thread.start()
                    self._cv.notify()
            return ""

        def _work(self):
            STARTUP_GATE.wait(2)
            while True:
                with self._cv:
                    while not self._queue:
                        self._cv.wait()
                    name = self._queue.pop(0)
                try:
                    find_icon(name)
                except Exception:
                    pass
                with self._cv:
                    self._pending.discard(name)
                self._found.emit()

        @Slot(str, result=str)
        def path(self, name):
            """For QML: the icon file, "" while looking, "-" when the theme has none."""
            return self.lookup(name.split("?")[0])

        @Slot(str, result=str)
        def url(self, name):
            """For QML: file URL of the icon, the generic program icon when there is none, "" while looking."""
            p = self.lookup(name.split("?")[0])
            if p == "-":
                p = self.lookup("application-x-executable")
            return QUrl.fromLocalFile(p).toString() if p and p != "-" else ""
    return IconResolver()


class AppBridge(QObject):
    """Exposed to QML as `delayApp`."""
    activated = Signal(list)          # argv of a second launch (single-instance apps)

    def __init__(self, app):
        super().__init__()
        self._app = app

    @Slot()
    def raiseWindow(self):
        """After a second launch: un-minimise and activate this app's window through KWin (works without an
        activation token; kwinraise.py)."""
        try:
            import kwinraise
            kwinraise.raise_window(QGuiApplication.desktopFileName())
        except Exception:
            pass

    @Slot(str)
    def copyText(self, text):
        QGuiApplication.clipboard().setText(text)


def _stat_sig(path):
    """(inode, size, mtime in ns) of a file, None when it cannot be read: tells whether it changed."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    return (st.st_ino, st.st_size, st.st_mtime_ns)


class _ThemeSync(QObject):
    def __init__(self, theme):
        super().__init__()
        self.theme = theme
        self.watcher = QFileSystemWatcher(self)
        self._arm()
        self.watcher.fileChanged.connect(self._changed)
        self.watcher.directoryChanged.connect(self._changed)
        self._later = None
        self._sig = _stat_sig(KDEGLOBALS)
        self.apply()

    def _arm(self):
        if os.path.exists(KDEGLOBALS) and KDEGLOBALS not in self.watcher.files():
            self.watcher.addPath(KDEGLOBALS)
        d = os.path.dirname(KDEGLOBALS)
        if os.path.isdir(d) and d not in self.watcher.directories():
            self.watcher.addPath(d)

    def _changed(self, _path):
        # kconfig writes atomically (rename), so re-arm and re-read a moment later. The directory watch sees
        # every save in ~/.config (plasmashell, kwin, other apps): the events of one moment share one timer
        # (each used to start its own, and each read kdeglobals four times), and nothing is read again
        # when kdeglobals itself is the same file as last time (same inode, size and mtime).
        if self._later is None:
            self._later = QTimer(self)
            self._later.setSingleShot(True)
            self._later.setInterval(150)
            self._later.timeout.connect(self._settle)
        if not self._later.isActive():
            self._later.start()

    def _settle(self):
        self._arm()
        sig = _stat_sig(KDEGLOBALS)
        if sig is not None and sig == self._sig:
            return
        self._sig = sig
        self.apply()

    def apply(self):
        dark, accent = read_kde_theme()
        if self.theme is None:
            return
        if bool(self.theme.property("dark")) != dark:
            self.theme.setProperty("dark", dark)
        if accent:
            cur = self.theme.property("accent")
            if not isinstance(cur, QColor) or cur.name().upper() != accent.upper():
                self.theme.setProperty("accent", QColor(accent))
        motion = read_motion()
        if abs(float(self.theme.property("motion") or 0) - motion) > 1e-6:
            self.theme.setProperty("motion", motion)
        mode = read_perfmode()
        if str(self.theme.property("perfMode") or "balanced") != mode:
            self.theme.setProperty("perfMode", mode)


class MotionSync(_ThemeSync):
    """Only Theme.motion and Theme.perfMode follow kdeglobals, live (Theme.dark and Theme.accent are left to
    the program): for the apps built on syskit.py (Store, 드라이버, DelayStrap, ...) whose QML sets the colours
    itself. Without it their Theme.motion stayed 1: the animations did not get instant in 절전 (only 설정 read the speed, at start and on activation)."""
    def apply(self):
        if self.theme is None:
            return
        motion = read_motion()
        if abs(float(self.theme.property("motion") or 0) - motion) > 1e-6:
            self.theme.setProperty("motion", motion)
        mode = read_perfmode()
        if str(self.theme.property("perfMode") or "balanced") != mode:
            self.theme.setProperty("perfMode", mode)


def _single_instance(app_id, bridge):
    """Return True if another instance took the request (caller should exit).

    The socket work is in instance.py (plain Python, no Qt): the launchers ask it before PySide6 is
    imported, so a second start hands over its arguments in a few ms. Here the listening socket only gets
    its notifier. (This replaced QLocalServer/QLocalSocket, whose QtNetwork binding was imported at every
    start of a single-instance app.)"""
    import instance
    if instance.server() is None and instance.acquire(app_id, sys.argv[1:]):
        return True
    srv = instance.server()
    if srv is None:
        return False
    from PySide6.QtCore import QSocketNotifier

    def ready(*_):
        args = instance.receive()
        if args is not None:
            bridge.activated.emit(instance.take_token(args))   # raise()/requestActivate() in QML use the token
            instance.drop_token()
    notifier = QSocketNotifier(srv.fileno(), QSocketNotifier.Type.Read, bridge)
    notifier.activated.connect(ready)
    bridge._server = (srv, notifier)

    def closing():
        notifier.setEnabled(False)
        instance.release()
    QGuiApplication.instance().aboutToQuit.connect(closing)
    return False


def _quit_on_signals(app):
    """SIGTERM/SIGINT/SIGHUP (logout, kill) → normal quit, so apps can save their session."""
    import signal
    import socket
    from PySide6.QtCore import QSocketNotifier
    r, w = socket.socketpair()
    r.setblocking(False)
    w.setblocking(False)
    signal.set_wakeup_fd(w.fileno())
    notifier = QSocketNotifier(r.fileno(), QSocketNotifier.Type.Read, app)

    def drain(*_):
        try:
            r.recv(64)
        except OSError:
            pass
    notifier.activated.connect(drain)        # running Python here lets the handler below fire
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(sig, lambda *_: app.quit())
    app._delay_sig = (r, w, notifier)


def run(app_id, qml_path, context=None, widgets=False, single_instance=False, name=None, setup=None,
        light_theme=False):
    # 주의(성능): 이걸 바꾸면 느려져요 — light_theme이면 가벼운 테마 플러그인을 써서 시작이 18~20ms 빨라요.
    themed = light_theme and not widgets and light_platform_theme()
    # a QGuiApplication opens file dialogs through the portal: the KDE dialog, not Qt's own (portaltheme.py)
    portal = False
    if not widgets and not themed:
        import portaltheme
        portal = portaltheme.use()
    if widgets:
        from PySide6.QtWidgets import QApplication as App
    else:
        App = QGuiApplication
    QGuiApplication.setHighDpiScaleFactorRoundingPolicy(Qt.HighDpiScaleFactorRoundingPolicy.PassThrough)
    # the app id before the application object: the portal platform theme registers it with the portal while the
    # object is created; set afterwards, Qt tried again and the portal refused ("already associated")
    QGuiApplication.setDesktopFileName(app_id)
    app = App(sys.argv)
    if themed:
        os.environ.pop("QT_QPA_PLATFORMTHEME", None)
    if portal:
        portaltheme.done(portal)
    app.setOrganizationName("DelayOS")
    app.setApplicationName(name or app_id.split(".")[-1])
    app.setDesktopFileName(app_id)
    icon_name = "delayos-" + app_id.split(".")[-1].lower()
    if QIcon.hasThemeIcon(icon_name):
        app.setWindowIcon(QIcon.fromTheme(icon_name))
    f = QFont("Inter")
    f.setPixelSize(13)
    app.setFont(f)
    try:                                  # texts in another language than Korean (docs/ko/i18n.md)
        import i18n
        i18n.install(app)
    except Exception:                     # a missing table must never stop an app
        pass

    bridge = AppBridge(app)
    if single_instance and _single_instance(app_id, bridge):
        return 0

    engine = QQmlApplicationEngine()
    try:
        engine.rootContext().setContextProperty("iconResolver", icon_resolver())
    except Exception:
        pass
    ctx = engine.rootContext()
    ctx.setContextProperty("delayApp", bridge)
    if callable(context):                 # build backends after the QApplication exists (watchers, notifiers)
        context = context()
    for k, v in (context or {}).items():
        ctx.setContextProperty(k, v)

    theme = None
    try:
        theme = engine.singletonInstance("DelayUI", "Theme")
    except Exception:  # pragma: no cover - older PySide
        theme = None
    sync = _ThemeSync(theme)
    app._delay_keep = (bridge, sync, context)

    if setup:
        setup(engine, app)
    engine.load(QUrl.fromLocalFile(qml_path))
    open_gate_after_first_frame(engine)
    if not engine.rootObjects():
        return 1
    try:                         # size and maximised state of the last time (winmem.py)
        import winmem
        winmem.attach(app, engine, app_id)
    except Exception:
        pass
    app._delay_engine = engine
    _quit_on_signals(app)
    try:
        import lean
        # objects handed to QML that want to know when the window cannot be seen (see lean.py)
        lean.attach(app, engine, [o.windowExposed for o in (context or {}).values() if hasattr(o, "windowExposed")])
    except Exception:
        pass
    if lazy._all:
        def _warm():
            import _thread
            _thread.start_new_thread(lazy.warm, ())
        QTimer.singleShot(500, _warm)

    def _trim():
        # what start-up freed (QML compile, module imports, the warm-up thread's arena) goes back to the
        # system once, after the window is up
        try:
            import ctypes
            ctypes.CDLL(None).malloc_trim(0)
        except Exception:
            pass
    QTimer.singleShot(4000, _trim)
    rc = app.exec()
    app._delay_sig[2].setEnabled(False)
    # 끝낼 때는 QML 화면부터 지워요. 순서가 바뀌면 종료할 때 오류 로그가 쏟아져요.
    # destroy the QML tree first, while the context objects (backends) are still alive; otherwise every
    # binding re-evaluates against null during interpreter shutdown and spams the journal
    try:
        import shiboken6
        for obj in engine.rootObjects():
            shiboken6.delete(obj)
    except Exception:
        pass
    return rc
