# 하는 일: 앱 설치와 제거를 줄 세워 하나씩 처리하고 진행률을 화면에 알려 줘요. Flatpak과 pacman 둘 다 다뤄요.
# 부르는 곳: /usr/bin의 delay-store, delay-strap, delay-welcome, delay-macapps가 만들어 QML에 넘겨요.
"""Install / remove queue with progress for Flatpak (libflatpak via gi, CLI fallback) and pacman (pkexec helper).

Exposed to QML as `installer`:
    installer.install(key, source, pkg)   source = "flathub" | "repo"
    installer.remove(key, source, pkg)
    installer.updateAll()                  flatpak update (all apps)
    installer.restoreFull()                Lite -> Full (job "__edition__", delay-sys-helper edition-full)
    installer.installProton()              Proton for games on Lite (job "__proton__", delay-sys-helper proton-install)
signals: progress(key, frac 0..1 or -1, text), finished(key, ok, message), queueChanged()
Jobs run one at a time (pacman and flatpak both lock).

A failed job's message is Korean when the cause is one a person can act on (no network, a server that
stopped answering, a full disk, a cancelled password prompt, another package manager running); anything
else is the tool's own last line.

Stall watchdog (libflatpak installs): with packets silently dropped (a captive Wi-Fi, a dead route) the
transfer neither fails nor moves; libflatpak's own time-outs and retries add up to minutes in which the
app showed "대기 중". The job is cancelled when for STALL_S seconds neither its progress moved nor the PC
received TCP data worth mentioning; a slow but living download is never cancelled. (Other programs'
downloads count as "the network is alive": then libflatpak's own time-outs decide, as before.)
"""
import os
import re
import threading
import time

from PySide6.QtCore import QObject, Signal, Slot, Property, QProcess, QProcessEnvironment, Qt

from syskit import HELPER
from i18n import tr

ARCH = os.uname().machine

try:
    STALL_S = max(5.0, float(os.environ.get("DELAY_INSTALL_STALL", "") or 90))
except ValueError:
    STALL_S = 90.0
DEPLOY_S = 600.0            # an operation at 100 %: unpacking and deploying need no network (slow disks)
MSG_STALL = tr("서버에서 응답이 없어 설치를 중단했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요.")
MSG_NET = tr("서버에 연결하지 못했습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요.")
MSG_OFFLINE = tr("인터넷에 연결되어 있지 않습니다. 연결한 뒤 다시 시도하세요.")
MSG_SPACE = tr("저장 공간이 부족합니다. 파일을 정리한 뒤 다시 시도하세요.")
MSG_LOCK = tr("다른 설치나 업데이트가 진행 중입니다. 끝난 뒤 다시 시도하세요.")
MSG_AUTH = tr("인증을 취소했어요")
MSG_START = tr("설치 프로그램을 시작하지 못했습니다.")
# Jobs that have ended in this process. storeback.installed_set() shares a list only between queries
# of the same count, so the refresh after an install or removal never gets the list from before it.
JOBS_DONE = 0
# libflatpak through gi: [None] = not tried yet, then True / False (tried once per process, in a job thread)
_GI = [None]

_RE_SPACE = re.compile(r"no space left|not enough (free )?(disk )?space|insufficient space|partition \S+ too full|disk quota exceeded")
_RE_NET = re.compile(r"could ?n[o']t resolve|could ?n[o']t connect|connection (refused|timed out|reset)|timed out|"
                     r"timeout|network is unreachable|name or service not known|temporary failure in name resolution|"
                     r"no route to host|while fetching|unable to load summary|failed to connect|failed retrieving file|"
                     r"failed to synchronize|error in the http2 framing|ssl connect error")
_RE_LOCK = re.compile(r"unable to lock database|could not lock database")


def explain(text):
    """Korean sentence for the failures a person can do something about, "" for the rest.
    text: the tool's error output (English: pacman runs with LC_ALL=C, libflatpak's messages are untranslated)."""
    m = (text or "").lower()
    if _RE_SPACE.search(m):
        return MSG_SPACE
    if _RE_LOCK.search(m):
        return MSG_LOCK
    if _RE_NET.search(m):
        return MSG_NET
    return ""


def _has_route():
    """a default route (IPv4 or IPv6) exists: /proc only, nothing is sent (as storeback.online)"""
    try:
        with open("/proc/net/route") as f:
            for line in f.readlines()[1:]:
                p = line.split()
                if len(p) > 3 and p[1] == "00000000" and int(p[3], 16) & 1:
                    return True
    except (OSError, ValueError):
        pass
    try:
        with open("/proc/net/ipv6_route") as f:
            for line in f:
                p = line.split()
                if len(p) > 9 and p[0] == "0" * 32 and p[1] == "00" and p[9] != "lo" and int(p[8], 16) & 1:
                    return True
    except (OSError, ValueError):
        pass
    return False


def _tcp_in():
    """TCP segments this PC has received (/proc/net/snmp, Tcp: InSegs; IPv4 and IPv6): is any TCP data
    arriving at all? Not the interface byte counters: on a network that swallows this PC's packets the
    broadcasts of the other devices (ARP, mDNS, SSDP) still arrive and looked like a living download
    (seen: the job was never cancelled while two other machines talked on the same network)."""
    try:
        with open("/proc/net/snmp") as f:
            rows = [l.split() for l in f if l.startswith("Tcp:")]
        return int(rows[1][rows[0].index("InSegs")])
    except (OSError, ValueError, IndexError):
        return 0


class Installer(QObject):
    progress = Signal(str, float, str)
    finished = Signal(str, bool, str)
    queueChanged = Signal()

    def __init__(self):
        super().__init__()
        self._queue = []
        self._cur = None
        self._proc = None
        self._state = {}   # key -> (frac, text)
        self._update_first = False    # the last proton-install ended with exit 4 (no partial upgrade)
        # 작업 스레드에서 끝났다고 알릴 때 QueuedConnection으로 GUI 스레드에 넘겨요. 직접 부르면 안 돼요.
        self._fin.connect(self._done, Qt.QueuedConnection)     # from worker threads, and never inside the caller's own call
        self._prog.connect(self._emit_running)
        self._cli.connect(self._run, Qt.QueuedConnection)      # a job thread found no libflatpak: the CLI (QProcess) here

    # ---- QML API ---------------------------------------------------------------
    @Slot(str, str, str)
    def install(self, key, source, pkg):
        self._enqueue(("install", key, source, pkg))

    @Slot(str, str, str)
    def remove(self, key, source, pkg):
        self._enqueue(("remove", key, source, pkg))

    @Slot()
    def updateAll(self):
        self._enqueue(("update", "__update__", "flathub", ""))

    @Slot()
    def restoreFull(self):
        """Store "추천 구성 다시 설치": delay-sys-helper edition-full (docs/ko/install-edition.md)."""
        self._enqueue(("install", "__edition__", "edition", ""))

    @Slot()
    def installProton(self):
        """Store "Proton 설치 (게임용)" on Lite: delay-sys-helper proton-install (proton-delayos, or umu-launcher on CPUs
        without x86-64-v3; exit 3 = no internet)."""
        self._enqueue(("install", "__proton__", "proton", ""))

    @Slot(str, result=bool)
    def busy(self, key):
        return bool(self._cur and self._cur[1] == key) or any(j[1] == key for j in self._queue)

    @Slot(str, result=float)
    def fraction(self, key):
        return self._state.get(key, (-1, ""))[0]

    def _active(self):
        return bool(self._cur or self._queue)
    active = Property(bool, _active, notify=queueChanged)

    def _get_update_first(self):
        return self._update_first
    # True after proton-install refused (system updates pending): the Store shows the update step instead
    protonUpdateFirst = Property(bool, _get_update_first, notify=queueChanged)

    # ---- queue -----------------------------------------------------------------------
    def _enqueue(self, job):
        if self.busy(job[1]):
            return
        self._queue.append(job)
        self._emit(job[1], 0.0, tr("대기 중"))
        self.queueChanged.emit()
        if not self._cur:
            self._next()

    def _emit(self, key, frac, text):
        self._state[key] = (frac, text)
        self.progress.emit(key, frac, text)

    def _emit_running(self, key, frac, text):
        if self._cur and self._cur[1] == key:      # a progress notice that arrives after the job ended is dropped
            self._emit(key, frac, text)

    def _done(self, key, ok, msg=""):
        global JOBS_DONE
        # 순서가 중요해요. 개수를 먼저 올리고 finished를 보내야 새로 읽은 목록이 설치 뒤의 것이에요.
        JOBS_DONE += 1          # before finished(): the refresh it starts must not get a list read before the job ended
        self._state.pop(key, None)
        self._cur = None
        self.finished.emit(key, ok, msg)
        self.queueChanged.emit()
        self._next()

    def _next(self):
        if not self._queue:
            self.queueChanged.emit()
            return
        self._cur = self._queue.pop(0)
        kind, key, source, pkg = self._cur
        # it runs now: "대기 중" is for jobs behind another one (libflatpak reports nothing while it looks up
        # the app and its runtime, and that part is the one a dead network holds up)
        self._emit(key, 0.0, tr("준비 중"))
        if source == "flathub" and kind in ("install", "update") and not _has_route():
            # no network at all: libflatpak answered "No such ref 'app/…/stable' in remote flathub" (it could
            # not look the app up), which reads as if the app did not exist
            self._fin.emit(key, False, MSG_OFFLINE)
            return
        # 주의(성능): 이걸 바꾸면 느려져요 — gi(libflatpak)는 작업 스레드에서 처음 불러와요. GUI 스레드에서 부르면 창이 멈춰요.
        if source == "flathub" and kind == "install" and _GI[0] is not False:
            # libflatpak or the CLI is decided in the job's thread: the first `import gi` + Flatpak typelib
            # (30-100 ms) held the window at the first 설치 click
            threading.Thread(target=self._gi_or_cli, args=(key, pkg), daemon=True).start()
            return
        if source == "flathub":
            argv = {"install": ["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", pkg],
                    # (no --system: an app installed for this user only is found as well)
                    "remove": ["flatpak", "uninstall", "-y", "--noninteractive", pkg],
                    "update": ["flatpak", "update", "-y", "--noninteractive"]}[kind]
        elif source == "edition":
            argv = ["pkexec", HELPER, "edition-full"]
        elif source == "proton":
            argv = ["pkexec", HELPER, "proton-install"]
        else:
            # one job may name several packages ("wine wine-mono …"): the helper takes them as separate arguments
            argv = ["pkexec", HELPER, "install" if kind == "install" else "remove"] + pkg.split()
        self._run(key, argv)

    # ---- process jobs ------------------------------------------------------------------
    def _run(self, key, argv):
        p = QProcess(self)
        p.setProcessChannelMode(QProcess.MergedChannels)
        if argv[0] == "flatpak":
            # the output is read by its English words (explain(): network, disk, lock; "downloading"): a Korean
            # flatpak answered in Korean and every failure ended as its bare last line. (pkexec resets the
            # environment; delay-sys-helper sets its own locale.)
            env = QProcessEnvironment.systemEnvironment()
            env.insert("LC_ALL", "C")
            p.setProcessEnvironment(env)
        self._proc = p
        buf = {"b": b"", "last": "", "tail": []}

        def ready():
            buf["b"] += bytes(p.readAll().data())
            parts = re.split(rb"[\r\n]", buf["b"])
            buf["b"] = parts.pop()
            for raw in parts:
                line = raw.decode("utf-8", "replace").strip()
                if not line:
                    continue
                buf["last"] = line
                buf["tail"].append(line)
                del buf["tail"][:-60]
                m = re.search(r"\(\s*(\d+)/(\d+)\)\s+(installing|upgrading|removing|reinstalling)", line)
                pc = re.findall(r"(\d{1,3})%", line)
                if m:
                    self._emit(key, 0.5 + 0.5 * int(m.group(1)) / max(1, int(m.group(2))), line)
                elif pc:
                    self._emit(key, min(1.0, int(pc[-1]) / 100.0), line)
                elif "downloading" in line or "Retrieving" in line:
                    f = self._state.get(key, (0, ""))[0]
                    self._emit(key, min(0.5, max(0.02, f + 0.03)), line)

        def fin(code, _st):
            self._proc = None
            # pkexec 126: the password prompt was dismissed (127: not authorized); its own text is English
            cancelled = argv[0] == "pkexec" and code in (126, 127)
            self._update_first = False
            if code == 0:
                msg = buf["last"]
            elif cancelled:
                msg = MSG_AUTH
            elif code == 3 and argv[-1] == "proton-install":
                msg = MSG_OFFLINE      # the helper found no internet connection
            elif code == 4 and argv[-1] == "proton-install":
                msg = tr("먼저 시스템 업데이트가 필요합니다")      # the helper will not install on top of pending system updates
                self._update_first = True
            else:
                # pacman's last line is the generic one ("Errors occurred, no packages were upgraded"): the
                # reason is in an "error:" line before it
                errs = [l for l in buf["tail"] if l.lower().startswith(("error", "warning: failed"))]
                msg = explain("\n".join(buf["tail"])) or (errs[-1] if errs else buf["last"])
            p.deleteLater()
            self._done(key, code == 0, msg)
        started = {"ok": False}
        p.started.connect(lambda: started.update(ok=True))
        p.readyRead.connect(ready)
        p.finished.connect(fin)

        def failed(e):          # the program is missing (finished() does not come then)
            if e == QProcess.FailedToStart and not started["ok"]:
                self._proc = None
                p.deleteLater()
                self._done(key, False, MSG_START)
        p.errorOccurred.connect(failed)
        p.start(argv[0], argv[1:])

    # ---- libflatpak --------------------------------------------------------------------------
    def _gi_ok(self):
        if _GI[0] is None:
            try:
                import gi
                gi.require_version("Flatpak", "1.0")
                from gi.repository import Flatpak  # noqa
                _GI[0] = True
            except Exception:
                _GI[0] = False
        return _GI[0]

    def _gi_or_cli(self, key, pkg):
        """(job thread) libflatpak when it can be loaded, else the flatpak CLI, started on the GUI thread."""
        if self._gi_ok():
            self._gi_install(key, pkg)
        else:
            self._cli.emit(key, ["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", pkg])

    def _gi_install(self, key, app_id):
        from gi.repository import Flatpak, GLib, Gio
        cancel = Gio.Cancellable()
        # watchdog state: "t" = when something last moved, "sig" = what the progress looked like then
        w = {"t": time.monotonic(), "sig": None, "limit": STALL_S, "stalled": False, "operr": "", "lookup": "", "reported": False}
        over = threading.Event()
        once = threading.Lock()

        def finish(ok, msg):        # the job's one answer: from this thread, or from the watchdog when this one is stuck
            with once:
                if w["reported"]:
                    return
                w["reported"] = True
            over.set()
            self._finish_threadsafe(key, ok, msg)

        def moved(sig=None, limit=STALL_S):
            if sig is None or sig != w["sig"]:
                w["sig"] = sig
                w["t"] = time.monotonic()
            w["limit"] = limit

        # 감시 스레드: 2초마다 봐요. 네트워크로 받는 게 있으면 느린 것이지 멈춘 게 아니에요.
        def watchdog():
            rx = _tcp_in()
            while not over.wait(2.0):
                now_rx = _tcp_in()
                if now_rx - rx >= 3:            # TCP segments are arriving (more than a keep-alive): slow is not stalled
                    w["t"] = time.monotonic()
                rx = now_rx
                if time.monotonic() - w["t"] > w["limit"]:
                    w["stalled"] = True
                    cancel.cancel()
                    # A pull ends within seconds of the cancel. The first step does not: libflatpak looks the
                    # app up with a blocking libcurl call whose name lookup (nss-resolve) cannot be
                    # interrupted and waited for more than five minutes on a dead network (seen with gdb).
                    # The job is answered now; that thread ends on its own, cancelled, and its late answer
                    # is dropped by finish().
                    if not over.wait(12.0):
                        finish(False, MSG_STALL)
                    return
        threading.Thread(target=watchdog, name="install-watchdog", daemon=True).start()
        try:
            inst = Flatpak.Installation.new_system(cancel)
            t = Flatpak.Transaction.new_for_installation(inst, cancel)
            t.set_no_interaction(True)
            ref = "app/%s/%s/stable" % (app_id, ARCH)
            try:
                rr = inst.fetch_remote_ref_sync("flathub", Flatpak.RefKind.APP, app_id, ARCH, None, cancel)
                ref = rr.format_ref()
            except Exception as e:
                if cancel.is_cancelled():
                    raise
                w["lookup"] = getattr(e, "message", "") or str(e)    # why the look-up failed (a network error says more than "No such ref")
            moved()
            t.add_install("flathub", ref, None)
            state = {"ops": 1, "idx": 0}

            def on_ready(tr):
                state["ops"] = max(1, len(tr.get_operations()))
                moved()
                return True

            def on_new_op(tr, op, prog):
                ops = tr.get_operations()
                try:
                    state["idx"] = [o.get_ref() for o in ops].index(op.get_ref())
                except Exception:
                    pass
                name = op.get_ref().split("/")[1]
                moved(("op", state["idx"]))

                def changed(pr):
                    pct = pr.get_progress()
                    frac = (state["idx"] + pct / 100.0) / state["ops"]
                    moved((state["idx"], pct, pr.get_bytes_transferred()), DEPLOY_S if pct >= 100 else STALL_S)
                    self._prog.emit(key, frac, "%s %d%%" % (name, pct))
                prog.set_update_frequency(300)
                prog.connect("changed", changed)

            def on_op_error(tr, op, err, details):
                w["operr"] = getattr(err, "message", "") or str(err)
                return False

            t.connect("ready", on_ready)
            t.connect("new-operation", on_new_op)
            t.connect("operation-error", on_op_error)
            if cancel.is_cancelled():       # given up while this thread was stuck: nothing is installed after the answer
                raise GLib.Error("cancelled")
            t.run(cancel)
            finish(True, "")
        except GLib.Error as e:
            msg = e.message or str(e)
            if w["stalled"]:
                finish(False, MSG_STALL)
            elif "already installed" in msg.lower():
                finish(True, "")
            else:
                finish(False, explain(msg + "\n" + w["operr"] + "\n" + w["lookup"]) or w["operr"] or msg)
        except Exception as e:  # noqa
            finish(False, MSG_STALL if w["stalled"] else str(e))
        finally:
            over.set()

    # 진행률은 신호로 GUI 스레드에 넘겨요. 작업 스레드에서 _state를 직접 고치지 않아요.
    # worker thread -> GUI thread (queued: this object lives in the GUI thread). The progress used to be
    # written to _state and emitted straight from the libflatpak thread.
    _prog = Signal(str, float, str)
    _fin = Signal(str, bool, str)
    _cli = Signal(str, list)

    def _finish_threadsafe(self, key, ok, msg):
        self._fin.emit(key, ok, msg)
