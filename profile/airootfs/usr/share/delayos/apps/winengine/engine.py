# 하는 일: Windows 프로그램을 열 때 뜨는 '딜레이엔진' 대화상자의 뒷단. delay-open을 실행하고 앱 창이 뜨면 닫혀요.
# 부르는 곳: /usr/bin/delay-winengine (파일을 열 때 Engine을 만들어요). runtimes.py도 이름 읽는 함수를 가져다 써요.
"""Delay Engine launch helper (§10.1).

delay-winengine FILE.exe|.msi|.bat|.lnk
    starts `delay-open FILE` (Proton, or Wine: Lite without Proton, or the choice per program) with DELAY_ENGINE_UI=1, shows
    the 400x150 "Delay Engine" dialog ~0.8 s after launch unless the app window maps first, and closes
    it as soon as a window of the launched process tree (or a *.exe resourceClass) appears in KWin.
(Mac files never reach this module: /usr/bin/delay-winengine hands them to delay-macapps.)

Window detection is event driven: a tiny KWin script calls back into this process over D-Bus on
windowAdded (no polling, idle CPU 0).
"""
import os
import re
import sys
import threading

from PySide6.QtCore import QObject, Slot, Signal, Property, QProcess, QTimer, ClassInfo
from PySide6.QtDBus import QDBusConnection, QDBusInterface
from i18n import tr

SCRIPT = r"""
function place(w) {
    if (("" + w.caption).indexOf("%(title)s") === 0 && w.pid === %(mypid)d) {      // our dialog: centred
        var b = workspace.clientArea(KWin.PlacementArea, w);
        w.frameGeometry = { x: b.x + (b.width - w.frameGeometry.width) / 2, y: b.y + (b.height - w.frameGeometry.height) / 2,
                            width: w.frameGeometry.width, height: w.frameGeometry.height };
    }
}
function report(w) {
    place(w);
    callDBus("%(svc)s", "/", "org.delayos.WinEngine", "windowAdded", "" + (w.pid || 0), "" + w.resourceClass, "" + w.caption);
}
workspace.windowAdded.connect(report);
"""


def product_name(path):
    """ProductName / FileDescription from the PE version resource (UTF-16LE), else a tidy file name."""
    try:
        size = os.path.getsize(path) if path.lower().endswith((".exe", ".dll")) else -1
        if 0 <= size < 600 * 1024 * 1024:
            # 파일 끝 4 MB만 읽어요. 제품 이름은 그 안의 '버전 정보'에 UTF-16 글자로 들어 있어요.
            with open(path, "rb") as f:
                f.seek(max(0, size - 4 * 1024 * 1024))
                tail = f.read()
            for key in ("ProductName", "FileDescription"):
                k = (key + "\0").encode("utf-16-le")
                i = tail.rfind(k)
                if i >= 0:
                    j = i + len(k)
                    while j < len(tail) - 1 and tail[j:j + 2] == b"\0\0":
                        j += 2
                    end = tail.find(b"\0\0", j)
                    while end > 0 and (end - j) % 2:
                        end = tail.find(b"\0\0", end + 1)
                    if end < 0:
                        continue
                    s = tail[j:end].decode("utf-16-le", "ignore").strip()
                    if 1 < len(s) < 60 and s.isprintable():
                        return s
    except Exception:
        pass
    return _tidy(path)


def _tidy(path):
    """The file name without setup / version / architecture words (when the .exe names no product)."""
    base = os.path.splitext(os.path.basename(path))[0]
    base = re.sub(r"[-_.]?(setup|install(er)?|x64|x86|win(64|32)?|v?\d+(\.\d+)+)$", "", base, flags=re.I) or base
    return base.replace("_", " ").replace("-", " ").strip() or base


def _children(pid):
    """All descendant pids of pid (from /proc)."""
    kids = {}
    for d in os.listdir("/proc"):
        if d.isdigit():
            try:
                with open("/proc/%s/stat" % d) as f:
                    ppid = int(f.read().rsplit(")", 1)[1].split()[1])
                kids.setdefault(ppid, []).append(int(d))
            except Exception:
                pass
    res, todo = set(), [pid]
    while todo:
        p = todo.pop()
        for c in kids.get(p, []):
            if c not in res:
                res.add(c)
                todo.append(c)
    return res


@ClassInfo({"D-Bus Interface": "org.delayos.WinEngine"})
class Engine(QObject):
    stateChanged = Signal()
    closeRequested = Signal()
    nameChanged = Signal()

    def __init__(self, path, anticheat=""):
        super().__init__()
        self._path = os.path.abspath(path)
        # 주의(성능): 이걸 바꾸면 느려져요 — 여기서 바로 .exe를 읽으면 창과 delay-open 시작이 수십 ms 늦어져요
        # The name is read from the .exe (up to its last 4 MB) in a thread while the QML loads: it was read
        # here, before the window and before delay-open was started (tens of ms from a cold disk). The
        # dialog shows it from 0.8 s on; until the thread is done (well before) it has the tidied file name.
        self._name = _tidy(self._path)
        threading.Thread(target=self._read_name, daemon=True).start()
        self._anticheat = anticheat  # reason text: anti-cheat that does not allow Linux (anticheat.json)
        self._state = "starting"     # starting | blocked | waiting | error | done
        self._message = ""
        self._slow = False
        self._pid = 0
        self._script_id = None
        self._svc = "org.delayos.WinEngine.p%d" % os.getpid()

    # ---- properties for QML -------------------------------------------------------------
    def _read_name(self):
        n = product_name(self._path)
        if n != self._name:
            self._name = n
            try:
                self.nameChanged.emit()         # queued to the GUI thread (the bindings live there)
            except RuntimeError:
                pass

    def _get_name(self):
        return self._name
    name = Property(str, _get_name, notify=nameChanged)

    def _get_file(self):
        return os.path.basename(self._path)
    fileName = Property(str, _get_file, constant=True)

    def _get_state(self):
        return self._state
    state = Property(str, _get_state, notify=stateChanged)

    def _get_msg(self):
        return self._message
    message = Property(str, _get_msg, notify=stateChanged)

    def _get_slow(self):
        return self._slow
    slow = Property(bool, _get_slow, notify=stateChanged)

    # ---- D-Bus callback from the KWin script --------------------------------------------------
    @Slot(str, str, str)
    def windowAdded(self, pid, rclass, caption):
        try:
            pid = int(pid)
        except ValueError:
            pid = 0
        if os.environ.get("DELAY_ENGINE_DEBUG"):
            print("windowAdded", pid, rclass, caption, self._state, file=sys.stderr)
        if self._state in ("done", "error") or not self._pid or pid == os.getpid():
            return
        rc = rclass.lower()
        # Wine's own "updating the configuration" box on a first run is not the app: keep our dialog up
        if rc.startswith(("wineboot", "winetricks", "zenity")) or caption.strip() == "Wine":
            return
        mine = pid and (pid == self._pid or pid in _children(self._pid))
        wineish = rc.endswith(".exe") or "wine" in rc
        if mine or wineish:
            self._finish()

    # ---- lifecycle ----------------------------------------------------------------------------
    @Slot()
    def start(self):
        if self._anticheat:
            # tell first; runAnyway() starts it all the same
            self._state = "blocked"
            self._message = self._anticheat
            self.stateChanged.emit()
            return
        self._launch()

    @Slot()
    def runAnyway(self):
        self._anticheat = ""
        self._launch()

    def _launch(self):
        # 주의(성능): 이걸 바꾸면 느려져요 — delay-open을 먼저 시작하고, 그 뒤에 KWin 스크립트를 올려요. 순서를 바꾸면 프로그램이 D-Bus 왕복 시간만큼 늦게 시작돼요
        # delay-open is started first, the window watch (session bus connection, service name, KWin script:
        # four or more blocking round trips) is set up while it starts. It used to be the other way round,
        # so every Windows program started that much later. Expected: the program starts 5 to 20 ms sooner.
        # Nothing is missed: Wine or Proton needs far longer than that for its first window, and
        # windowAdded() only counts once _pid is set, which is before the script exists.
        # detached: the Windows app must outlive this helper
        # 환경 변수를 잠깐 넣었다가 바로 되돌려요: 자식(delay-open)에게만 DELAY_ENGINE_UI=1을 주려고요.
        env = dict(os.environ)
        os.environ["DELAY_ENGINE_UI"] = "1"
        ok, pid = QProcess.startDetached("delay-open", [self._path], os.path.dirname(self._path))
        os.environ.clear(); os.environ.update(env)
        if not ok:
            self._state = "error"
            self._message = tr("딜레이엔진을 시작하지 못했습니다.")
            self.stateChanged.emit()
            return
        self._pid = int(pid)
        # KWin 스크립트가 새 창이 뜰 때마다 이 프로그램의 windowAdded를 D-Bus로 불러 줘요(계속 물어보지 않아요).
        try:
            bus = QDBusConnection.sessionBus()
            if bus.registerService(self._svc):
                bus.registerObject("/", self, QDBusConnection.ExportAllSlots)
                self._load_script()
        except Exception as e:      # the program is running already: without the watch the dialog closes by its timers
            print("delay-winengine: window watch unavailable:", e, file=sys.stderr)
        self._state = "waiting"
        self.stateChanged.emit()
        # only while the dialog is up: notice a launch that died without ever showing a window
        self._watch = QTimer(self)
        self._watch.setInterval(1000)
        self._watch.timeout.connect(self._check_alive)
        self._watch.start()
        QTimer.singleShot(12000, self._mark_slow)
        QTimer.singleShot(180000, self._finish)   # never hang around longer than 3 min

    def _check_alive(self):
        if self._state != "waiting":
            self._watch.stop()
            return
        if not os.path.exists("/proc/%d" % self._pid) and not _children(self._pid):
            self._watch.stop()
            self._state = "error"
            self._message = tr("이 프로그램을 시작하지 못했습니다. Windows 호환성 설정을 확인하세요.")
            self._unload_script()
            self.stateChanged.emit()

    def _mark_slow(self):
        if self._state == "waiting":
            self._slow = True
            self.stateChanged.emit()
    def _finish(self):
        if self._state == "done":
            return
        self._state = "done"
        self.stateChanged.emit()
        self._unload_script()
        self.closeRequested.emit()

    @staticmethod
    def _kwin(path, iface, method, *args):
        """One blocking call to KWin; returns the reply arguments. A plain message where possible: a
        QDBusInterface first introspects the object, which is a second round trip per object (the same
        helper as in taskmanager/main.py). Expected: two round trips less before the watch is ready."""
        bus = QDBusConnection.sessionBus()
        try:
            from PySide6.QtDBus import QDBusMessage
            msg = QDBusMessage.createMethodCall("org.kde.KWin", path, iface, method)
            if args:
                msg.setArguments(list(args))
            return bus.call(msg).arguments()
        except (AttributeError, TypeError):
            return QDBusInterface("org.kde.KWin", path, iface, bus).call(method, *args).arguments()

    def _load_script(self):
        # In the user's runtime folder under this process's own name (as 작업 관리자 does): tempfile is not
        # imported for one file (it pulls in random, hashlib and more before the program is started).
        rt = os.environ.get("XDG_RUNTIME_DIR")
        if rt and os.path.isdir(rt):
            path = os.path.join(rt, "delay-winengine-%d.js" % os.getpid())
            fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
        else:
            import tempfile
            fd, path = tempfile.mkstemp(prefix="delay-winengine-", suffix=".js")
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(SCRIPT % {"svc": self._svc, "mypid": os.getpid(), "title": tr("딜레이엔진")})
        os.chmod(path, 0o644)
        self._script_path = path
        try:
            self._script_id = int(self._kwin("/Scripting", "org.kde.kwin.Scripting", "loadScript",
                                             path, "delay-winengine-%d" % os.getpid())[0])
        except Exception:
            self._script_id = None
        if self._script_id is not None and self._script_id >= 0:
            self._kwin("/Scripting/Script%d" % self._script_id, "org.kde.kwin.Script", "run")

    def _unload_script(self):
        sp = getattr(self, "_script_path", None)
        if self._script_id is not None:
            self._kwin("/Scripting", "org.kde.kwin.Scripting", "unloadScript", "delay-winengine-%d" % os.getpid())
            self._script_id = None
        if sp:                      # also when KWin refused to load it: the file in the runtime folder goes
            self._script_path = None
            try:
                os.unlink(sp)
            except Exception:
                pass

    @Slot()
    def cancel(self):
        self._unload_script()
        if self._pid and self._state == "waiting":
            for p in sorted(_children(self._pid), reverse=True) + [self._pid]:
                try:
                    os.kill(p, 15)
                except Exception:
                    pass
        self._state = "done"
        self.closeRequested.emit()

    @Slot()
    def openSettings(self):
        QProcess.startDetached("delay-settings", ["appsupport#windows"])
