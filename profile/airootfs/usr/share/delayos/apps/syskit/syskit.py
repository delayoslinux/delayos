# 하는 일: 설정, 스토어, 드라이버 같은 시스템 앱이 같이 쓰는 시작 코드예요. QML이 파이썬 함수를 부르는 다리(sys)도 여기 있어요.
# 부르는 곳: /usr/bin의 시작 파일 9개(run_app), 각 앱의 백엔드(from syskit import sh, out 등).
"""DelayOS system-apps kit: shared PySide6 bootstrap + async bridge for QML.

Used by Settings, Store, Welcome, Drivers, Delay Engine and Android helpers.
Design goals: fast start (only QtCore/QtGui/QtQml/QtQuick imported; subprocess, re, the thread
pool and kreadconfig6 are only touched when a page really needs them), idle CPU 0
(no timers; everything is event driven), blocking work runs in a small thread pool
and is delivered back to QML through a JS callback on the GUI thread.

QML usage (the app's main.qml defines a tiny wrapper):
    sys.call("module.func", [args...], function(json) { var r = JSON.parse(json) })
    sys.spawn("job-id", ["pkexec", ...])  -> signals procLine(id, line), procDone(id, code)
"""
import json
import os
import sys
import itertools

import kcfg

from PySide6.QtCore import (QObject, Signal, Slot, QProcess, QUrl, QCoreApplication,
                            Qt, QFileSystemWatcher, QProcessEnvironment)
from PySide6.QtGui import QGuiApplication, QIcon, QFont
from PySide6.QtQml import QQmlApplicationEngine, QJSValue

KIT_DIR = os.path.dirname(os.path.abspath(__file__))
HELPER = "/usr/lib/delayos/delay-sys-helper"
if "/usr/share/delayos/apps/common" not in sys.path:      # i18n.tr for the texts made here and in the modules
    sys.path.append("/usr/share/delayos/apps/common")


def sh(cmd, timeout=20, env=None):
    """Run a command (list or string) and return (rc, stdout). Never raises."""
    # 주의(성능): 이걸 바꾸면 느려져요 — subprocess는 명령을 처음 돌릴 때 불러와요. 맨 위에서 불러오면 시작이 늦어져요.
    import subprocess
    try:
        if isinstance(cmd, str):
            cmd = ["sh", "-c", cmd]
        e = None
        if env:
            e = dict(os.environ)
            e.update(env)
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                           text=True, timeout=timeout, env=e)
        return p.returncode, p.stdout
    except Exception:
        return 127, ""


def out(cmd, timeout=20):
    return sh(cmd, timeout)[1].strip()


def parallel(*calls):
    """Run zero-argument callables side by side and return their results in order. For page data made of
    several independent helper programs (nmcli, pactl ...): the page waits for the slowest, not the sum."""
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(max_workers=max(1, min(8, len(calls)))) as ex:
        futs = [ex.submit(c) for c in calls]
        return [f.result() for f in futs]


def have(binary):
    for d in os.environ.get("PATH", "/usr/bin").split(":"):
        if os.access(os.path.join(d, binary), os.X_OK):
            return True
    return False


def pacman_names():
    """Names of the installed pacman packages (what `pacman -Qq` prints), read from pacman's local database:
    one directory "name-version-release" per package. A directory listing instead of a pacman process
    (about 1 ms against 20 to 40). Falls back to pacman when the database cannot be read."""
    # 주의(성능): 이걸 바꾸면 느려져요 — pacman을 띄우지 않고 DB 폴더 이름만 읽어요(약 1ms 대 20~40ms).
    try:
        names = set()
        for d in os.listdir("/var/lib/pacman/local"):
            n, s1, _ = d.rpartition("-")         # release (pkgver and pkgrel never contain "-")
            n, s2, _ = n.rpartition("-")         # version
            if s1 and s2 and n:
                names.add(n)
        if names:
            return names
    except OSError:
        pass
    return set(l.strip() for l in out(["pacman", "-Qq"], 20).splitlines() if l.strip())


def flatpak_apps():
    """Ids of the installed Flatpak apps (what `flatpak list --app --columns=application` prints), read from
    the system and the user installation: an app is deployed when <dir>/app/<id>/current/active exists.
    The flatpak command takes 50 to 150 ms; it is still asked when other installations are configured."""
    if os.environ.get("FLATPAK_SYSTEM_DIR") or os.environ.get("FLATPAK_USER_DIR"):
        return _flatpak_cli()
    try:
        if os.listdir("/etc/flatpak/installations.d"):
            return _flatpak_cli()
    except OSError:
        pass
    data = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    ids = set()
    for base in ("/var/lib/flatpak/app", os.path.join(data, "flatpak", "app")):
        try:
            names = os.listdir(base)
        except OSError:
            continue
        for n in names:
            if os.path.exists(os.path.join(base, n, "current", "active")):
                ids.add(n)
    return ids


def _flatpak_cli():
    return set(l.strip() for l in out(["flatpak", "list", "--app", "--columns=application"], 20).splitlines() if l.strip())


def kread(file, group, key, default=""):
    """Read a KConfig value. group may be a list for nested groups.
    Parsed in-process (kcfg follows KConfig's cascade, like kreadconfig6): a Settings page reads up to a
    dozen keys when it opens, and one kreadconfig6 process per key was a spawn each, some on the GUI thread."""
    return kcfg.read(file, group, key, str(default)).strip()


def kwrite(file, group, key, value, typ=None):
    args = ["kwriteconfig6", "--file", file]
    for g in (group if isinstance(group, list) else [group]):
        args += ["--group", g]
    args += ["--key", key]
    if typ:
        args += ["--type", typ]
    args.append(str(value))
    return sh(args)[0] == 0


def _user_kdeglobals_accent():
    """AccentColor from the user's own ~/.config/kdeglobals only (not the /etc/xdg default)."""
    try:
        group = ""
        with open(os.path.expanduser("~/.config/kdeglobals"), encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    group = line
                elif group == "[General]" and line.startswith("AccentColor="):
                    r, g, b = [int(x) for x in line.split("=", 1)[1].split(",")[:3]]
                    return "#%02X%02X%02X" % (r, g, b)
    except Exception:
        pass
    return ""


def read_accent():
    """The accent the user picked ('#RRGGBB'), or "" to keep DelayUI's default (Theme.accent, blue #4D6BFE).
    Order: ~/.config/delayosrc [Appearance] Accent (written by Settings), then the user's kdeglobals AccentColor."""
    v = kcfg.read("delayosrc", "Appearance", "Accent", "")
    if len(v) == 7 and v[0] == "#" and all(c in "0123456789abcdefABCDEF" for c in v[1:]):
        return v.upper()
    return _user_kdeglobals_accent()


def is_dark():
    scheme = kcfg.read("kdeglobals", "General", "ColorScheme", "DelayDark")
    return "light" not in scheme.lower()


class Bridge(QObject):
    """Async call bridge + process runner exposed to QML as `sys`."""
    procLine = Signal(str, str)
    procDone = Signal(str, int)
    _done = Signal(int, str)
    accentChanged = Signal(str)
    darkChanged = Signal(bool)
    activated = Signal("QVariantList")   # a second launch passed these args

    @Slot()
    def raiseWindow(self):
        """After a second launch: un-minimise and activate this app's window through KWin (works without an
        activation token; apps/common/kwinraise.py)."""
        try:
            import kwinraise
            kwinraise.raise_window(QGuiApplication.desktopFileName())
        except Exception:
            pass

    def __init__(self, engine, modules):
        super().__init__()
        self._engine = engine
        self._modules = {}
        self._modnames = modules
        self._cbs = {}
        self._ids = itertools.count(1)
        self._pool_obj = None
        self._trim = None
        self._procs = {}
        self._done.connect(self._deliver)
        self._accent = read_accent()
        self._dark = is_dark()
        # follow kdeglobals so accent/dark changes made elsewhere update live (inotify, no polling)
        self._watch = QFileSystemWatcher(self)
        kg = os.path.expanduser("~/.config/kdeglobals")
        if os.path.exists(kg):
            self._watch.addPath(kg)
        self._watch.fileChanged.connect(self._globals_changed)
        # A file watch ends when the file goes away: missing at start (new user), or gone for a moment in a
        # rename-over when the change was handled, and accent / dark stopped following for good. The
        # directory brings it back; for any other file there it is one look into the watch list.
        self._kg = kg
        if os.path.isdir(os.path.dirname(kg)):
            self._watch.addPath(os.path.dirname(kg))
        self._watch.directoryChanged.connect(self._dir_changed)

    @property
    def _pool(self):
        # 주의(성능): 이걸 바꾸면 느려져요 — 스레드 풀은 처음 쓸 때 만들어요. 시작할 때 만들면 첫 화면이 늦어져요.
        if self._pool_obj is None:      # built on the first async call, not at start-up
            from concurrent.futures import ThreadPoolExecutor
            # 8: a few calls wait for long (Wi-Fi connect 45 s, update check, Android start): they must not
            # hold every worker while the page asks for something quick
            self._pool_obj = ThreadPoolExecutor(max_workers=8)
        return self._pool_obj

    # ---- theme ---------------------------------------------------------
    def _dir_changed(self, _d):
        if self._kg not in self._watch.files() and os.path.exists(self._kg):
            self._globals_changed(self._kg)

    def _globals_changed(self, path):
        if os.path.exists(path) and path not in self._watch.files():
            self._watch.addPath(path)  # editors replace the file
        a, d = read_accent(), is_dark()
        if a != self._accent:
            self._accent = a
            self.accentChanged.emit(a)
        if d != self._dark:
            self._dark = d
            self.darkChanged.emit(d)

    @Slot(result=str)
    def accent(self):
        return self._accent

    @Slot(result=bool)
    def dark(self):
        return self._dark

    # ---- async python calls -------------------------------------------
    def _resolve(self, name):
        mod, _, fn = name.rpartition(".")
        if mod not in self._modules:
            import importlib
            self._modules[mod] = importlib.import_module(self._modnames.get(mod, mod))
        return getattr(self._modules[mod], fn)

    @Slot(str, "QVariantList", QJSValue)
    def call(self, name, args, cb):
        fid = next(self._ids)
        self._cbs[fid] = (cb, name)
        args = list(args or [])

        # 주의(성능): 이걸 바꾸면 느려져요 — 백엔드 모듈은 풀 스레드에서 불러와요. GUI 스레드에서 불러오면 첫 화면이 늦어져요.
        def work():
            # The backend module is imported here, in the pool: the first calls are made from
            # Component.onCompleted, before the first frame, and storeback alone took milliseconds to import.
            try:
                fn = self._resolve(name)
            except Exception as e:  # noqa
                self._done.emit(fid, json.dumps({"error": str(e)}))
                return
            try:
                res = fn(*args)
            except Exception as e:  # noqa
                res = {"error": "%s: %s" % (type(e).__name__, e)}
            try:
                payload = json.dumps(res, ensure_ascii=False)
            except (TypeError, ValueError) as e:     # a reply JSON cannot hold: still answer, or the page spins forever
                payload = json.dumps({"error": "%s: %s" % (type(e).__name__, e)})
            self._done.emit(fid, payload)
        self._pool.submit(work)

    def _deliver(self, fid, payload):
        cb, name = self._cbs.pop(fid, (None, ""))
        if cb is not None and cb.isCallable():
            r = cb.call([QJSValue(payload)])
            if r.isError():
                print("qml callback error (%s):" % name, r.toString(), file=sys.stderr)
        if not self._cbs:
            self._trim_later()

    def _trim_later(self):
        # Each pool thread gets its own C heap (glibc arena); what a call leaves there (the Store
        # catalogue, package lists) stays mapped after the call: 64 MB in the Store. Two seconds after
        # the last pending call, malloc_trim hands the free pages of every arena back (about 1 ms).
        if self._trim is None:
            from PySide6.QtCore import QTimer
            self._trim = QTimer(self)
            self._trim.setSingleShot(True)
            self._trim.setInterval(2000)
            self._trim.timeout.connect(self._do_trim)
        self._trim.start()

    def _do_trim(self):
        if self._cbs:
            return
        try:
            import ctypes
            ctypes.CDLL(None).malloc_trim(0)
        except Exception:
            pass

    # ---- processes ----------------------------------------------------
    @Slot(str, "QVariantList")
    def spawn(self, pid, argv):
        argv = [str(a) for a in argv]
        if pid in self._procs:
            return
        p = QProcess(self)
        p.setProcessChannelMode(QProcess.MergedChannels)
        env = QProcessEnvironment.systemEnvironment()
        env.insert("LC_ALL", "C")
        p.setProcessEnvironment(env)
        buf = {"b": b""}

        def ready():
            buf["b"] += bytes(p.readAll().data())
            parts = buf["b"].replace(b"\r", b"\n").split(b"\n")
            buf["b"] = parts.pop()
            for line in parts:
                s = line.decode("utf-8", "replace").strip()
                if s:
                    self.procLine.emit(pid, s)

        def fin(code, _status):
            if buf["b"].strip():
                self.procLine.emit(pid, buf["b"].decode("utf-8", "replace").strip())
            self._procs.pop(pid, None)
            self.procDone.emit(pid, code)
            p.deleteLater()
        p.readyRead.connect(ready)
        p.finished.connect(fin)
        p.errorOccurred.connect(lambda e: (e == QProcess.FailedToStart) and fin(127, 0))
        self._procs[pid] = p
        p.start(argv[0], argv[1:])

    @Slot("QVariantList")
    def detach(self, argv):
        QProcess.startDetached(str(argv[0]), [str(a) for a in argv[1:]])

    @Slot(str)
    def openUrl(self, url):
        QProcess.startDetached("xdg-open", [url])

    @Slot(str, result=bool)
    def exists(self, path):
        return os.path.exists(os.path.expanduser(path[7:] if path.startswith("file://") else path))

    @Slot(str, result=str)
    def readFile(self, path):
        try:
            with open(os.path.expanduser(path), encoding="utf-8") as f:
                return f.read()
        except Exception:
            return ""

    @Slot(str, str, str, result=str)
    def kread(self, file, group, key):
        return kread(file, group.split("/") if "/" in group else group, key)

    @Slot(str, str, str, str)
    def kwrite(self, file, group, key, value):
        self._pool.submit(kwrite, file, group.split("/") if "/" in group else group, key, value)

    @Slot(result=str)
    def helper(self):
        return HELPER


_SOCK = {}


def _sock_path(app_id):
    # no XDG_RUNTIME_DIR (su, a bare ssh session): /tmp is shared, so the name carries the uid
    rt = os.environ.get("XDG_RUNTIME_DIR")
    return os.path.join(rt, "delayos-%s.sock" % app_id) if rt else "/tmp/delayos-%d-%s.sock" % (os.getuid(), app_id)


def single_instance(app_id, args):
    """If another instance runs, hand it our args and return True. Otherwise bind the socket and return False."""
    import socket
    path = _sock_path(app_id)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        s.settimeout(0.3)
        s.connect(path)
        try:                    # the launch's activation token goes along (apps/common/instance.py)
            import instance
            args = instance.with_token(args)
        except Exception:
            pass
        # 보내는 형식은 JSON 배열이에요. common/instance.py의 forward_syskit와 같아야 해요.
        s.sendall(json.dumps(list(args)).encode())
        # The instance answers with one byte when it has read this. One that is quitting or was killed
        # still takes the connection for a moment but never answers: then this process is the app.
        # (Same rule as apps/common/instance.py, which the launchers ask first.)
        try:
            s.settimeout(1.0)
            alive = s.recv(1) != b""
        except TimeoutError:
            alive = True            # busy, but it has the request
        except OSError:
            alive = False
        s.close()
        if alive:
            return True
    except OSError:
        s.close()
    try:
        os.unlink(path)
    except OSError:
        pass
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        srv.bind(path)
    except OSError:             # cannot own the socket (another user's file): run without the hand-over
        srv.close()
        return False
    srv.listen(4)
    srv.setblocking(False)
    _SOCK["srv"] = srv
    _SOCK["path"] = path
    return False


def _hook_instance(bridge):
    srv = _SOCK.get("srv")
    if not srv:
        return
    from PySide6.QtCore import QSocketNotifier

    def ready():
        try:
            c, _ = srv.accept()
            c.settimeout(1)
            data = c.recv(65536)
            try:
                c.sendall(b"\x06")      # the second start waits for this (single_instance above)
            except OSError:
                pass
            c.close()
            args = json.loads(data.decode() or "[]")
            try:
                import instance
            except Exception:
                instance = None
            if instance:
                args = instance.take_token(args)
            bridge.activated.emit(args)     # raise()/requestActivate() in QML use the token
            if instance:
                instance.drop_token()
        except Exception:
            pass
    n = QSocketNotifier(srv.fileno(), QSocketNotifier.Read, bridge)
    n.activated.connect(ready)
    bridge._notifier = n

    def closing():                  # quitting: later starts must not be handed to this process
        n.setEnabled(False)
        try:
            srv.close()
            os.unlink(_SOCK.pop("path", ""))
        except OSError:
            pass
    QCoreApplication.instance().aboutToQuit.connect(closing)


def _disk_cached_network(app_id):
    """Pictures a page loads from the network (the Store's game headers) are kept on disk, by the rules
    of HTTP: the next start shows them without fetching them again, and without a network while they
    are fresh. Nothing is created until QML asks for something from the network."""
    from PySide6.QtQml import QQmlNetworkAccessManagerFactory

    class Factory(QQmlNetworkAccessManagerFactory):
        def create(self, parent):
            from PySide6.QtNetwork import QNetworkAccessManager, QNetworkDiskCache
            nam = QNetworkAccessManager(parent)
            try:
                cache = QNetworkDiskCache(nam)
                base = os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache")
                cache.setCacheDirectory(os.path.join(base, "delayos", app_id.split(".")[-1].lower(), "http"))
                cache.setMaximumCacheSize(48 << 20)
                nam.setCache(cache)
            except Exception:
                pass
            return nam
    return Factory()


def run_app(app_id, title, qml_file, modules=None, icon=None, extra_ctx=None, argv=None):
    """Create the app, expose `sys`, load qml_file and exec."""
    QCoreApplication.setAttribute(Qt.AA_ShareOpenGLContexts)
    os.environ.setdefault("QT_QUICK_CONTROLS_STYLE", "Basic")
    try:        # no usable GPU (delay-render-detect): CPU scene graph, see apps/common/delayapp.py
        with open("/run/delay/render") as f:
            if f.read().strip() == "software":
                os.environ.setdefault("QT_QUICK_BACKEND", "software")
    except OSError:
        pass
    try:                         # file dialogs through the portal = the KDE dialog (apps/common/portaltheme.py)
        import portaltheme
        portal = portaltheme.use()
    except Exception:
        portaltheme, portal = None, False
    QGuiApplication.setDesktopFileName(app_id)   # before the object: the portal theme registers the id then (common/delayapp.py)
    app = QGuiApplication(argv or sys.argv)
    if portal:
        portaltheme.done(portal)
    app.setOrganizationName("DelayOS")
    app.setApplicationName(app_id.split(".")[-1].lower())
    app.setApplicationDisplayName(title)
    app.setDesktopFileName(app_id)
    try:                         # UI language other than Korean (apps/common/i18n.py, docs/ko/i18n.md)
        import i18n          # (apps/common is on sys.path since this module was imported, see the top)
        i18n.install(app)
    except Exception:            # a missing table must never stop an app
        pass
    # Outside Plasma (the Lite session: sway) there is no KDE platform theme, and Qt's icon theme is then
    # "hicolor": every row icon that is a theme name (Kirigami.Icon in SIcon) stayed an empty tile.
    # The theme the user has in kdeglobals is named by hand there.
    if QIcon.themeName() in ("", "hicolor"):
        try:
            from iconpath import _theme_name
            QIcon.setThemeName(_theme_name())
            QIcon.setFallbackThemeName("breeze")
        except Exception:
            pass
    if icon:
        app.setWindowIcon(QIcon.fromTheme(icon))
    f = QFont("Inter")
    f.setPixelSize(13)
    f.setStyleStrategy(QFont.PreferAntialias)
    app.setFont(f)
    engine = QQmlApplicationEngine()
    engine.addImportPath(os.path.join(KIT_DIR, "qml"))
    app._namf = _disk_cached_network(app_id)
    engine.setNetworkAccessManagerFactory(app._namf)
    bridge = Bridge(engine, modules or {})
    _hook_instance(bridge)
    ctx = engine.rootContext()
    ctx.setContextProperty("sys", bridge)
    # theme icons: the file is found in a Python thread and loaded as file:// by Qt Quick's image thread
    # (apps/common/delayapp.py icon_resolver: a Python image provider could deadlock the window)
    try:
        from delayapp import icon_resolver
        ctx.setContextProperty("iconResolver", icon_resolver())
    except Exception:
        ctx.setContextProperty("iconResolver", None)
    ctx.setContextProperty("appArgs", list((argv or sys.argv)[1:]))
    if callable(extra_ctx):
        extra_ctx = extra_ctx()
    app._ctxobjs = extra_ctx
    for k, v in (extra_ctx or {}).items():
        ctx.setContextProperty(k, v)
    # Theme.motion / Theme.perfMode follow kdeglobals live (animations instant in 게이밍 / 최소, shorter in 절전);
    # the colours stay with the QML (sys.accent() / sys.dark())
    try:
        from delayapp import MotionSync
        app._motionsync = MotionSync(engine.singletonInstance("DelayUI", "Theme"))
    except Exception:
        pass
    engine.load(QUrl.fromLocalFile(qml_file))
    try:
        from delayapp import open_gate_after_first_frame
        open_gate_after_first_frame(engine)
    except Exception:
        pass
    if not engine.rootObjects():
        return 1
    try:                         # size and maximised state of the last time (common/winmem.py)
        import winmem
        winmem.attach(app, engine, app_id)
    except Exception:
        pass
    app._bridge = bridge  # keep alive
    try:
        import lean
        lean.attach(app, engine)          # memory back while minimised
    except Exception:
        pass
    rc = app.exec()
    # 끝낼 때는 QML 화면부터 지워요. 순서가 바뀌면 종료할 때 오류 로그가 쏟아져요.
    # tear the QML tree down before the context objects (bridge, extra_ctx) go away,
    # otherwise bindings re-evaluate against null and print TypeErrors at exit
    from PySide6.QtCore import QEvent
    for o in engine.rootObjects():
        o.deleteLater()
    QCoreApplication.sendPostedEvents(None, QEvent.DeferredDelete)
    del engine
    return rc
