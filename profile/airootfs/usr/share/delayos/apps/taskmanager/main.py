# 하는 일: 작업 관리자의 본체예요. /proc 을 읽어 프로세스 목록과 성능 수치를 만들고, 작업 끝내기·시작 앱·서비스 관리를 맡아요.
# 부르는 곳: /usr/bin/delay-taskmanager 가 import main 으로 불러요 (앱 메뉴의 org.delayos.TaskManager.desktop → delay-taskmanager).
#            측정 도구 apps/_bench/uibench.py 의 tm 명령도 이 파일의 Backend 를 직접 불러요.
"""작업 관리자 (DelayOS Task Manager) — PySide6 backend.

Refreshes only while the window is visible (QML sets `active`); 1 s by default.
Apps vs. background processes: windows are reported by a small KWin script that calls back over D-Bus.

Where the time goes, and what keeps it off the GUI thread:
- /proc is read by a worker thread (Sampler.sweep), one sweep at a time; the GUI thread only groups, sorts
  and formats the result and tells the view which cells changed. Pointer, scrolling and typing therefore
  never wait for a refresh.
- The first sweep starts before Qt is loaded (Backend.__init__), so the process list is there when the
  window is built instead of being collected while the user waits for the first frame.
- Everything comes straight from /proc and /sys (stat, statm, io, meminfo, diskstats, net/dev). psutil is
  not imported at all (효율성 모드 sets nice and the I/O priority with the kernel calls psutil would make);
  importing it and building its per-process objects cost more than the whole sweep.
- Kernel threads (most entries of /proc on an idle desktop) are recognised by pid + inode from the second
  sweep on and skipped without being opened.
"""
import _thread
import os
import sys
import time

sys.path.insert(0, "/usr/share/delayos/apps/common")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # hwinfo.py
from delayapp import run, lazy  # noqa: E402
from desktopdb import DesktopDB, parse_desktop, name_of  # noqa: E402
from i18n import tr  # noqa: E402

from PySide6.QtCore import (QObject, Slot, Signal, Property, QTimer, QAbstractListModel, QModelIndex, Qt,  # noqa: E402
                            QByteArray, ClassInfo)

# 주의(성능): 이걸 바꾸면 느려져요 — 아래 모듈은 처음 쓸 때 읽어요(lazy). 맨 위에서 바로 import 하면 창이 뜨기 전에 전부 읽느라 시작이 늦어져요
# needed for single actions only (end task, run, start-up apps, services), not for showing the window
json = lazy("json")
hwinfo = lazy("hwinfo")      # hardware details of the 성능 page (imported when that page is first sampled)
sensors = lazy("sensors")    # temperatures, fans, power, clocks, batteries (성능 page only; sysfs, no root)
shlex = lazy("shlex")
signal = lazy("signal")
subprocess = lazy("subprocess")

HERE = os.path.dirname(os.path.abspath(__file__))
CONF = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.expanduser("~/.config")), "delayos-taskmanager.json")
NCPU = os.cpu_count() or 1
MYUID = os.getuid()
HZ = os.sysconf("SC_CLK_TCK")
PAGE = os.sysconf("SC_PAGE_SIZE")
# /proc/<pid>/stat state letter -> status name
PROC_STATE = {b"R": "running", b"S": "sleeping", b"D": "disk-sleep", b"T": "stopped", b"t": "tracing-stop",
              b"Z": "zombie", b"X": "dead", b"x": "dead", b"I": "idle", b"P": "parked", b"W": "waking", b"K": "wake-kill"}

ROLES = ["key", "kind", "depth", "name", "icon", "count", "expanded", "status", "cpu", "mem", "disk", "net",
         "pid", "user", "cmd", "threads", "hcpu", "hmem", "hdisk"]

# 주의(성능): 이걸 바꾸면 느려져요 — /proc 파일을 1초마다 수백 개 읽어요. 보통의 open() 은 파일 객체를 만들고 글자로 바꾸느라 몇 배 느려요
_open, _osread, _close = os.open, os.read, os.close


def _read(path, size=4096):
    """One read() of a small /proc or /sys file (bytes). Unbuffered: no file object, no decoding."""
    fd = _open(path, 0)
    try:
        return _osread(fd, size)
    finally:
        _close(fd)


def _readall(path):
    fd = _open(path, 0)
    try:
        parts = []
        while True:
            b = _osread(fd, 65536)
            if not b:
                break
            parts.append(b)
        return b"".join(parts)
    finally:
        _close(fd)


def _tier():
    """Hardware tier written at boot by delay-hwtier.service (missing: high)."""
    try:
        return _read("/run/delay/hwtier", 64).decode().strip() or "high"
    except OSError:
        return "high"


def _is_disk(n):
    """Whole physical disks: sda, vdb, hdc, xvda, nvme0n1, mmcblk0 (no partitions, loop, zram, dm)."""
    for p in ("sd", "vd", "hd", "xvd"):
        if n.startswith(p):
            r = n[len(p):]
            return bool(r) and r.isascii() and r.isalpha() and r.islower()
    if n.startswith("nvme"):
        a, sep, b = n[4:].partition("n")
        return bool(sep) and a.isascii() and a.isdigit() and b.isascii() and b.isdigit()
    if n.startswith("mmcblk"):
        r = n[6:]
        return r.isascii() and r.isdigit()
    return False


class RowModel(QAbstractListModel):
    """List model that tells the view exactly what changed, so it keeps its delegates and its scroll position."""

    def __init__(self):
        super().__init__()
        self._rows = []
        self._roles = {Qt.UserRole + i: QByteArray(r.encode()) for i, r in enumerate(ROLES)}
        self._rid = {r: Qt.UserRole + i for i, r in enumerate(ROLES)}

    def roleNames(self):
        return self._roles

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self._rows)

    @Slot(str, result=int)
    def indexOfKey(self, key):
        """Row of a key now, -1 when it is gone (ProcTable: the keyboard acts on the selected row, and a list
        sorted by CPU or memory puts another process at the remembered position with every refresh)."""
        for i, r in enumerate(self._rows):
            if r.get("key") == key:
                return i
        return -1

    # 주의(성능): 이걸 바꾸면 느려져요 — 보이는 칸마다 불려요(정렬 한 번에 약 500번). 검사나 계산을 한 줄만 더해도 그만큼 곱해져요
    def data(self, index, role, _key={Qt.UserRole + i: r for i, r in enumerate(ROLES)}.get):
        # called once per visible cell and role after every change (a sort re-reads ~500 of them): one
        # dict lookup for the role name, row() instead of isValid() + row() (an invalid index has row -1)
        r = index.row()
        if r < 0:
            return None
        try:
            return self._rows[r].get(_key(role))
        except IndexError:
            return None

    # 주의(성능): 이걸 바꾸면 느려져요 — 바뀐 줄과 바뀐 칸(역할)만 화면에 알려요. 전부 알리면 1초마다 보이는 칸을 모두 다시 읽어요
    def _emit_changed(self, before, rows):
        """dataChanged for the runs of rows whose content differs, naming the roles that differ.
        On an idle system most rows read the same from one second to the next, and in a row that did change
        it is the CPU or memory cell: the view then re-reads those two values through Python, not all 19
        roles of every visible row."""
        rid = self._rid
        start = -1
        roles = set()
        for i, r in enumerate(rows):
            b = before[i]
            ch = None
            if r is not b and r != b:
                ch = [rid[k] for k in ROLES if r.get(k) != b.get(k)]
            if ch:
                if start < 0:
                    start = i
                roles.update(ch)
            elif start >= 0:
                self.dataChanged.emit(self.index(start), self.index(i - 1), sorted(roles))
                start = -1
                roles = set()
        if start >= 0:
            self.dataChanged.emit(self.index(start), self.index(len(rows) - 1), sorted(roles))

    def update(self, rows):
        cur = self._rows
        old = [r["key"] for r in cur]
        new = [r["key"] for r in rows]
        if old != new:
            cur = self._restructure(cur, old, new, rows)
        self._rows = rows
        self._emit_changed(cur, rows)

    # 주의(성능): 이걸 바꾸면 느려져요 — 줄을 필요한 만큼만 넣고 빼요. 모델 전체를 새로 만들면(reset) 1초마다 줄을 다 부수고 스크롤 위치도 잃어요
    def _restructure(self, cur, old, new, rows):
        """Make the model as long as `rows`, with as few structural changes as possible. Returns the rows the
        view now shows at each position (same length as `rows`), for _emit_changed.

        - Processes came and went but the rest kept its order (the usual case with the list sorted by name):
          exactly those rows are removed and inserted, in one linear pass.
        - The order changed (sorted by CPU or memory, another sort column, another page): every row keeps its
          place and gets its new content; only the tail grows or shrinks. A reordered list looks the same
          either way, and the view keeps all its delegates instead of destroying and rebuilding rows.
        (This replaced difflib.SequenceMatcher, which is quadratic on a reordered list and ran on the GUI
        thread at every refresh while the list was sorted by CPU.)"""
        so, sn = set(old), set(new)
        if len(so) == len(old) and len(sn) == len(new) and \
                [k for k in old if k in sn] == [k for k in new if k in so]:
            cur = list(cur)
            i = len(old)
            while i > 0:                                  # removals, last run first: earlier indexes stay valid
                if old[i - 1] in sn:
                    i -= 1
                    continue
                j = i
                while i > 0 and old[i - 1] not in sn:
                    i -= 1
                self.beginRemoveRows(QModelIndex(), i, j - 1)
                del cur[i:j]
                self._rows = cur
                self.endRemoveRows()
            j, n = 0, len(new)
            while j < n:                                  # insertions, first run first: cur matches new up to j
                if new[j] in so:
                    j += 1
                    continue
                a = j
                while j < n and new[j] not in so:
                    j += 1
                self.beginInsertRows(QModelIndex(), a, j - 1)
                cur[a:a] = rows[a:j]
                self._rows = cur
                self.endInsertRows()
            return cur
        n0, n1 = len(cur), len(rows)
        if n1 < n0:
            self.beginRemoveRows(QModelIndex(), n1, n0 - 1)
            cur = cur[:n1]
            self._rows = cur
            self.endRemoveRows()
        elif n1 > n0:
            self.beginInsertRows(QModelIndex(), n0, n1 - 1)
            cur = cur + rows[n0:]
            self._rows = cur
            self.endInsertRows()
        return cur


@ClassInfo({"D-Bus Interface": "org.delayos.TaskManager"})
class WindowSink(QObject):
    """Receives window add/remove calls from the KWin script."""
    changed = Signal()

    def __init__(self):
        super().__init__()
        self.windows = {}       # internalId -> (pid, resourceClass, caption)

    @Slot(int, str, str, str)
    def windowAdded(self, pid, rclass, caption, wid):
        self.windows[wid] = (pid, rclass, caption)
        self.changed.emit()

    @Slot(str)
    def windowRemoved(self, wid):
        self.windows.pop(wid, None)
        self.changed.emit()


KWIN_SCRIPT = r"""
function rep(w) {
    if (!w || !w.normalWindow || w.skipTaskbar) return;
    callDBus("org.delayos.TaskManager", "/windows", "org.delayos.TaskManager", "windowAdded",
             w.pid, String(w.resourceClass), String(w.caption), String(w.internalId));
}
for (const w of workspace.windowList()) rep(w);
workspace.windowAdded.connect(rep);
workspace.windowRemoved.connect(function (w) {
    callDBus("org.delayos.TaskManager", "/windows", "org.delayos.TaskManager", "windowRemoved", String(w.internalId));
});
"""


class Sampler:
    """One sweep over /proc; keeps the previous counters to compute rates. Runs on the worker thread."""

    def __init__(self):
        self.prev = {}            # pid -> (cpu_time, io_bytes)
        self.prev_t = None
        self.prev_cpu = None      # (busy, total) jiffies of all CPUs
        self.prev_disk = None     # summed busy ms of all block devices
        self.prev_net = None      # summed bytes of all interfaces
        self.efficiency = set()   # pids put into 효율성 모드 (GUI thread)
        self.static = {}          # pid -> (start time, name, user, exe, cmd, is_mine, times_read): cached per process
        self.kthreads = {}        # pid -> inode of /proc/<pid>, for kernel threads
        self.rawstat = {}         # pid -> (stat bytes, ppid, start, cpu time, mem, nice, threads, status, io, idle row dict or None) of the last sweep
        self.users = {}           # uid -> user name
        self.mem = {}             # /proc/meminfo of the last sweep (bytes)
        self.disks = {}           # device -> (read bytes, written bytes, busy ms)
        self.nets = {}            # interface -> (bytes sent, bytes received)
        self.nic = {}             # interface -> (running, speed in Mbit/s or 0)
        self._nic_key = None
        self._nic_t = 0.0
        self._whole = set()       # block devices that are whole disks (/sys/block)
        self._disk_names = None
        self.pnet = {}            # pid -> network bytes/s of its TCP connections (the 네트워크 column)
        self._socks = None        # (local, peer) -> (pid, bytes sent + received) of the last sweep

    def net_sweep(self, dt):
        """Network rate of each process from its TCP connections (`ss -tinp`: bytes_acked and bytes_received
        per connection, the process that owns it). Only the person's own processes are named by ss, as in
        Windows for a standard user. UDP (QUIC, games) has no byte counters there and is not counted."""
        socks = {}
        try:
            out = subprocess.run(["ss", "-tinpHn"], capture_output=True, timeout=3).stdout.decode("utf-8", "replace")
        except (OSError, subprocess.SubprocessError):
            self.pnet = {}
            return
        key = pid = None
        for line in out.split("\n"):
            if not line:
                continue
            if not line[0].isspace():
                f = line.split()
                key = pid = None
                if len(f) >= 5 and "pid=" in line:
                    try:
                        pid = int(line.split("pid=", 1)[1].split(",", 1)[0].split(")", 1)[0])
                        key = (f[3], f[4])
                    except ValueError:
                        pid = None
                continue
            if pid is None:
                continue
            b = 0
            for w in line.split():
                if w.startswith(("bytes_acked:", "bytes_received:")):
                    try:
                        b += int(w.split(":", 1)[1])
                    except ValueError:
                        pass
            socks[key] = (pid, b)
        rates = {}
        if self._socks is not None and dt:
            prev = self._socks
            for k, (p, b) in socks.items():
                o = prev.get(k)
                d = b - o[1] if (o is not None and o[0] == p) else b    # a new connection: all of it is new
                if d > 0:
                    rates[p] = rates.get(p, 0.0) + d / dt
        self._socks = socks
        self.pnet = rates

    def _user(self, uid):
        u = self.users.get(uid)
        if u is None:
            try:
                import pwd
                u = pwd.getpwuid(uid).pw_name
            except (KeyError, OSError, ImportError):
                u = str(uid)
            self.users[uid] = u
        return u

    def _static(self, base, comm, start, st):
        """Name, user and command line of a process: read when it is first seen and once more at the next
        sweep (a fresh fork may still exec), then cached until the pid goes away."""
        try:
            raw = _readall(base + "/cmdline")
        except OSError:
            raw = b""
        cmdl = []
        if raw:
            data = raw.decode("utf-8", "replace")
            sep = "\x00" if data.endswith("\x00") else " "
            if data.endswith(sep):
                data = data[:-1]
            cmdl = data.split(sep)
            if sep == "\x00" and len(cmdl) == 1 and " " in data:
                cmdl = data.split(" ")       # some programs rewrite their arguments separated by spaces
        name = comm
        if len(name) >= 15 and cmdl:         # the kernel cuts the name at 15 characters
            ext = os.path.basename(cmdl[0])
            if ext.startswith(name):
                name = ext
        user, mine = "", False
        try:
            for line in _read(base + "/status", 2048).split(b"\n"):
                if line.startswith(b"Uid:"):
                    uid = int(line.split()[1])       # real uid
                    user, mine = self._user(uid), uid == MYUID
                    break
        except (OSError, ValueError, IndexError):
            pass
        seen = st[6] + 1 if (st and st[0] == start) else 1
        return (start, name or "?", user, "", " ".join(cmdl)[:400], mine, seen)

    def sweep(self):
        now = time.monotonic()
        dt = (now - self.prev_t) if self.prev_t else None
        procs = []
        cur = {}
        static = {}
        kth, nkth = self.kthreads, {}
        prev, old_static = self.prev, self.static
        rawc, nraw = self.rawstat, {}
        state_of = PROC_STATE.get
        with os.scandir("/proc") as it:
            for ent in it:
                name = ent.name
                if not name.isdigit():
                    continue
                pid = int(name)
                ino = ent.inode()
                # 주의(성능): 이걸 바꾸면 느려져요 — 커널 스레드(/proc 항목의 대부분)는 한 번 알아낸 뒤로 파일을 열지도 않고 건너뛰어요
                if kth.get(pid) == ino:                   # known kernel thread (the inode is per process)
                    nkth[pid] = ino
                    continue
                base = "/proc/" + name
                try:
                    fd = _open(base + "/stat", 0)
                    try:
                        raw = _osread(fd, 2048)
                    finally:
                        _close(fd)
                except OSError:
                    continue
                # 주의(성능): 이걸 바꾸면 느려져요 — stat 내용이 지난번과 똑같으면(자고 있는 프로세스) 다른 파일을 읽지 않고 지난 결과를 그대로 써요
                # Fast path: /proc/<pid>/stat byte for byte as one sweep ago (same CPU time, state, RSS, page
                # faults, threads): the process slept through the interval. Most of an idle desktop's processes
                # do, every second. They cost one read instead of three to four, and nothing is parsed; their
                # private memory and I/O counters are taken as they were (memory changes show in RSS, I/O needs
                # CPU time, both in stat).
                old = rawc.get(pid)
                if old is not None and old[0] == raw:
                    st = old_static[pid]
                    static[pid] = st
                    cpu_t, io_b = old[3], old[8]
                    cur[pid] = (cpu_t, io_b)
                    # the row of a sleeping process is the same every sweep: made at its first quiet sweep and
                    # handed out again (process dicts are never changed after a sweep)
                    d = old[9]
                    if d is None:
                        d = {"pid": pid, "ppid": old[1], "name": st[1], "user": st[2],
                             "status": old[7], "cpu": 0.0, "mem": old[4], "disk": 0.0,
                             "threads": old[6], "nice": old[5], "exe": st[3], "cmd": st[4],
                             "cputime": cpu_t}
                        old = old[:9] + (d,)
                    nraw[pid] = old
                    procs.append(d)
                    continue
                try:
                    # 어려운 부분: 프로세스 이름에 괄호나 빈칸이 들어 있을 수 있어서, 마지막 ")" 뒤부터 칸을 나눠요
                    rp = raw.rindex(b")")
                    fs = raw[rp + 2:].split()             # fs[0] = state, the field after "(comm)"
                    ppid = int(fs[1])
                    if pid == 2 or ppid == 2:             # kernel threads
                        nkth[pid] = ino
                        continue
                    fd = _open(base + "/statm", 0)
                    try:
                        sm = _osread(fd, 256).split()
                    finally:
                        _close(fd)
                    start = fs[19]                        # start time: tells a reused pid from the old process
                    cpu_t = (int(fs[11]) + int(fs[12])) / HZ
                    mem = (int(sm[1]) - int(sm[2])) * PAGE
                    if mem < 0:
                        mem = 0
                    nice, threads = int(fs[16]), int(fs[17])
                except (OSError, ValueError, IndexError):
                    continue
                st = old_static.get(pid)
                # 어려운 부분: 이름·명령줄은 처음 볼 때와 그다음 한 번, 두 번만 읽어요 (막 생긴 프로세스는 곧 이름이 바뀔 수 있어요). st[6] 이 읽은 횟수예요
                if st is None or st[0] != start or st[6] < 2:
                    comm = raw[raw.index(b"(") + 1:rp].decode("utf-8", "replace")
                    st = self._static(base, comm, start, st)
                static[pid] = st
                io_b = 0
                if st[5]:
                    try:
                        fd = _open(base + "/io", 0)
                        try:
                            io = _osread(fd, 512)
                        finally:
                            _close(fd)
                        for line in io.split(b"\n"):
                            if line.startswith((b"read_bytes", b"write_bytes")):
                                io_b += int(line.split()[1])
                    except (OSError, ValueError, IndexError):
                        io_b = 0
                cur[pid] = (cpu_t, io_b)
                cpu = disk = 0.0
                if dt:
                    pv = prev.get(pid)
                    if pv is not None:
                        cpu = (cpu_t - pv[0]) / dt / NCPU * 100.0
                        if cpu < 0.0:
                            cpu = 0.0
                        disk = (io_b - pv[1]) / dt
                        if disk < 0.0:
                            disk = 0.0
                status = state_of(fs[0], "sleeping")
                if st[6] >= 2:            # name and command line settled: the fast path may use this sweep
                    nraw[pid] = (raw, ppid, start, cpu_t, mem, nice, threads, status, io_b, None)
                procs.append({"pid": pid, "ppid": ppid, "name": st[1], "user": st[2],
                              "status": status, "cpu": cpu, "mem": mem, "disk": disk,
                              "threads": threads, "nice": nice, "exe": st[3], "cmd": st[4],
                              "cputime": cpu_t})
        self.prev = cur
        self.prev_t = now
        self.static = static
        self.rawstat = nraw
        self.kthreads = nkth
        self.net_sweep(dt)
        return procs, self._totals(now, dt)

    # ---------- system totals (the same sources and arithmetic psutil uses) ----------
    def _totals(self, now, dt):
        tot = {"cpu": 0.0, "mem": 0.0, "disk": 0.0, "net": 0.0}
        try:
            v = [int(x) for x in _read("/proc/stat", 512).split(b"\n", 1)[0].split()[1:9]]
            total = sum(v)
            busy = total - v[3] - v[4]                    # all but idle and iowait
            if self.prev_cpu:
                db, dtot = busy - self.prev_cpu[0], total - self.prev_cpu[1]
                if dtot > 0:
                    tot["cpu"] = round(min(100.0, max(0.0, db / dtot * 100.0)), 1)
            self.prev_cpu = (busy, total)
        except (OSError, ValueError, IndexError):
            pass
        try:
            m = {}
            for line in _read("/proc/meminfo", 16384).split(b"\n"):
                k, sep, val = line.partition(b":")
                if sep:
                    m[k.decode()] = int(val.split()[0]) * 1024
            self.mem = m
            total = m.get("MemTotal", 0)
            if total:
                tot["mem"] = round((total - m.get("MemAvailable", m.get("MemFree", 0))) / total * 100.0, 1)
        except (OSError, ValueError, IndexError):
            pass
        try:
            disks = {}
            for line in _readall("/proc/diskstats").split(b"\n"):
                f = line.split()
                if len(f) >= 14:
                    # read bytes, written bytes, busy ms, requests done, ms spent on them (평균 응답 시간)
                    disks[f[2].decode()] = (int(f[5]) * 512, int(f[9]) * 512, int(f[12]),
                                            int(f[3]) + int(f[7]), int(f[6]) + int(f[10]))
            self.disks = disks
            names = frozenset(disks)
            if names != self._disk_names:                 # a disk appeared or went away: which are whole disks?
                self._disk_names = names
                try:
                    # not loop / zram / ram / device-mapper / md / nbd / optical: their busy time is that of the disks under
                    # them (LUKS or LVM counted a disk twice) or none at all (zram swap showed as disk activity)
                    self._whole = {n.replace("!", "/") for n in os.listdir("/sys/block")
                                   if not n.startswith(("loop", "zram", "ram", "dm-", "md", "nbd", "sr", "fd"))}
                except OSError:
                    self._whole = set(n for n in disks if _is_disk(n))
            whole = self._whole
            busy = sum(d[2] for n, d in disks.items() if n in whole)
            if self.prev_disk is not None and dt:
                tot["disk"] = min(100.0, max(0.0, (busy - self.prev_disk) / (dt * 1000.0) * 100.0))
            self.prev_disk = busy
        except (OSError, ValueError, IndexError):
            pass
        try:
            nets = {}
            for line in _readall("/proc/net/dev").split(b"\n")[2:]:
                name, sep, rest = line.rpartition(b":")
                if sep:
                    f = rest.split()
                    nets[name.strip().decode()] = (int(f[8]), int(f[0]))
            self.nets = nets
            key = tuple(sorted(nets))
            if key != self._nic_key or now - self._nic_t > 5.0:      # link state and speed: every 5 s
                nic = {}
                for n in key:
                    try:
                        # "running" as ifconfig shows it: administratively up and the link not known to be
                        # down (sysfs does not show IFF_RUNNING itself; the kernel derives it from operstate)
                        flags = int(_read("/sys/class/net/%s/flags" % n, 64), 16)
                        oper = _read("/sys/class/net/%s/operstate" % n, 64).strip()
                    except (OSError, ValueError):
                        continue
                    try:
                        speed = int(_read("/sys/class/net/%s/speed" % n, 64))
                    except (OSError, ValueError):
                        speed = 0
                    nic[n] = (bool(flags & 1) and oper in (b"up", b"unknown"), speed if speed > 0 else 0)
                self.nic, self._nic_key, self._nic_t = nic, key, now
            nbytes = sum(a + b for a, b in nets.values())
            if self.prev_net is not None and dt:
                bps = (nbytes - self.prev_net) * 8 / dt
                speed = max([s for k, (up, s) in self.nic.items() if up and k != "lo" and s > 0] or [1000])
                tot["net"] = min(100.0, max(0.0, bps / (speed * 1e6) * 100.0))
            self.prev_net = nbytes
        except (OSError, ValueError, IndexError):
            pass
        return tot


def fmt_mem(b):
    mb = b / 1048576.0
    if mb >= 1024:
        return "%.1f GB" % (mb / 1024)
    return "%.1f MB" % mb


def fmt_bps(bits):
    """Network rate as Windows writes it: 0 Kbps, 840 Kbps, 12.4 Mbps, 1.2 Gbps."""
    if bits >= 1e9:
        return "%.1f Gbps" % (bits / 1e9)
    if bits >= 1e6:
        return "%.1f Mbps" % (bits / 1e6)
    return "%.0f Kbps" % (bits / 1e3)


def fmt_rate(bps):
    mb = bps / 1048576.0
    if mb >= 0.1:
        return "%.1f MB/s" % mb
    if bps >= 1024:
        return "%d KB/s" % (bps / 1024)
    return "0 MB/s"


# Autostart entries of the virtual machine guest tools: they do nothing outside their own hypervisor
# (delay-postinstall removes the packages on a real PC; the live session still has them).
_VM_AUTOSTART = {"spice-vdagent.desktop", "vboxclient.desktop", "vmware-user.desktop"}


_VM = None


def _in_vm():
    global _VM
    if _VM is None:               # asked at every read of the 시작 앱 list; the answer cannot change while we run
        try:
            _VM = b" hypervisor" in _readall("/proc/cpuinfo")
        except OSError:
            _VM = False
    return _VM


def _kconfig_value(fname, group, key):
    """The value of key in [group] of a KConfig file, the user's copy first, then /etc/xdg (None: not set)."""
    for d in (os.path.expanduser("~/.config"), "/etc/xdg"):
        try:
            with open(os.path.join(d, fname), encoding="utf-8", errors="replace") as f:
                cur = None
                for line in f:
                    line = line.strip()
                    if line.startswith("["):
                        cur = line[1:line.find("]")]
                    elif cur == group and "=" in line and line.split("=", 1)[0].strip() == key:
                        return line.split("=", 1)[1].strip()
        except OSError:
            continue
    return None


def _will_start(fn, e, in_vm):
    """False for an entry that is never started at login on this PC, so the list shows what really runs:
    a KDE condition that is off (X-KDE-autostart-condition=file:group:key:default, e.g. Baloo with file
    indexing off, the backup scheduler without backups), a program that is not installed (TryExec),
    a DelayOS start-on-use entry whose file is not there yet (X-DelayOS-Needs: KDE Connect without a
    paired phone, the Clock alarm daemon without an alarm), one DelayOS switched off (X-DelayOS-Hide)
    and the guest tools of virtual machines on a real PC."""
    if e.get("X-DelayOS-Hide", "").lower() == "true":
        return False
    if fn in _VM_AUTOSTART and not in_vm:
        return False
    cond = e.get("X-KDE-autostart-condition", "")
    if cond.count(":") >= 3:
        fname, group, key, default = cond.split(":", 3)
        val = _kconfig_value(fname, group, key)
        if (val if val is not None else default).strip().lower() not in ("true", "1", "yes", "on"):
            return False
    tryexec = e.get("TryExec", "")
    if tryexec and not (os.path.isabs(tryexec) and os.access(tryexec, os.X_OK)) and not any(
            os.access(os.path.join(p, tryexec), os.X_OK) for p in os.environ.get("PATH", "/usr/bin").split(":")):
        return False
    need = e.get("X-DelayOS-Needs", "")
    if need:
        try:
            if os.path.getsize(os.path.expanduser(need)) == 0:
                return False
        except OSError:
            return False
    return True


_NR_IOPRIO_SET = {"x86_64": 251, "aarch64": 30}      # ioprio_set(2); the C library has no wrapper for it


# 주의(성능): 이걸 바꾸면 느려져요 — 효율성 모드를 처음 누를 때 psutil 을 import 하면 창이 그동안 멈춰요. 그래서 커널 호출을 직접 불러요
def _ioprio_idle(pid):
    """I/O priority class "idle" for one process: ioprio_set(IOPRIO_WHO_PROCESS, pid, IOPRIO_CLASS_IDLE << 13),
    the very call psutil's Process.ionice(IOPRIO_CLASS_IDLE) makes. Done through ctypes because importing
    psutil on the GUI thread held the first click on 효율성 모드 (measured: a fresh interpreter with psutil 19.5 ms, with ctypes 9.1 ms; more from
    a cold disk; ctypes is a few ms). A failure is ignored, as it was. On a CPU architecture whose syscall
    number is not listed psutil is still used."""
    nr = _NR_IOPRIO_SET.get(os.uname().machine)
    if nr is None:
        import psutil
        psutil.Process(pid).ionice(psutil.IOPRIO_CLASS_IDLE)
        return
    import ctypes
    ctypes.CDLL(None).syscall(ctypes.c_long(nr), ctypes.c_int(1), ctypes.c_int(pid), ctypes.c_int(3 << 13))


class Backend(QObject):
    totalsChanged = Signal()
    perfChanged = Signal()
    activeChanged = Signal()
    exposedChanged = Signal()
    intervalChanged = Signal()
    listChanged = Signal()
    servicesChanged = Signal()
    toast = Signal(str)
    _sampled = Signal()           # worker thread -> GUI thread: a sweep is ready in _pending
    _perf_ready = Signal()        # worker thread -> GUI thread: _late_perf is ready
    _svc_done = Signal()
    _db_ready = Signal()

    def __init__(self):
        super().__init__()
        self.model = RowModel()
        self.sampler = Sampler()
        self.windows = WindowSink()
        self.windows.changed.connect(self._schedule)
        self.db = None
        self._db_loading = False
        self._active = False
        self._exposed = True        # False while the window is minimised or on another desktop (lean.py)
        self._stale = False         # the window list changed while not exposed: rebuild when shown again
        self._interval = 1000
        self._page = "processes"
        self._filter = ""
        self._sort = "name"
        self._desc = False
        self._expanded = set()
        self._rcache = {}         # row key -> (signature, row dict) of the last refresh (see _row)
        self._rnext = {}
        self._procs = []
        self._have = False        # a sweep has been shown
        self._totals = {"cpu": 0, "mem": 0, "disk": 0, "net": 0}
        self._hist = {}           # perf key -> list of last 60 values (worker thread)
        self._perf = []
        self._perf_built = False  # worker thread
        self._prevd = None        # (time, per-disk counters) of the last performance sample (worker thread)
        self._prevn = None
        self._mnts, self._mnt_t = None, 0.0   # disk -> mount points etc. (performance page, every 5 s)
        self._addrs, self._addr_t = {}, 0.0   # interface -> (IPv4, IPv6, SSID), every 5 s
        self._sens = None         # sensors.Sensors (worker thread), made at the first sample of the 성능 page
        self._fahr = False        # °F in a US locale
        self._wcache = {}         # window class -> desktop entry
        self._services = []
        self._autostart = {}      # autostart .desktop path -> (file signature, parsed entry), see _autostart_entry
        self._kwin_loaded = False
        self._closing = False
        self._lock = _thread.allocate_lock()
        self._busy = False        # a sweep is running
        self._pending = None      # (procs, totals, perf) from the worker
        self._late_perf = None    # 성능 page data built after the first sweep was handed over (see _work)
        # 어려운 부분: 읽는 스레드 → 창 스레드로 결과를 넘기는 통로예요. QueuedConnection 이라서 _ingest 는 늘 창 스레드에서 돌아요
        self._sampled.connect(self._ingest, Qt.QueuedConnection)
        self._perf_ready.connect(self._ingest_perf, Qt.QueuedConnection)
        self._svc_done.connect(self.servicesChanged, Qt.QueuedConnection)
        self.timer = QTimer(self)
        self.timer.timeout.connect(self.tick)
        self._soon = QTimer(self)
        self._soon.setSingleShot(True)
        self._soon.setInterval(40)
        self._soon.timeout.connect(self.rebuild)
        self._db_ready.connect(self._schedule, Qt.QueuedConnection)
        self._load_conf()
        self._page = self.startPage if isinstance(self.startPage, str) else "processes"
        # 주의(성능): 이걸 바꾸면 느려져요 — 창을 만드는 동안 첫 읽기를 미리 시작해요. 빼면 창이 뜬 뒤에야 목록이 채워져요
        self.tick()               # first sweep now, in the background, while Qt and the window are being set up

    # ---------- config ----------
    def _load_conf(self):
        # default refresh: 1 s; 2 s on the potato tier (docs/ko/hw-tier.md: 2 cores or no GPU), where a refresh
        # and the redraw of the changed cells are a larger share of the machine. A speed the user picked wins.
        self._interval = 2000 if _tier() == "potato" else 1000
        try:
            with open(CONF) as f:
                c = json.load(f)
            self._interval = int(c.get("interval", self._interval))
            self.startPage = c.get("startPage", "processes")
        except (OSError, ValueError, TypeError, AttributeError):    # (a hand-edited file: null, a list ...)
            self.startPage = "processes"

    def _save_conf(self):
        try:
            with open(CONF, "w") as f:
                json.dump({"interval": self._interval, "startPage": self.startPage}, f)
        except OSError:
            pass

    @Slot(result=str)
    def getStartPage(self):
        return self.startPage

    @Slot(str)
    def setStartPage(self, p):
        self.startPage = p
        self._save_conf()

    # ---------- properties ----------
    def _get_active(self):
        return self._active

    def _set_active(self, v):
        if v == self._active:
            return
        self._active = v
        if v:
            self._ingest()        # the sweep made during start-up, if it is ready: no waiting for the event loop
            self.tick()
            if self._interval > 0:
                self.timer.start(self._interval)
        else:
            self.timer.stop()
            self._stop_nvsmi()
        self.activeChanged.emit()
    active = Property(bool, _get_active, _set_active, notify=activeChanged)

    # 주의(성능): 이걸 바꾸면 느려져요 — 창이 최소화되거나 가려지면 새로 고침을 멈추는 스위치예요. 없애면 안 보이는 동안에도 1초마다 CPU 를 써요
    def windowExposed(self, exposed):
        # Called by lean.py. QML binds `active` to this, so sampling stops while nobody can see the window
        # and starts again, with a sample at once, before the first frame after it is back.
        if exposed != self._exposed:
            self._exposed = exposed
            if exposed and self._stale:           # windows came or went while hidden (see _schedule)
                self._stale = False
                self.rebuild()
            self.exposedChanged.emit()
    exposed = Property(bool, lambda self: self._exposed, notify=exposedChanged)

    def _get_interval(self):
        return self._interval

    def _set_interval(self, v):
        self._interval = v
        self.timer.stop()
        if self._active and v > 0:
            self.timer.start(v)
        self._save_conf()
        self.intervalChanged.emit()
    interval = Property(int, _get_interval, _set_interval, notify=intervalChanged)

    def _get_totals(self):
        return self._totals
    totals = Property("QVariant", _get_totals, notify=totalsChanged)

    def _get_perf(self):
        return self._perf
    perf = Property("QVariant", _get_perf, notify=perfChanged)

    def _get_model(self):
        return self.model
    rows = Property(QObject, _get_model, constant=True)

    # ---------- KWin window tracking ----------
    @Slot()
    def startWindowTracking(self):
        """Asked for by the window once its first frame is on screen (three D-Bus round trips to KWin)."""
        if self._kwin_loaded:
            return
        try:
            from PySide6.QtDBus import QDBusConnection
            bus = QDBusConnection.sessionBus()
            if not bus.registerService("org.delayos.TaskManager"):
                return
            bus.registerObject("/windows", self.windows, QDBusConnection.RegisterOption.ExportAllSlots)
            path = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "delay-taskmanager-kwin.js")
            with open(path, "w") as f:
                f.write(KWIN_SCRIPT)
            self._kwin("/Scripting", "org.kde.kwin.Scripting", "unloadScript", "delay-taskmanager")
            args = self._kwin("/Scripting", "org.kde.kwin.Scripting", "loadScript", path, "delay-taskmanager")
            if args and isinstance(args[0], int) and not isinstance(args[0], bool):
                self._kwin("/Scripting/Script%d" % args[0], "org.kde.kwin.Script", "run")
                self._kwin_loaded = True
        except Exception as e:  # pragma: no cover
            print("window tracking unavailable:", e, file=sys.stderr)

    @staticmethod
    def _kwin(path, iface, method, *args):
        """One blocking call to KWin; returns the reply arguments. A plain message where possible: a
        QDBusInterface first introspects the object, which is a second round trip per object."""
        from PySide6.QtDBus import QDBusConnection
        bus = QDBusConnection.sessionBus()
        try:
            from PySide6.QtDBus import QDBusMessage
            msg = QDBusMessage.createMethodCall("org.kde.KWin", path, iface, method)
            if args:
                msg.setArguments(list(args))
            return bus.call(msg).arguments()
        except (AttributeError, TypeError):
            from PySide6.QtDBus import QDBusInterface
            return QDBusInterface("org.kde.KWin", path, iface, bus).call(method, *args).arguments()

    @Slot()
    def shutdown(self):
        self._closing = True
        self.timer.stop()
        self._stop_nvsmi()
        if self._kwin_loaded:
            try:
                self._kwin("/Scripting", "org.kde.kwin.Scripting", "unloadScript", "delay-taskmanager")
            except Exception:
                pass

    # ---------- sampling ----------
    @Slot()
    def tick(self):
        """Ask for a fresh sweep. It is made by a worker thread and shown by _ingest; while one is running
        the request is dropped (its result is as fresh as a second one would be)."""
        with self._lock:
            if self._busy or self._closing:
                return
            self._busy = True
        try:
            _thread.start_new_thread(self._work, ())
        except RuntimeError:                      # no thread to be had: sample here
            self._work()

    def _work(self):
        res = None
        late = None
        try:
            procs, totals = self.sampler.sweep()
            # 주의(성능): 이걸 바꾸면 느려져요 — 첫 읽기에서는 프로세스 목록을 먼저 보내고, 성능 페이지 자료(하드웨어 정보·센서·GPU)는 그 뒤에 만들어요
            # The very first sample builds the whole 성능 page data (imports hwinfo and sensors, hundreds of
            # sysfs reads, maybe lspci / iw / nvidia-smi) even when another page is shown. The process list
            # used to wait for that; now it is handed over first and the same build follows on this thread
            # (still under _busy, so nothing else samples meanwhile) and arrives through _perf_ready.
            # Expected: the first rows are there 30-150 ms earlier, usually in the first frame. Not when the
            # window opens on 성능: that page needs the data together with the first sweep, as before.
            if not self._perf_built and self._page != "performance":
                with self._lock:
                    self._pending = (procs, totals, None)
                if not self._closing:
                    try:
                        self._sampled.emit()
                    except RuntimeError:          # the application object is gone (quitting)
                        pass
                late = self._sample_perf(procs, totals)
            else:
                res = (procs, totals, self._sample_perf(procs, totals))
        except Exception as e:  # pragma: no cover
            print("task manager: sampling failed:", repr(e), file=sys.stderr)
        with self._lock:
            if res is not None:
                self._pending = res
            if late is not None:
                self._late_perf = late
            self._busy = False
            load_db = self.db is None and not self._db_loading
            if load_db:
                self._db_loading = True
        if res is not None and not self._closing:
            try:
                self._sampled.emit()
            except RuntimeError:                  # the application object is gone (quitting)
                pass
        if late is not None and not self._closing:
            try:
                self._perf_ready.emit()
            except RuntimeError:
                pass
        if load_db:
            # .desktop index for the "앱" group (names and icons of the apps that have a window): about a
            # hundred files, read once, here instead of on the GUI thread while the window is being built
            try:
                self.db = DesktopDB()
            except Exception as e:  # pragma: no cover
                print("task manager: desktop index failed:", repr(e), file=sys.stderr)
            self._db_loading = False
            if not self._closing:
                try:
                    self._db_ready.emit()
                except RuntimeError:
                    pass

    @Slot()
    def _ingest(self):
        with self._lock:
            res, self._pending = self._pending, None
        if res is None:
            return
        self._procs, self._totals, perf = res
        self._have = True
        eff = self.sampler.efficiency
        if eff:                       # a pid that ended (and may be given to a new process) is no longer in 효율성 모드
            eff.intersection_update(p["pid"] for p in self._procs)
        self.totalsChanged.emit()
        if perf is not None:
            with self._lock:
                self._late_perf = None        # older than this one (the build that followed the first sweep)
            self._perf = perf
            self.perfChanged.emit()
        self.rebuild()

    @Slot()
    def _ingest_perf(self):
        """The 성능 page data that followed the first sweep (see _work)."""
        with self._lock:
            perf, self._late_perf = self._late_perf, None
        if perf is not None:
            self._perf = perf
            self.perfChanged.emit()

    @Slot()
    def _schedule(self):
        # 주의(성능): 이걸 바꾸면 느려져요 — 창이 안 보이는 동안에는 목록을 다시 만들지 않고 표시만 해 둬요. 다시 보일 때 한 번만 만들어요
        # A window opened or closed somewhere (KWin script) while this window is minimised or on another
        # desktop: every such event used to regroup, sort and format the whole list for a view nobody sees.
        # Now it is only noted, and windowExposed() rebuilds once before the first frame after the window is
        # back. Expected: no work per window event while hidden; the same list on screen.
        if not self._exposed:
            self._stale = True
            return
        self._soon.start()

    @Slot(str)
    def setPage(self, p):
        self._page = p
        self.rebuild()
        if p == "performance" and self._active:
            self.tick()           # the graphs of the page that was just opened: now, not at the next interval

    @Slot(str)
    def setFilter(self, f):
        self._filter = f.strip().lower()
        self.rebuild()

    @Slot(str)
    def sortBy(self, col):
        if self._sort == col:
            self._desc = not self._desc
        else:
            self._sort, self._desc = col, col != "name"
        self.rebuild()

    @Slot(result=str)
    def sortKey(self):
        return self._sort + (" desc" if self._desc else " asc")

    @Slot(str)
    def toggle(self, key):
        if key in self._expanded:
            self._expanded.discard(key)
        else:
            self._expanded.add(key)
        self.rebuild()

    def _app_of(self):
        """pid -> (desktop entry or None, window caption) for processes with a window (plus their children)."""
        roots = {}
        wins = self.windows.windows
        db = self.db
        if not wins or db is None:        # index still being read by the worker: _db_ready rebuilds the list
            return roots
        cache = self._wcache
        for pid, rclass, cap in wins.values():
            if pid <= 0:
                continue
            if rclass in cache:
                e = cache[rclass]
            else:
                e = cache[rclass] = db.for_window(rclass)
            roots.setdefault(pid, (e, rclass, cap))
        return roots

    def _sort_key(self, r):
        if self._sort == "name":
            return r["name"].lower()
        return r["_" + self._sort]

    def rebuild(self):
        if not self._have:
            return                # nothing sampled yet: the first sweep fills the list
        if self._page in ("processes", "details", "apphistory", "users"):
            self._rnext = {}
            getattr(self, "_build_" + self._page)()
            self._rcache = self._rnext       # rows of this refresh, for the next one (others are dropped)

    def _row(self, key, kind, depth, name, icon, procs, count=0, expanded=False, status="", fallback=""):
        """One table row. `status` is shown as given; otherwise 효율성 모드 / 일시 중단됨 when that applies, else
        `fallback`. Rows may be shared with the previous refresh (see below): never change one afterwards."""
        cpu = mem = disk = net = 0.0
        threads = pidsum = 0
        pnet = self.sampler.pnet
        for p in procs:
            cpu += p["cpu"]
            mem += p["mem"]
            disk += p["disk"]
            if pnet:
                net += pnet.get(p["pid"], 0.0)
            threads += p["threads"]
            pidsum += p["pid"]
        if not status and procs:
            eff = self.sampler.efficiency
            if eff and all(p["pid"] in eff or (p["nice"] or 0) >= 19 for p in procs) and \
                    any(p["pid"] in eff for p in procs):
                status = tr("효율성 모드")
            elif procs[0]["status"] == "stopped" and all(p["status"] == "stopped" for p in procs):
                status = tr("일시 중단됨")
        if not status:
            status = fallback
        one = len(procs) == 1
        # 주의(성능): 이걸 바꾸면 느려져요 — 화면에 보이는 값이 그대로면 지난번 줄(dict)을 그대로 다시 써요. 숫자를 글자로 바꾸는 일과 비교를 건너뛰어요
        # Most rows read the same as one refresh ago (an idle process: 0 %, the same memory to 0.1 MB). Such a
        # row is the very same dict as last time: no number is formatted again, and RowModel sees `is` and
        # skips comparing its 22 fields. The signature holds everything the dict is made of, at the
        # resolution it is shown with (sort keys `_cpu` etc. may then lag by less than a shown digit).
        sig = (kind, depth, name, icon, count, expanded, status, int(cpu * 10 + 0.5), int(mem / 52428.8),
               int(disk / 1024), int(net / 1250), threads, len(procs), pidsum,
               procs[0]["user"] if procs else "", procs[0]["cmd"] if one else "")
        hit = self._rcache.get(key)
        if hit is not None and hit[0] == sig:
            self._rnext[key] = hit
            return hit[1]
        r = self._make_row(key, kind, depth, name, icon, procs, count, expanded, status, cpu, mem, disk, net, threads, one)
        self._rnext[key] = (sig, r)
        return r

    def _make_row(self, key, kind, depth, name, icon, procs, count, expanded, status, cpu, mem, disk, net, threads, one):
        return {"key": key, "kind": kind, "depth": depth, "name": name, "icon": icon, "count": count,
                "expanded": expanded, "status": status,
                "cpu": "%.1f%%" % cpu if cpu >= 0.05 else "0%", "mem": fmt_mem(mem), "disk": fmt_rate(disk), "net": fmt_bps(net * 8) if net >= 125 else "0 Mbps",
                "pid": procs[0]["pid"] if one else 0, "user": procs[0]["user"] if procs else "",
                "cmd": procs[0]["cmd"] if one else "", "threads": threads,
                "_cpu": cpu, "_mem": mem, "_disk": disk, "_net": net, "_pids": [p["pid"] for p in procs],
                "hcpu": round(min(1.0, cpu / 30.0), 2), "hmem": round(min(1.0, mem / (1024 ** 3)), 2),
                "hdisk": round(min(1.0, disk / (20 * 1048576)), 2)}

    def _build_processes(self):
        procs = self._procs
        byp = {p["pid"]: p for p in procs}
        roots = self._app_of()
        claimed = set()
        apps = []
        # group by desktop entry (one row per app, all its window processes + descendants)
        groups = {}
        if roots:
            children = {}
            for p in procs:
                children.setdefault(p["ppid"], []).append(p)
            for pid, (e, rclass, cap) in roots.items():
                if pid not in byp:
                    continue
                gid = e["_id"] if e else rclass or str(pid)
                name = e["_name"] if e else (rclass or byp[pid]["name"])
                icon = e.get("Icon", "") if e else ""
                g = groups.setdefault(gid, {"name": name, "icon": icon, "procs": []})
                stack = [byp[pid]]
                while stack:
                    q = stack.pop()
                    if q["pid"] in claimed:
                        continue
                    claimed.add(q["pid"])
                    g["procs"].append(q)
                    stack.extend(children.get(q["pid"], []))
        f = self._filter

        def match(name, ps):
            return not f or f in name.lower() or any(f in str(p["pid"]) or f in p["name"].lower() for p in ps)
        for gid, g in groups.items():
            if not match(g["name"], g["procs"]):
                continue
            key = "app:" + gid
            n = len(g["procs"])
            exp = key in self._expanded
            label = g["name"] + (" (%d)" % n if n > 1 else "")
            r = self._row(key, "group" if n > 1 else "proc", 0, label, g["icon"], g["procs"], n, exp)
            apps.append((r, [self._row("p:%d" % p["pid"], "proc", 1, p["name"], g["icon"], [p]) for p in g["procs"]] if (exp and n > 1) else []))
        # background: group by process name
        bg = {}
        for p in procs:
            if p["pid"] in claimed:
                continue
            bg.setdefault(p["name"], []).append(p)
        bgrows = []
        for name, ps in bg.items():
            if not match(name, ps):
                continue
            key = "bg:" + name
            exp = key in self._expanded
            n = len(ps)
            r = self._row(key, "group" if n > 1 else "proc", 0, name + (" (%d)" % n if n > 1 else ""), "", ps, n, exp)
            bgrows.append((r, [self._row("p:%d" % p["pid"], "proc", 1, p["name"] + "  ·  " + str(p["pid"]), "", [p]) for p in ps] if (exp and n > 1) else []))
        rev = self._desc
        sk = self._sort_key
        apps.sort(key=lambda t: sk(t[0]), reverse=rev)            # (row, its child rows when expanded)
        bgrows.sort(key=lambda t: sk(t[0]), reverse=rev)
        out = []
        if apps:
            out.append({"key": "h:apps", "kind": "header", "depth": 0, "name": tr("앱 (%d)") % len(apps), "count": len(apps),
                        "expanded": "h:apps" not in self._expanded})
            if "h:apps" not in self._expanded:
                for r, kids in apps:
                    out.append(r)
                    out.extend(kids)
        out.append({"key": "h:bg", "kind": "header", "depth": 0, "name": tr("백그라운드 프로세스 (%d)") % len(bgrows),
                    "count": len(bgrows), "expanded": "h:bg" not in self._expanded})
        if "h:bg" not in self._expanded:
            for r, kids in bgrows:
                out.append(r)
                out.extend(kids)
        for r in out:
            if r["kind"] == "header":
                for k in ("icon", "status", "cpu", "mem", "disk", "net", "user", "cmd"):
                    r.setdefault(k, "")
                for k in ("pid", "threads", "count", "hcpu", "hmem", "hdisk"):
                    r.setdefault(k, 0)
        self._last_rows = {r["key"]: r for r in out}
        self.model.update(out)

    def _build_details(self):
        f = self._filter
        rows = []
        for p in self._procs:
            if f and f not in p["name"].lower() and f not in str(p["pid"]):
                continue
            r = self._row("p:%d" % p["pid"], "proc", 0, p["name"], "", [p], fallback={"running": tr("실행 중"), "sleeping": tr("실행 중"), "idle": tr("실행 중"), "disk-sleep": tr("대기 중"),
                                          "stopped": tr("일시 중단됨"), "zombie": tr("좀비")}.get(p["status"], p["status"]))
            rows.append(r)
        rows.sort(key=self._sort_key if self._sort != "name" else (lambda r: r["name"].lower()), reverse=self._desc)
        self._last_rows = {r["key"]: r for r in rows}
        self.model.update(rows)

    def _build_users(self):
        users = {}
        for p in self._procs:
            users.setdefault(p["user"] or "?", []).append(p)
        rows = []
        for u, ps in sorted(users.items()):
            r = self._row("u:" + u, "proc", 0, u, "user", ps, status=tr("%d개 프로세스") % len(ps))
            rows.append(r)
        self._last_rows = {r["key"]: r for r in rows}
        self.model.update(rows)

    def _build_apphistory(self):
        roots = self._app_of()
        rows = []
        byp = {p["pid"]: p for p in self._procs}
        for pid, (e, rclass, cap) in roots.items():
            p = byp.get(pid)
            if not p:
                continue
            name = e["_name"] if e else rclass
            r = self._row("ah:%d" % pid, "proc", 0, name, e.get("Icon", "") if e else "", [p],
                          status="%d:%02d:%02d" % (p["cputime"] // 3600, p["cputime"] % 3600 // 60, p["cputime"] % 60))
            rows.append(r)
        rows.sort(key=lambda r: r["name"].lower())
        self._last_rows = {r["key"]: r for r in rows}
        self.model.update(rows)

    # ---------- actions ----------
    def _pids(self, key):
        r = getattr(self, "_last_rows", {}).get(key)
        return list(r["_pids"]) if r and "_pids" in r else []

    @Slot(str, result=bool)
    def endTask(self, key):
        pids = self._pids(key)
        ok = False
        sent = []
        for pid in pids:
            try:
                st = self._starttime(pid)
                os.kill(pid, signal.SIGTERM)
                os.kill(pid, signal.SIGCONT)        # a stopped process gets the SIGTERM only once it runs
                ok = True
                sent.append((pid, st))
            except OSError:
                pass
        if not ok and pids:
            self.toast.emit(tr("작업을 끝내지 못했어요. 권한이 없는 프로세스예요."))
        QTimer.singleShot(400, self.tick)
        if sent:
            # like Windows' 작업 끝내기: a hung app that ignores SIGTERM is killed after 3 s (same start time =
            # the same process, not a new one that got the pid)
            QTimer.singleShot(3000, lambda: self._kill_left(sent))
        return ok

    @staticmethod
    def _starttime(pid):
        try:
            with open("/proc/%d/stat" % pid, "rb") as f:
                return f.read().rpartition(b")")[2].split()[19]
        except OSError:
            return None

    def _kill_left(self, sent):
        hit = False
        for pid, st in sent:
            if st is not None and self._starttime(pid) == st:
                try:
                    os.kill(pid, signal.SIGKILL)
                    hit = True
                except OSError:
                    pass
        if hit:
            QTimer.singleShot(300, self.tick)

    @Slot(str, result=bool)
    def toggleEfficiency(self, key):
        pids = self._pids(key)
        if not pids:
            return False
        on = not all(p in self.sampler.efficiency for p in pids)
        for pid in pids:
            try:
                if on:
                    os.setpriority(os.PRIO_PROCESS, pid, 19)
                    try:
                        _ioprio_idle(pid)
                    except Exception:
                        pass
                    self.sampler.efficiency.add(pid)
                else:
                    try:
                        os.setpriority(os.PRIO_PROCESS, pid, 0)
                    except PermissionError:
                        pass            # raising priority needs root; the process stays calm
                    self.sampler.efficiency.discard(pid)
            except OSError:
                pass
        self.rebuild()
        return on

    @Slot(str, result=bool)
    def isEfficient(self, key):
        pids = self._pids(key)
        return bool(pids) and all(p in self.sampler.efficiency for p in pids)

    @Slot(str, result=bool)
    def runTask(self, cmd):
        cmd = cmd.strip()
        if not cmd:
            return False
        try:
            subprocess.Popen(shlex.split(cmd), start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            return True
        except (OSError, ValueError):
            try:
                subprocess.Popen(["xdg-open", cmd], start_new_session=True)
                return True
            except OSError:
                return False

    @Slot(str, result=str)
    def rowInfo(self, key):
        r = getattr(self, "_last_rows", {}).get(key)
        if not r:
            return "{}"
        return json.dumps({"pids": r.get("_pids", []), "name": r["name"]})

    # ---------- performance (worker thread; returns the new list for the page, or None when it is not shown) ----------
    def _push(self, k, v):
        # the seconds before the first sample are "unknown" (None), not 0: the graphs start at the right edge
        # instead of drawing a jump from 0 % (memory looked as if it had just gone from nothing to 40 %)
        h = self._hist.setdefault(k, [None] * 60)
        h.append(float(v))
        del h[0:len(h) - 60]
        return list(h)

    def _sample_perf(self, procs, totals):
        s = self.sampler
        m = s.mem
        total = m.get("MemTotal", 0)
        avail = m.get("MemAvailable", m.get("MemFree", 0))
        # 주의(성능): 이걸 바꾸면 느려져요 — 성능 페이지를 보고 있지 않으면 여기서 돌아가요. 아래의 센서·디스크·GPU 읽기는 그 페이지에서만 해요
        if self._page != "performance" and self._perf_built:
            # keep histories warm cheaply (totals only)
            self._push("cpu", totals["cpu"])
            self._push("mem", totals["mem"])
            self._stop_nvsmi()
            return None
        self._perf_built = True
        now = time.monotonic()
        hw = hwinfo
        out = []
        freq = self._cpu_freq()
        nthreads = sum(p["threads"] for p in procs)
        # Time since boot from the kernel's boot clock (suspend included), not wall clock minus /proc/stat btime:
        # btime moves whenever the clock is set (network time after Windows left the hardware clock in local
        # time), so a cached btime gave a negative uptime on a dual-boot PC.
        up = int(time.clock_gettime(time.CLOCK_BOOTTIME))
        cs = hw.cpu_static()
        if self._sens is None:
            self._sens = sensors.Sensors()
            self._fahr = sensors.use_fahrenheit()
        try:
            sn = self._sens.read()
        except Exception as e:  # pragma: no cover - a driver with odd files must not take the page down
            print("task manager: sensors failed:", repr(e), file=sys.stderr)
            sn = {"chips": [], "cpu": {"temp": None, "power": None, "freqs": []}, "gpus": {}, "disks": {}, "batteries": []}
        ctemp, cpow = sn["cpu"]["temp"], sn["cpu"]["power"]
        ckv = [[tr("이용률"), "%d%%" % totals["cpu"]], [tr("속도"), "%.2f GHz" % (freq / 1000.0) if freq else "—"],
               [tr("프로세스"), str(len(procs))], [tr("스레드"), str(nthreads)], [tr("핸들"), str(hw.handles())],
               [tr("작동 시간"), "%d:%02d:%02d:%02d" % (up // 86400, up % 86400 // 3600, up % 3600 // 60, up % 60)],
               [tr("온도"), self._temp(ctemp)] if ctemp is not None else [tr("온도"), tr("이 하드웨어에서는 사용할 수 없습니다"), "note"]]
        if cpow is not None:
            ckv.append([tr("전력"), "%.1f W" % cpow])
        cfan = next((s for c in sn["chips"] for s in c["sensors"] if s["kind"] == "fan"
                     and ("cpu" in s["label"].lower() or "processor" in s["label"].lower())), None)
        if cfan:
            ckv.append([tr("팬"), "%d RPM" % cfan["value"]])
        out.append({"key": "cpu", "title": "CPU", "icon": "cpu", "value": "%d%%" % totals["cpu"],
                    "sub": (("%d%%  %.2f GHz" % (totals["cpu"], freq / 1000.0)) if freq else "%d%%" % totals["cpu"])
                    + ("  (%s)" % self._temp(ctemp) if ctemp is not None else ""),
                    "hist": self._push("cpu", totals["cpu"]), "max": 100, "model": cs["model"] or self._cpu_model(),
                    "kv": ckv, "info": cs["info"], **self._thist("cputemp", ctemp)})
        used = total - avail
        pct = totals["mem"]
        gb = 1073741824
        ms = hw.mem_static(total)
        zo, zc = hw.zram()
        commit, limit = m.get("Committed_AS", 0), m.get("CommitLimit", 0)
        mkv = [[tr("사용 중(압축)"), "%.1f GB (%s)" % (used / gb, hw.size_text(zc) if zc else "0 MB")],
               [tr("사용 가능"), "%.1f GB" % (avail / gb)],
               [tr("커밋됨"), "%.1f/%.1f GB" % (commit / gb, limit / gb)],
               [tr("캐시됨"), "%.1f GB" % ((m.get("Cached", 0) + m.get("SReclaimable", 0)) / gb)],
               [tr("페이징 풀"), hw.size_text(m.get("SReclaimable", 0))],
               [tr("비페이징 풀"), hw.size_text(m.get("SUnreclaim", 0) + m.get("KernelStack", 0) + m.get("PageTables", 0))],
               [tr("스왑"), "%.1f/%.1f GB" % ((m.get("SwapTotal", 0) - m.get("SwapFree", 0)) / gb, m.get("SwapTotal", 0) / gb)]]
        if zo:
            mkv.append([tr("압축 전 크기"), hw.size_text(zo)])
        out.append({"key": "mem", "title": tr("메모리"), "icon": "memory", "value": "%d%%" % pct,
                    "sub": "%.1f/%.1f GB (%d%%)" % (used / gb, total / gb, pct),
                    "hist": self._push("mem", pct), "max": 100,
                    "model": ms["model"] or "%.1f GB" % (total / gb), "kv": mkv, "info": ms["info"]})
        per = s.disks
        pt, prevd = self._prevd or (None, {})
        dt = max(0.2, now - pt) if pt is not None else 1.0
        if now - self._mnt_t > 5.0 or self._mnts is None:
            self._mnts, self._mnt_t = hw.disk_mounts(), now
        for i, (name, d) in enumerate(sorted((k, v) for k, v in per.items() if _is_disk(k))):
            pd = prevd.get(name)
            busy = rd = wr = 0.0
            lat = None
            if pd:
                busy = max(0.0, min(100.0, (d[2] - pd[2]) / (dt * 10.0)))
                rd = max(0.0, (d[0] - pd[0]) / dt)
                wr = max(0.0, (d[1] - pd[1]) / dt)
                nio = d[3] - pd[3]
                if nio > 0:
                    lat = max(0.0, (d[4] - pd[4]) / nio)
            ds = hw.disk_static(name)
            mt = self._mnts.get(name, [[], 0, False, False])
            mounts = [x for x in mt[0] if not x.startswith(("/boot", "/efi"))] or mt[0]
            title = tr("디스크 %d (%s)") % (i, ", ".join(mounts[:2]) if mounts else name)
            dtemp = sn["disks"].get(name)
            dkv = [[tr("활성 시간"), "%d%%" % busy],
                   [tr("평균 응답 시간"), ("%.1fms" % lat) if lat is not None else "0ms"],
                   [tr("읽기 속도"), fmt_rate(rd)], [tr("쓰기 속도"), fmt_rate(wr)]]
            if dtemp is not None:
                dkv.append([tr("온도"), self._temp(dtemp)])
            out.append({"key": "disk:" + name, "title": title, "icon": "drive", "value": "%d%%" % busy,
                        "sub": "%s\n%d%%" % (ds["kind"], busy) + ("  (%s)" % self._temp(dtemp) if dtemp is not None else ""),
                        "hist": self._push("disk:" + name, busy), "max": 100,
                        "model": ds["model"], **self._thist("dtemp:" + name, dtemp),
                        "kv": dkv,
                        "info": [[tr("용량"), hwinfo.size_text(ds["cap"])],
                                 [tr("포맷"), hwinfo.size_text(mt[1]) if mt[1] else "—"],
                                 [tr("시스템 디스크"), tr("예") if mt[2] else tr("아니요")],
                                 [tr("페이지 파일(스왑)"), tr("예") if mt[3] else tr("아니요")],
                                 [tr("종류"), ds["kind"]], [tr("장치"), "/dev/" + name]]})
        self._prevd = (now, per)
        nets, stats = s.nets, s.nic
        pt, prevn = self._prevn or (None, {})
        dt = max(0.2, now - pt) if pt is not None else 1.0
        refresh_addr = now - self._addr_t > 5.0
        if refresh_addr:
            self._addr_t = now
        for name, n in sorted(nets.items()):
            st = stats.get(name)
            if name == "lo" or not st or not st[0] or name.startswith(("veth", "docker", "br-", "virbr", "tun", "tap", "wg")):
                continue
            pn = prevn.get(name)
            tx = rx = 0.0
            if pn:
                tx = max(0.0, (n[0] - pn[0]) * 8 / dt)
                rx = max(0.0, (n[1] - pn[1]) * 8 / dt)
            wifi = name.startswith(("wl", "wlan")) or os.path.isdir("/sys/class/net/%s/wireless" % name)
            kind = "Wi-Fi" if wifi else tr("이더넷")
            kb = (tx + rx) / 1000.0
            if refresh_addr or name not in self._addrs:
                self._addrs[name] = hw.nic_addrs(name) + ((hw.wifi_ssid(name),) if wifi else ("",))
            v4, v6, ssid = self._addrs[name]
            ns = hw.nic_static(name)
            info = [[tr("어댑터 이름"), name], [tr("연결 형식"), kind]]
            if ssid:
                info.append(["SSID", ssid])
            info += [[tr("IPv4 주소"), v4 or "—"], [tr("IPv6 주소"), v6 or "—"], [tr("링크 속도"), ("%d Mbps" % st[1]) if st[1] > 0 else "—"]]
            if ns["driver"]:
                info.append([tr("드라이버"), ns["driver"]])
            if ns["mac"]:
                info.append([tr("MAC 주소"), ns["mac"]])
            out.append({"key": "net:" + name, "title": kind, "icon": "wifi" if wifi else "network",
                        "value": "%.0f Kbps" % kb, "sub": tr("%s\n보냄: %s 받음: %s") % (name, fmt_bps(tx), fmt_bps(rx)),
                        "hist": self._push("net:" + name, kb), "max": 0, "model": ns["model"],
                        "kv": [[tr("보내기"), fmt_bps(tx)], [tr("받기"), fmt_bps(rx)]], "info": info})
        self._prevn = (now, nets)
        glist = hw.gpus()
        if any(g["driver"] == "nvidia" for g in glist):
            hw.nvsmi.start()
        for gi, g in enumerate(glist):
            live = hw.nvsmi.get(g["addr"]) if g["driver"] == "nvidia" else hw.gpu_live_sysfs(g)
            live = dict(live or {})
            sx = sn["gpus"].get(g["addr"], {})          # hwmon + DPM figures (amdgpu, Intel)
            if sx.get("temp") is not None or "temp" not in live:
                live["temp"] = sx.get("temp")
            for k, v in sx.items():
                live.setdefault(k, v)
            busy = live.get("busy")
            vram, gtt, temp = live.get("vram"), live.get("gtt"), live.get("temp")
            kv = [[tr("이용률"), ("%d%%" % busy) if busy is not None else "—"]]
            if vram:
                kv.append([tr("전용 GPU 메모리"), "%.1f/%.1f GB" % (vram[0] / gb, vram[1] / gb)])
            if gtt:
                kv.append([tr("공유 GPU 메모리"), "%.1f/%.1f GB" % (gtt[0] / gb, gtt[1] / gb)])
            if vram or gtt:
                u = (vram[0] if vram else 0) + (gtt[0] if gtt else 0)
                t = (vram[1] if vram else 0) + (gtt[1] if gtt else 0)
                kv.append([tr("GPU 메모리"), "%.1f/%.1f GB" % (u / gb, t / gb)])
            if temp is not None:
                kv.append([tr("온도"), self._temp(temp)])
            if live.get("hotspot") is not None:
                kv.append([tr("핫스폿 온도"), self._temp(live["hotspot"])])
            if live.get("memtemp") is not None:
                kv.append([tr("메모리 온도"), self._temp(live["memtemp"])])
            if live.get("fan") is not None or live.get("fanpct") is not None:
                f = [("%d RPM" % live["fan"]) if live.get("fan") is not None else "",
                     ("%d%%" % live["fanpct"]) if live.get("fanpct") is not None else ""]
                kv.append([tr("팬"), " ".join(x for x in f if x)])
            if live.get("power") is not None:
                kv.append([tr("전력"), "%.1f W" % live["power"]])
            info = [[tr("드라이버"), g["driver"] or "—"], [tr("드라이버 버전"), live.get("version") or g["version"] or "—"]]
            if g["loc"]:
                info.append([tr("실제 위치"), g["loc"]])
            if live.get("sclk"):
                info.append([tr("GPU 클럭"), sensors.fmt_value("freq", live["sclk"])])
            if live.get("mclk"):
                info.append([tr("메모리 클럭"), sensors.fmt_value("freq", live["mclk"])])
            b = busy if busy is not None else 0
            out.append({"key": "gpu:" + g["addr"], "title": "GPU %d" % gi, "icon": "gpu", "value": "%d%%" % b,
                        "sub": "%s\n%s" % (g["name"], ("%d%%" % b) + (" (%s)" % self._temp(temp) if temp is not None else "")),
                        "hist": self._push("gpu:" + g["addr"], b), "max": 100, "model": g["name"], "kv": kv, "info": info,
                        **self._thist("gtemp:" + g["addr"], temp)})
            if g["driver"] == "nvidia" and live:
                nv = [("temp", tr("GPU 온도"), temp), ("power", tr("전력"), live.get("power")),
                      ("pwm", tr("팬"), live.get("fanpct")), ("freq", tr("GPU 클럭"), live.get("sclk")),
                      ("freq", tr("메모리 클럭"), live.get("mclk"))]
                nvs = [{"kind": k, "label": lbl, "value": v, "crit": None, "id": "nv:%s:%s" % (g["addr"], k + lbl)}
                       for k, lbl, v in nv if v is not None]
                if nvs:
                    sn["chips"].append({"name": "nvidia", "title": "nvidia-smi (%s)" % g["addr"], "sensors": nvs})
        for bi, bt in enumerate(sn["batteries"]):
            out.append(self._battery_item(bt, bi if len(sn["batteries"]) > 1 else None))
        out.append(self._sensors_item(sn, ctemp))
        return out

    # ---------- sensors (worker thread) ----------
    def _temp(self, c):
        return sensors.fmt_temp(c, self._fahr)

    def _thist(self, key, c):
        """The temperature line drawn over a graph (°C, 0-100) and its legend; nothing when there is no sensor."""
        if c is None:
            return {}
        return {"thist": self._push(key, c), "tmax": 100, "temp": self._temp(c), "tlevel": sensors.level(c)}

    def _battery_item(self, bt, num=None):
        cap = bt["capacity"]
        st = {"Charging": tr("충전 중"), "Discharging": tr("방전 중"), "Full": tr("완전히 충전됨"),
              "Not charging": tr("충전 안 함")}.get(bt["status"], tr("알 수 없음"))
        kv = [[tr("충전량"), ("%d%%" % cap) if cap is not None else "—"], [tr("상태"), st]]
        if bt["watts"] is not None:
            kv.append([tr("전력"), "%.1f W" % bt["watts"]])
        if bt["left"] is not None:
            kv.append([tr("남은 시간") if bt["status"] == "Discharging" else tr("완충까지"),
                       tr("%d시간 %02d분") % (bt["left"] // 60, bt["left"] % 60)])
        info = []
        if bt["health"] is not None:
            info.append([tr("배터리 수명"), "%d%%" % bt["health"]])
        div = 1e6
        if bt["design"]:
            info.append([tr("설계 용량"), "%.1f %s" % (bt["design"] / div, bt["unit"])])
        if bt["full"]:
            info.append([tr("완전 충전 용량"), "%.1f %s" % (bt["full"] / div, bt["unit"])])
        if bt["tech"]:
            info.append([tr("종류"), bt["tech"]])
        info.append([tr("장치"), bt["name"]])
        return {"key": "bat:" + bt["name"], "title": tr("배터리") + (" %d" % num if num is not None else ""), "icon": "battery",
                "value": ("%d%%" % cap) if cap is not None else "—",
                "sub": "%s\n%s" % (("%d%%" % cap) if cap is not None else "—", st),
                "hist": self._push("bat:" + bt["name"], cap or 0), "max": 100,
                "model": bt["model"] or bt["name"], "kv": kv, "info": info}

    def _sensors_item(self, sn, ctemp):
        """센서: every sensor, grouped by chip, with the lowest and highest value since the window opened."""
        f = self._fahr
        rows = []
        for c in sn["chips"]:
            rows.append({"h": c["title"]})
            for s in c["sensors"]:
                mn, mx = (s["min"], s["max"]) if "min" in s else self._sens.track(s["id"], s["value"])
                lv = sensors.level(s["value"], s.get("crit")) if s["kind"] == "temp" else "normal"
                cur = sensors.fmt_value(s["kind"], s["value"], f)
                if s.get("pwm") is not None:
                    cur += "  (%d%%)" % s["pwm"]
                rows.append({"l": s["label"], "c": cur, "mn": sensors.fmt_value(s["kind"], mn, f),
                             "mx": sensors.fmt_value(s["kind"], mx, f), "lv": lv})
        if sn["cpu"]["power"] is not None:
            mn, mx = self._sens.track("rapl", sn["cpu"]["power"])
            rows += [{"h": "RAPL"}, {"l": tr("CPU 패키지 전력"), "c": "%.1f W" % sn["cpu"]["power"],
                                     "mn": "%.1f W" % mn, "mx": "%.1f W" % mx, "lv": "normal"}]
        if sn["cpu"]["freqs"]:
            rows.append({"h": tr("CPU 클럭")})
            for cpu, mhz in sn["cpu"]["freqs"]:
                mn, mx = self._sens.track("freq:" + cpu, mhz)
                rows.append({"l": cpu.upper(), "c": sensors.fmt_value("freq", mhz), "mn": sensors.fmt_value("freq", mn),
                             "mx": sensors.fmt_value("freq", mx), "lv": "normal"})
        any_hw = any("h" not in r for r in rows)
        temps = [s["value"] for c in sn["chips"] for s in c["sensors"] if s["kind"] == "temp"]
        top = ctemp if ctemp is not None else (max(temps) if temps else None)
        return {"key": "sensors", "title": tr("센서"), "icon": "thermometer",
                "value": self._temp(top) if top is not None else "—",
                "sub": (("CPU " if ctemp is not None else "") + self._temp(top)) if top is not None
                else tr("이 하드웨어에서는 사용할 수 없습니다"),
                "hist": self._push("sensors", top) if top is not None else [None] * 60, "max": 100,
                "model": "", "kv": [], "info": [], "rows": rows if any_hw else [],
                "empty": tr("이 하드웨어에서는 사용할 수 없습니다")}

    @staticmethod
    def _stop_nvsmi():
        """nvidia-smi runs only while the 성능 page is shown in a visible window."""
        m = sys.modules.get("hwinfo")
        if m is not None:
            m.nvsmi.stop()

    def _cpu_model(self):
        if not hasattr(self, "_cpum"):
            self._cpum = ""
            try:
                with open("/proc/cpuinfo") as f:
                    for line in f:
                        if line.startswith("model name"):
                            self._cpum = line.split(":", 1)[1].strip()
                            break
            except OSError:
                pass
        return self._cpum

    def _cpu_freq(self):
        """Current frequency in MHz, averaged over the CPUs (0 when unknown)."""
        paths = getattr(self, "_freq_paths", None)
        if paths is None:
            paths = []
            base = "/sys/devices/system/cpu/cpufreq"
            try:
                paths = [os.path.join(base, d, "scaling_cur_freq") for d in os.listdir(base) if d.startswith("policy")]
            except OSError:
                pass
            self._freq_paths = paths
        vals = []
        for p in paths:
            try:
                vals.append(int(_read(p, 64)) / 1000.0)
            except (OSError, ValueError):
                pass
        if not vals:                              # no cpufreq driver (virtual machines): what /proc/cpuinfo says
            try:
                for line in _readall("/proc/cpuinfo").split(b"\n"):
                    if line.startswith(b"cpu MHz"):
                        vals.append(float(line.split(b":", 1)[1]))
            except (OSError, ValueError, IndexError):
                pass
        return sum(vals) / len(vals) if vals else 0

    # ---------- startup apps ----------
    @Slot(result="QVariant")
    def startupApps(self):
        home_dir = os.path.expanduser("~/.config/autostart")
        entries = {}
        for d in ("/etc/xdg/autostart", home_dir):
            if not os.path.isdir(d):
                continue
            for fn in sorted(os.listdir(d)):
                if not fn.endswith(".desktop"):
                    continue
                e = self._autostart_entry(os.path.join(d, fn))
                if not e:
                    continue
                only = e.get("OnlyShowIn", "")
                if only and "KDE" not in only.split(";"):
                    entries.pop(fn, None)
                    continue
                if "KDE" in e.get("NotShowIn", "").split(";"):
                    entries.pop(fn, None)
                    continue
                prev = entries.get(fn, {})
                merged = dict(prev.get("_e", {}))
                merged.update(e)
                entries[fn] = {"_e": merged, "user": d == home_dir or prev.get("user", False), "system": prev.get("system", d != home_dir)}
        out = []
        in_vm = _in_vm()
        for fn, x in entries.items():
            e = x["_e"]
            if not _will_start(fn, e, in_vm):
                continue
            enabled = e.get("Hidden", "false").lower() != "true" and e.get("X-KDE-autostart-enabled", "true") != "false" \
                and e.get("X-GNOME-Autostart-enabled", "true") != "false"
            out.append({"id": "xdg:" + fn, "name": name_of(e) or fn[:-8], "icon": e.get("Icon", ""),
                        "publisher": e.get("X-DelayOS-Publisher", e.get("X-KDE-Publisher", "")), "enabled": enabled,
                        "impact": "", "kind": tr("자동 시작")})
        # systemd user units enabled by the user (default.target.wants)
        wants = os.path.expanduser("~/.config/systemd/user/default.target.wants")
        # a unit whose switch was just flipped: systemctl (setStartupEnabled) is still on its way, so the symlink in
        # `wants` is not changed yet. What the switch said counts, and every unit is listed once (it showed twice
        # after "사용 안 함", and was missing after "사용" until the page was opened again)
        want = getattr(self, "_unit_want", {})
        seen_u = set()
        if os.path.isdir(wants):
            for u in sorted(os.listdir(wants)):
                if want.get(u) is False or u in seen_u:
                    continue
                seen_u.add(u)
                out.append({"id": "unit:" + u, "name": u.rsplit(".", 1)[0], "icon": "", "publisher": "systemd", "enabled": True,
                            "impact": "", "kind": tr("서비스")})
        for u, on in list(want.items()):
            if on and u not in seen_u:
                seen_u.add(u)
                out.append({"id": "unit:" + u, "name": u.rsplit(".", 1)[0], "icon": "", "publisher": "systemd", "enabled": True,
                            "impact": "", "kind": tr("서비스")})
        disabled = os.path.expanduser("~/.config/delayos-taskmanager-disabled-units")
        try:
            with open(disabled) as f:
                for u in f.read().split():
                    if u in seen_u:
                        continue
                    seen_u.add(u)
                    out.append({"id": "unit:" + u, "name": u.rsplit(".", 1)[0], "icon": "", "publisher": "systemd",
                                "enabled": False, "impact": "", "kind": tr("서비스")})
        except OSError:
            pass
        out.sort(key=lambda r: r["name"].lower())
        # 게시자 이름은 pacman 을 불러야 알 수 있어서 스레드에서 한 번만 찾아요. 페이지(StartupPage.qml)가 2.5초 뒤에 목록을 다시 읽어 채워요
        if not getattr(self, "_pub_started", False):
            self._pub_started = True
            _thread.start_new_thread(self._fill_publishers, (entries,))
        pubs = getattr(self, "_pubs", {})
        # 주의(성능): 이걸 바꾸면 느려져요 — 프로세스 이름 표를 한 번만 만들어요. 항목마다 프로세스 전체를 훑으면 (항목 수 × 프로세스 수)만큼 걸려요
        # memory of the first process with the entry's name (cut at 15 characters, like the kernel's process
        # names): one pass over the processes instead of one per entry (expected: 1-2 ms less per read of
        # the list with 40 entries and 300 processes)
        mem_of = {}
        for p in self._procs:
            mem_of.setdefault(p["name"].lower(), p["mem"])
        for r in out:
            if not r["publisher"] and r["id"] in pubs:
                r["publisher"] = pubs[r["id"]]
            mem = mem_of.get(r["name"].lower()[:15])
            # a level from the memory it uses now, and that memory
            r["impact"] = ("%s (%s)" % (tr("낮음") if mem < 50 << 20 else tr("보통") if mem < 200 << 20 else tr("높음"), fmt_mem(mem))) if mem is not None else ""
        return out

    # 주의(성능): 이걸 바꾸면 느려져요 — 자동 시작 파일은 바뀌었을 때만 다시 읽어요. 이 목록은 페이지를 열 때, 2.5초 뒤, 켜고 끌 때마다 읽혀요
    def _autostart_entry(self, path):
        """parse_desktop(path), kept while the file is the same one (inode, size, mtime in ns). startupApps()
        runs on the GUI thread at every visit of 시작 앱, again 2.5 s later and after every switch; expected:
        2-4 ms less per call with 40 entries. The entry dict is shared: callers must not change it."""
        try:
            st = os.stat(path)
        except OSError:
            return parse_desktop(path)
        sig = (st.st_ino, st.st_size, st.st_mtime_ns)
        cache = self._autostart
        hit = cache.get(path)
        if hit is not None and hit[0] == sig:
            return hit[1]
        e = parse_desktop(path)
        cache[path] = (sig, e)
        return e

    def _fill_publishers(self, entries):
        pubs = {}
        for fn in entries:
            for d in ("/etc/xdg/autostart",):
                path = os.path.join(d, fn)
                if not os.path.exists(path):
                    continue
                try:
                    pkg = subprocess.run(["pacman", "-Qqo", path], capture_output=True, text=True, timeout=3).stdout.strip()
                    if pkg:
                        info = subprocess.run(["pacman", "-Qi", pkg], capture_output=True, text=True, timeout=3).stdout
                        url = ""
                        for line in info.splitlines():
                            if line.startswith("URL"):
                                url = line.split(":", 1)[1].strip()
                        pubs["xdg:" + fn] = _publisher_from(pkg, url)
                except (OSError, subprocess.SubprocessError):
                    pass
        self._pubs = pubs

    @Slot(str, bool, result=bool)
    def setStartupEnabled(self, sid, on):
        if sid.startswith("xdg:"):
            fn = sid[4:]
            d = os.path.expanduser("~/.config/autostart")
            os.makedirs(d, exist_ok=True)
            path = os.path.join(d, fn)
            src = path if os.path.exists(path) else os.path.join("/etc/xdg/autostart", fn)
            lines = []
            try:
                with open(src, encoding="utf-8", errors="replace") as f:
                    lines = f.read().splitlines()
            except OSError:
                return False
            out, done, in_main = [], False, False
            for line in lines:
                if line.startswith("["):
                    if in_main and not done:
                        out.append("Hidden=" + ("false" if on else "true"))
                        done = True
                    in_main = line.strip() == "[Desktop Entry]"
                if in_main and line.startswith(("Hidden=", "X-KDE-autostart-enabled=", "X-GNOME-Autostart-enabled=")):
                    if not done:
                        out.append("Hidden=" + ("false" if on else "true"))
                        done = True
                    continue
                out.append(line)
            if not done:
                out.append("Hidden=" + ("false" if on else "true"))
            try:
                with open(path, "w", encoding="utf-8") as f:
                    f.write("\n".join(out) + "\n")
            except OSError:
                return False
            return True
        if sid.startswith("unit:"):
            unit = sid[5:]
            lst = os.path.expanduser("~/.config/delayos-taskmanager-disabled-units")
            try:
                cur = set(open(lst).read().split()) if os.path.exists(lst) else set()
                (cur.discard if on else cur.add)(unit)
                with open(lst, "w") as f:
                    f.write("\n".join(sorted(cur)))
            except OSError:
                pass
            # systemctl takes 50 to 100 ms: run it beside the window instead of holding the click (the list
            # above, which the page shows, is already up to date)
            if not hasattr(self, "_unit_want"):
                self._unit_want = {}
            self._unit_want[unit] = bool(on)          # startupApps() lists it as switched until systemctl is done

            def work():
                try:
                    r = subprocess.run(["systemctl", "--user", "enable" if on else "disable", unit], capture_output=True)
                finally:
                    self._unit_want.pop(unit, None)
                if r.returncode != 0 and not self._closing:
                    try:
                        self.toast.emit(tr("시작 앱 설정을 바꾸지 못했어요."))
                    except RuntimeError:
                        pass
            _thread.start_new_thread(work, ())
            return True
        return False

    # ---------- services ----------
    @Slot(result="QVariant")
    def services(self):
        """The list read last by loadServices() (empty until the first answer)."""
        return self._services

    @Slot()
    def loadServices(self):
        """Read the unit list in the background (systemctl takes 30 to 200 ms; the page used to wait for it
        on the GUI thread, with the click on "서비스" frozen meanwhile). `servicesChanged` when it is there."""
        def work():
            rows = self._list_services()
            if rows is not None:
                self._services = rows
            if not self._closing:
                try:
                    self._svc_done.emit()
                except RuntimeError:
                    pass
        try:
            _thread.start_new_thread(work, ())
        except RuntimeError:
            work()

    def _list_services(self):
        try:
            out = subprocess.run(["systemctl", "list-units", "--type=service", "--all", "--no-pager", "--plain", "--no-legend"],
                                 capture_output=True, text=True, timeout=5).stdout
        except (OSError, subprocess.SubprocessError):
            return None
        rows = []
        for line in out.splitlines():
            parts = line.split(None, 4)
            if len(parts) < 4:
                continue
            unit, load, active, sub = parts[:4]
            desc = parts[4] if len(parts) > 4 else ""
            state = {"running": tr("실행 중"), "exited": tr("종료됨"), "dead": tr("중지됨"), "failed": tr("실패"), "auto-restart": tr("다시 시작 중")}.get(sub, sub)
            rows.append({"name": unit.rsplit(".", 1)[0], "unit": unit, "desc": desc, "state": state, "running": sub == "running"})
        return rows

    @Slot(str, str)
    def serviceAction(self, unit, action):
        # the arguments go to a root systemctl: only these actions, and a unit name (never an option)
        if action not in ("start", "stop", "restart") or not unit.endswith(".service") or unit.startswith("-") or "/" in unit:
            return
        # through delay-sys-helper: its polkit action has a Korean message (pkexec systemctl showed an English one)
        subprocess.Popen(["pkexec", "/usr/lib/delayos/delay-sys-helper", "service-ctl", action, unit], start_new_session=True)


def _publisher_from(pkg, url):
    known = {"kde.org": "KDE", "gnome.org": "GNOME", "freedesktop.org": "freedesktop.org", "mozilla.org": "Mozilla",
             "delayos": "DelayOS"}
    for k, v in known.items():
        if k in url:
            return v
    return pkg


def main():
    backend = Backend()
    return run("org.delayos.TaskManager", os.path.join(HERE, "qml", "Main.qml"),
               context={"backend": backend}, single_instance=True, name="작업 관리자", light_theme=True)


if __name__ == "__main__":
    sys.exit(main())
