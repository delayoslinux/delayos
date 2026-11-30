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

os.environ.setdefault("QT_QUICK_CONTROLS_STYLE", "Basic")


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

    For apps that draw everything themselves (DelayUI, icons through image://icon) and open no native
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
    0 while 게이밍 모드 (delay-gamemode sets the factor to 0) or with "즉시" animations."""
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
            section, mode = "", "normal"
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    section = line
                elif section == "[DelayOS]" and line.startswith("PerfMode="):
                    mode = line[9:].strip()
    except OSError:
        return "normal"
    return mode if mode in ("normal", "gaming", "saver", "minimal") else "normal"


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


def _make_icon_provider():
    """image://icon/<theme-name-or-path>  → icon from the current icon theme (DelayOS)."""
    # QImage provider + pure-Python theme lookup: safe in Qt Quick's pixmap-reader thread
    # (QIcon::fromTheme is not thread-safe).
    from PySide6.QtQuick import QQuickImageProvider
    from PySide6.QtGui import QImage, QImageReader
    from PySide6.QtCore import QSize
    from iconpath import find_icon

    class IconProvider(QQuickImageProvider):
        def __init__(self):
            super().__init__(QQuickImageProvider.ImageType.Image)

        def requestImage(self, name, size, requested):
            w = requested.width() if requested.width() > 0 else 32
            h = requested.height() if requested.height() > 0 else w
            # "?strict": no stand-in icon when the name is not found (the caller shows its own fallback)
            strict = name.endswith("?strict")
            path = find_icon(name.split("?")[0]) or (None if strict else find_icon("application-x-executable"))
            if strict and not path:
                return QImage()
            img = QImage()
            if path:
                r = QImageReader(path)
                if path.endswith((".svg", ".svgz")) or r.size().width() > w:
                    r.setScaledSize(QSize(w, h))
                img = r.read()
            if img.isNull():
                img = QImage(w, h, QImage.Format.Format_ARGB32_Premultiplied)
                img.fill(Qt.GlobalColor.transparent)
            size.setWidth(img.width())
            size.setHeight(img.height())
            return img
    return IconProvider()


class AppBridge(QObject):
    """Exposed to QML as `delayApp`."""
    activated = Signal(list)          # argv of a second launch (single-instance apps)

    def __init__(self, app):
        super().__init__()
        self._app = app

    @Slot(str, result=str)
    def env(self, name):
        return os.environ.get(name, "")

    @Slot(str)
    def copyText(self, text):
        QGuiApplication.clipboard().setText(text)

    @Slot()
    def quit(self):
        self._app.quit()


class _ThemeSync(QObject):
    def __init__(self, theme):
        super().__init__()
        self.theme = theme
        self.watcher = QFileSystemWatcher(self)
        self._arm()
        self.watcher.fileChanged.connect(self._changed)
        self.watcher.directoryChanged.connect(self._changed)
        self.apply()

    def _arm(self):
        if os.path.exists(KDEGLOBALS) and KDEGLOBALS not in self.watcher.files():
            self.watcher.addPath(KDEGLOBALS)
        d = os.path.dirname(KDEGLOBALS)
        if os.path.isdir(d) and d not in self.watcher.directories():
            self.watcher.addPath(d)

    def _changed(self, _path):
        # kconfig writes atomically (rename), so re-arm and re-read a moment later
        QTimer.singleShot(150, lambda: (self._arm(), self.apply()))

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
        if str(self.theme.property("perfMode") or "normal") != mode:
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
            bridge.activated.emit(args)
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
    themed = light_theme and not widgets and light_platform_theme()
    if widgets:
        from PySide6.QtWidgets import QApplication as App
    else:
        App = QGuiApplication
    QGuiApplication.setHighDpiScaleFactorRoundingPolicy(Qt.HighDpiScaleFactorRoundingPolicy.PassThrough)
    app = App(sys.argv)
    if themed:
        os.environ.pop("QT_QPA_PLATFORMTHEME", None)
    app.setOrganizationName("DelayOS")
    app.setApplicationName(name or app_id.split(".")[-1])
    app.setDesktopFileName(app_id)
    icon_name = "delayos-" + app_id.split(".")[-1].lower()
    if QIcon.hasThemeIcon(icon_name):
        app.setWindowIcon(QIcon.fromTheme(icon_name))
    f = QFont("Inter")
    f.setPixelSize(13)
    app.setFont(f)

    bridge = AppBridge(app)
    if single_instance and _single_instance(app_id, bridge):
        return 0

    engine = QQmlApplicationEngine()
    try:
        engine.addImageProvider("icon", _make_icon_provider())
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
    if not engine.rootObjects():
        return 1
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
    rc = app.exec()
    app._delay_sig[2].setEnabled(False)
    # destroy the QML tree first, while the context objects (backends) are still alive; otherwise every
    # binding re-evaluates against null during interpreter shutdown and spams the journal
    try:
        import shiboken6
        for obj in engine.rootObjects():
            shiboken6.delete(obj)
    except Exception:
        pass
    return rc
