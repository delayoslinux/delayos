# 하는 일: Windows 프로그램마다 Proton과 Wine 중 무엇으로 열지 적어 둔 파일(engine-apps.conf)을 읽고 써요.
# 부르는 곳: /usr/bin/delay-winengine --settings (RuntimeApps) 와 --fallback (FallbackAsk).
"""Runtime per Windows program: Proton (the default) or Wine.

~/.config/delayos/engine-apps.conf (read by /usr/local/bin/delay-open before it picks a runtime), one line per program:
    KEY=VALUE        VALUE: auto (Proton first, as for a program without a line) | proton | wine
KEY: the path below drive_c as "C:/Program Files/App/app.exe" when the file is inside a prefix (the same key for the
Proton prefix and the Wine prefix next to it), else "<folder>/<file>" ("Downloads/setup.exe"). Keys are compared
without regard to case; the last line for a key counts; lines starting with # are comments. delay-open writes
"KEY=wine" when "Always use Wine for this app" was ticked in the question after a failed Proton start.

delay-winengine --settings       the list of the programs that have a line (Automatic / Proton / Wine, Forget)
delay-winengine --fallback FILE  "This app didn't start with Proton. Try again with Wine?": prints the answer on
                                 stdout for delay-open: wine-always | wine-once | cancel
"""
import os
import sys
import threading

from PySide6.QtCore import QObject, Qt, Slot, Signal, Property

CONF = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "delayos", "engine-apps.conf")
HEADER = "# Delay Engine: runtime per Windows program (KEY=auto|proton|wine; auto = Proton first). See delay-open.\n"
VALUES = ("auto", "proton", "wine")
PREFIX = os.path.expanduser("~/.local/share/delay/windows")


def app_key(path):
    """The key of a program file (the same rule as delay-open: the first "/drive_c/" of the path counts)."""
    p = path if path.startswith("/") else os.path.join(os.getcwd(), path)
    i = p.find("/drive_c/")
    if i >= 0:
        return "C:/" + p[i + len("/drive_c/"):]
    d, b = p.rsplit("/", 1)
    return d.rsplit("/", 1)[-1] + "/" + b


def read():
    """[(key, value)] in file order, one entry per key (the last line for it)."""
    res = []
    try:
        with open(CONF, encoding="utf-8", errors="surrogateescape") as f:
            for line in f:
                line = line.rstrip("\r\n")
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, _, v = line.rpartition("=")
                v = v.strip().lower()
                if not k or v not in VALUES:
                    continue
                # 같은 프로그램이 또 나오면 앞의 줄은 빼고 마지막 줄만 남겨요(대소문자는 따지지 않아요).
                res = [(a, b) for a, b in res if a.lower() != k.lower()] + [(k, v)]
    except OSError:
        pass
    return res


def write(entries):
    os.makedirs(os.path.dirname(CONF), exist_ok=True)
    # 임시 파일에 다 쓴 뒤 이름을 바꿔요: 쓰는 도중에 꺼져도 원래 파일이 반쯤 쓰인 채 남지 않아요.
    tmp = "%s.%d" % (CONF, os.getpid())
    with open(tmp, "w", encoding="utf-8", errors="surrogateescape") as f:
        f.write(HEADER)
        for k, v in entries:
            if "\n" not in k:
                f.write("%s=%s\n" % (k, v))
    os.replace(tmp, CONF)


def _file_of(key):
    """The program file of a C:/ key in the Proton or the Wine prefix, if it is there."""
    if key[:3].upper() != "C:/":
        return ""
    for base in (PREFIX, PREFIX + "-wine"):
        p = os.path.join(base, "drive_c", key[3:])
        if os.path.isfile(p):
            return p
    return ""


def proton_present():
    """A Proton the Delay Engine can use (delay-open: the system Proton builds, else umu). Lite has none until
    "Install Proton (for games)" (delay-sys-helper proton-install)."""
    import shutil
    return any(os.path.isfile("/usr/share/steam/compatibilitytools.d/%s/proton" % d)
               for d in ("proton-delayos",)) or shutil.which("umu-run") is not None


class RuntimeApps(QObject):
    """The settings window's list: [{key, path, name, runtime}], and whether Proton is installed (Lite: not until
    the one-click install, then the Proton choice is hidden and every program runs with Wine)."""
    itemsChanged = Signal()
    protonChanged = Signal()
    _rebuild = Signal()             # from the name thread, queued to the GUI thread

    def __init__(self):
        super().__init__()
        self._items = []
        self._names = {}                # key -> product name (read from the .exe in a thread)
        self._proton = proton_present()
        self._busy = False
        self._update_needed = False    # proton-install exit 4: system updates pending, nothing was installed
        self._proc = None
        # 이름은 다른 스레드에서 읽어요. 목록을 다시 만드는 일은 신호로 넘겨 화면 스레드에서 해요.
        self._rebuild.connect(self._build, Qt.QueuedConnection)
        self.reload()

    def _get_proton(self):
        return self._proton
    proton = Property(bool, _get_proton, notify=protonChanged)

    def _get_busy(self):
        return self._busy
    busy = Property(bool, _get_busy, notify=protonChanged)

    @Slot()
    def installProton(self):
        """One click: pkexec delay-sys-helper proton-install; afterwards Proton is the default again (auto)."""
        if self._busy or self._proton:
            return
        from PySide6.QtCore import QProcess
        self._proc = QProcess(self)
        self._proc.finished.connect(self._proton_done)
        self._proc.errorOccurred.connect(self._proton_done)     # pkexec missing: not stuck "busy"
        self._busy = True
        self.protonChanged.emit()
        self._proc.start("pkexec", ["/usr/lib/delayos/delay-sys-helper", "proton-install"])

    def _proton_done(self, *_):
        # exit 4: updates are pending, so the helper installed nothing (no partial upgrade); the window offers the
        # normal update flow instead
        p = getattr(self, "_proc", None)
        self._update_needed = (p is not None and p.exitStatus() == p.ExitStatus.NormalExit and p.exitCode() == 4)
        self._busy = False
        self._proton = proton_present()
        self.protonChanged.emit()

    def _get_update_needed(self):
        return self._update_needed
    updateNeeded = Property(bool, _get_update_needed, notify=protonChanged)

    @Slot()
    def openUpdates(self):
        """The normal update flow (Store › 업데이트); updating stays the user's choice."""
        import subprocess
        subprocess.Popen(["delay-store", "--updates"], start_new_session=True)

    def _get_items(self):
        return self._items
    items = Property("QVariantList", _get_items, notify=itemsChanged)

    @Slot()
    def _build(self):
        from engine import _tidy
        out = []
        for k, v in read():
            out.append({"key": k, "runtime": v,
                        "path": k.replace("/", "\\") if k[:3].upper() == "C:/" else k,
                        "name": self._names.get(k) or _tidy(k)})
        self._items = out
        self.itemsChanged.emit()

    @Slot()
    def reload(self):
        self._build()
        todo = [i["key"] for i in self._items if i["key"] not in self._names]
        if todo:
            threading.Thread(target=self._read_names, args=(todo,), daemon=True).start()

    def _read_names(self, keys):
        from engine import product_name
        found = False
        for k in keys:
            p = _file_of(k)
            if p:
                self._names[k] = product_name(p)
                found = True
        if found:
            try:
                self._rebuild.emit()     # queued to the GUI thread
            except RuntimeError:
                pass

    @Slot(str, str)
    def setRuntime(self, key, value):
        if value not in VALUES:
            return
        # the place in the list stays the same
        entries = [(k, value if k.lower() == key.lower() else v) for k, v in read()]
        if not any(k.lower() == key.lower() for k, _ in entries):
            entries.append((key, value))
        self._save(entries)

    @Slot(str)
    def forget(self, key):
        self._save([(k, v) for k, v in read() if k.lower() != key.lower()])

    def _save(self, entries):
        try:
            write(entries)
        except OSError as e:
            print("delay-winengine: %s: %s" % (CONF, e), file=sys.stderr)
        self._build()


class FallbackAsk(QObject):
    """The question after a failed Proton start; the answer goes to stdout (delay-open reads it)."""
    nameChanged = Signal()

    def __init__(self, path):
        super().__init__()
        from engine import _tidy
        self._path = os.path.abspath(path)
        self._name = _tidy(self._path)
        self._done = False
        threading.Thread(target=self._read_name, daemon=True).start()

    def _read_name(self):
        from engine import product_name
        n = product_name(self._path)
        if n != self._name:
            self._name = n
            try:
                self.nameChanged.emit()
            except RuntimeError:
                pass

    def _get_name(self):
        return self._name
    name = Property(str, _get_name, notify=nameChanged)

    @Slot(str)
    def answer(self, choice):
        if self._done:
            return
        self._done = True
        if choice not in ("wine-always", "wine-once"):
            choice = "cancel"
        try:
            sys.stdout.write(choice + "\n")
            sys.stdout.flush()
        except (OSError, ValueError):
            pass
