# 하는 일: 파일 탐색기의 본체예요. 폴더 읽기, 선택, 미리보기 그림, 복사·이동·휴지통·실행 취소를 맡아요.
# 부르는 곳: /usr/bin/delay-files 가 import main 으로 불러요 (앱 메뉴의 org.delayos.Files.desktop → delay-files).
#            화면은 이 파일의 main() 이 qml/Main.qml 을 띄워서 만들어요.
"""파일 탐색기 (DelayOS Files) — PySide6 backend: directory model, selection, thumbnails, file operations, trash, undo."""
import datetime
import json
import os
import pwd
import re
import sys
import threading
import time

sys.path.insert(0, "/usr/share/delayos/apps/common")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from delayapp import run, lazy, STARTUP_GATE  # noqa: E402
from i18n import tr  # noqa: E402

# 주의(성능): 이걸 바꾸면 느려져요 — 아래 모듈을 맨 위에서 바로 import 하면 창이 뜨기 전에 전부 읽느라 시작이 늦어져요
# Not needed to show a folder, so imported at their first use instead of before the window is up:
# fileops and transfer pull in shutil and zipfile (zlib, bz2, lzma), subprocess pulls in selectors and signal.
fileops = lazy("fileops")
transfer = lazy("transfer")
hashlib = lazy("hashlib")
shlex = lazy("shlex")
subprocess = lazy("subprocess")


class urllib:  # noqa: N801  (stands in for the package: urllib.parse.quote / unquote)
    parse = lazy("urllib.parse")

from PySide6.QtCore import (QObject, Slot, Signal, Property, QAbstractListModel, QModelIndex, Qt, QByteArray,  # noqa: E402
                            QFileSystemWatcher, QTimer, QUrl, QMimeDatabase, QMimeData)
from PySide6.QtGui import QGuiApplication, QImageReader, QDesktopServices  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
HOME = os.path.expanduser("~")
CONF = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config")), "delayos-files.json")
TRASH_URL = "trash:/"
MIMEDB = QMimeDatabase()
IMAGE_EXT = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".webp", ".svg", ".tif", ".tiff", ".ico", ".avif", ".heic", ".jxl"}
TEXT_LIKE = re.compile(r"^(text/|application/(json|xml|x-shellscript|javascript|x-yaml|toml|x-desktop))")
WEEK = [tr("월요일"), tr("화요일"), tr("수요일"), tr("목요일"), tr("금요일"), tr("토요일"), tr("일요일")]


def xdg_dirs():
    d = {"DESKTOP": "Desktop", "DOCUMENTS": "Documents", "DOWNLOAD": "Downloads", "PICTURES": "Pictures",
         "MUSIC": "Music", "VIDEOS": "Videos"}
    out = {}
    cfg = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.join(HOME, ".config")), "user-dirs.dirs")
    vals = {}
    try:
        with open(cfg, encoding="utf-8") as f:
            for line in f:
                m = re.match(r'XDG_(\w+)_DIR="(.*)"', line.strip())
                if m:
                    vals[m.group(1)] = m.group(2).replace("$HOME", HOME)
    except OSError:
        pass
    for k, default in d.items():
        out[k] = vals.get(k, os.path.join(HOME, default))
    return out


XDG = xdg_dirs()
# Shown names of the special folders in the UI language, whatever the folders are called on disk (사진 or
# Pictures): one "|"-joined text, so that 사진 (the folder "Pictures") stays apart from other 사진 texts.
_SN = tr("내 파일|바탕화면|문서|다운로드|사진|음악|비디오").split("|")
if len(_SN) != 7:
    _SN = "내 파일|바탕화면|문서|다운로드|사진|음악|비디오".split("|")
SPECIAL = {HOME: (_SN[0], "home")}
# A folder the user turned off is written by xdg-user-dirs as "$HOME": it renamed 내 파일 after itself (and
# took its place in the list). The first name of a path stays; the order is the same as before.
for _p, _v in ((XDG["DESKTOP"], (_SN[1], "monitor")), (XDG["DOCUMENTS"], (_SN[2], "file-text")),
               (XDG["DOWNLOAD"], (_SN[3], "download")), (XDG["PICTURES"], (_SN[4], "image")),
               (XDG["MUSIC"], (_SN[5], "music")), (XDG["VIDEOS"], (_SN[6], "video"))):
    SPECIAL.setdefault(os.path.normpath(_p) if _p.rstrip("/") == HOME else _p, _v)
del _p, _v


def display_name(path):
    if path in SPECIAL:
        return SPECIAL[path][0]
    if path == TRASH_URL:
        return tr("휴지통")
    return os.path.basename(path.rstrip("/")) or "/"


def human_size(n):
    if n < 1000:
        return tr("%d바이트") % n
    for unit in ("KB", "MB", "GB", "TB"):
        n /= 1024.0
        if n < 1000 or unit == "TB":
            return ("%.0f %s" if n >= 100 else "%.1f %s") % (n, unit)
    return ""


def human_time(ts, long=False):
    if not ts:
        return ""
    if long:
        dt = datetime.datetime.fromtimestamp(ts)
        ap = tr("오전") if dt.hour < 12 else tr("오후")
        h = dt.hour % 12 or 12
        return tr("%(y)d년 %(m)d월 %(d)d일 %(wd)s %(ap)s %(h)d:%(min)02d") % {
            "y": dt.year, "m": dt.month, "d": dt.day, "wd": WEEK[dt.weekday()], "ap": ap, "h": h, "min": dt.minute}
    # 주의(성능): 이걸 바꾸면 느려져요 — 파일마다 한 번씩 불려서, 오늘·어제 날짜는 1초에 한 번만 계산해 _DAYS 에 넣어 둬요
    # called once per file of a listing: today and yesterday are worked out once a second, not per file
    now = time.time()
    if now - _DAYS[0] > 1.0:
        n = datetime.datetime.now()
        y = n - datetime.timedelta(days=1)
        _DAYS[:] = [now, (n.year, n.month, n.day), (y.year, y.month, y.day)]
    lt = time.localtime(ts)
    day = (lt.tm_year, lt.tm_mon, lt.tm_mday)
    if day == _DAYS[1]:
        return tr("오늘, %02d:%02d") % (lt.tm_hour, lt.tm_min)
    if day == _DAYS[2]:
        return tr("어제, %02d:%02d") % (lt.tm_hour, lt.tm_min)
    if lt.tm_year == _DAYS[1][0]:
        return tr("%d월 %d일, %02d:%02d") % (lt.tm_mon, lt.tm_mday, lt.tm_hour, lt.tm_min)
    return "%d. %d. %d." % day


_DAYS = [0.0, None, None]
_TEMP_DIRS = tuple(d.rstrip("/") + "/" for d in (os.environ.get("XDG_RUNTIME_DIR") or "/run/user/", "/tmp", "/var/tmp"))


def natural_key(s):
    return [int(t) if t.isdigit() else t.lower() for t in re.split(r"(\d+)", s)]


def _sort_name(item):
    k = item.get("_nk")
    if k is None:
        k = item["_nk"] = natural_key(item["name"])
    return k


# 주의(성능): 이걸 바꾸면 느려져요 — 확장자별로 답을 기억해 둬요. 없애면 큰 폴더에서 파일마다 종류를 다시 찾아요
# Kind and icon of a file come from its name (QMimeDatabase, by extension). In a big folder most names end
# alike, so the answer is kept per ending: everything from the first dot on, which is all that patterns
# like *.jpg or *.tar.gz look at. Names that one of the other patterns matches (README*, makefile, *~, ...)
# and names without a dot are looked up one by one as before.
_MIME_CACHE = {}
_MIME_ODD = None


def _odd_names():
    import fnmatch
    pats = set()
    for mt in MIMEDB.allMimeTypes():
        for g in mt.globPatterns():
            if not (g.startswith("*.") and not any(c in g[2:] for c in "*?[")):
                pats.add(g)
    return re.compile("|".join(fnmatch.translate(g) for g in sorted(pats)) or r"(?!)", re.IGNORECASE)


def mime_info(path, name):
    """(kind, icon) of a file, as kind_of() and icon_of() give them. Only for listings of many files."""
    global _MIME_ODD
    if _MIME_ODD is None:
        _MIME_ODD = _odd_names()
    dot = name.find(".", 1)
    key = name[dot:] if dot > 0 and not _MIME_ODD.match(name) else None
    if key is not None:
        hit = _MIME_CACHE.get(key)
        if hit is not None:
            return hit
    mt = MIMEDB.mimeTypeForFile(path, QMimeDatabase.MatchMode.MatchExtension)
    info = (mt.comment() or mt.name(), mt.iconName() or mt.genericIconName() or "text-x-generic")
    if key is not None:
        if len(_MIME_CACHE) > 4000:
            _MIME_CACHE.clear()
        _MIME_CACHE[key] = info
    return info


class _Scan:
    """One reading of a folder, done in a thread of its own (see Backend.reload)."""
    def __init__(self, path, hidden, opening):
        self.path = path
        self.hidden = hidden
        self.opening = opening
        self.done = threading.Event()
        self.isdir = True
        self.items = []
        self.err = None
        self.took = 0.0
        self.order = None           # (sort key, descending) and the items in that order, when the thread had the time
        self.sorted = None


def kind_of(path, is_dir, mime=None):
    if is_dir:
        return tr("폴더")
    mt = mime or MIMEDB.mimeTypeForFile(path, QMimeDatabase.MatchMode.MatchExtension)
    c = mt.comment()
    return c or mt.name()


def icon_of(path, is_dir, mime=None):
    if is_dir:
        return "folder"
    mt = mime or MIMEDB.mimeTypeForFile(path, QMimeDatabase.MatchMode.MatchExtension)
    return mt.iconName() or mt.genericIconName() or "text-x-generic"


ROLES = ["name", "path", "isDir", "size", "sizeText", "mtime", "mtimeText", "kind", "icon", "isImage", "selected",
         "hidden", "orig", "ext"]


SEL_ROLE = Qt.UserRole + ROLES.index("selected")


class FileModel(QAbstractListModel):
    countChanged = Signal()
    selectionChanged = Signal()

    def __init__(self):
        super().__init__()
        self._items = []
        self._roles = {Qt.UserRole + i: QByteArray(r.encode()) for i, r in enumerate(ROLES)}
        self._anchor = -1
        self._sel = None
        self._stats = None            # (count, bytes, first index) of the selection, computed on demand
        self._band_base = None
        self._band_prev = set()

    def roleNames(self):
        return self._roles

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self._items)

    # 주의(성능): 이걸 바꾸면 느려져요 — 보이는 타일마다, 역할마다 불려요(폴더 하나 열 때 약 1000번). 검사나 계산을 한 줄만 더해도 그만큼 곱해져요
    def data(self, index, role, _key={Qt.UserRole + i: r for i, r in enumerate(ROLES)}.get):
        # Once per visible tile and role at every folder opened, filter key and scroll step: one dict lookup
        # for the role name and row() once (an invalid index has row -1), instead of isValid(), row() twice,
        # len() and an enum subtraction per call (the form RowModel.data of the task manager uses).
        # Expected: about 1 ms less per 100 tiles built.
        r = index.row()
        if r < 0:
            return None
        try:
            return self._items[r].get(_key(role))
        except IndexError:
            return None

    def set_items(self, items):
        self.beginResetModel()
        self._items = items
        self._anchor = -1
        self._sel = None
        self._stats = None
        self._band_base = None
        self._band_prev = set()
        self.endResetModel()
        self.countChanged.emit()
        self.selectionChanged.emit()

    def _get_count(self):
        return len(self._items)
    count = Property(int, _get_count, notify=countChanged)

    def _changed_sel(self, lo=None, hi=None):
        n = len(self._items)
        if n:
            a = 0 if lo is None else max(0, lo)
            b = n - 1 if hi is None else min(n - 1, hi)
            if b >= a:
                self.dataChanged.emit(self.index(a), self.index(b), [SEL_ROLE])
        self._stats = None
        self.selectionChanged.emit()

    # 주의(성능): 이걸 바꾸면 느려져요 — 선택된 줄 번호만 set 으로 따로 들고 있어요. 모든 줄을 훑으면 파일 5만 개 폴더에서 키 한 번에 10 ms 걸려요
    # The rows that are selected, as a set next to the "selected" entry of each item: a click in a folder
    # of 50 000 files then touches the rows that change, not every row (it took 10 ms per key press).
    # None: not known (the items were replaced), built on the next use.
    def _selset(self):
        if self._sel is None:
            self._sel = {k for k, it in enumerate(self._items) if it["selected"]}
        return self._sel

    def _unselect_all(self):
        """Clears the selection; returns the rows that were selected."""
        s = self._selset()
        was = set(s)
        for k in s:
            self._items[k]["selected"] = False
        s.clear()
        return was

    def _sel_stats(self):
        if self._stats is None:
            s = self._selset()
            size = 0
            for k in s:
                it = self._items[k]
                if not it["isDir"]:
                    size += it["size"]
            self._stats = (len(s), size, min(s) if s else -1)
        return self._stats

    # ---- rubber band: only the rows whose state changes are touched (large folders stay smooth) ----
    @Slot(bool)
    def bandBegin(self, additive):
        """additive (Ctrl): the band toggles on top of the selection that was there."""
        self._band_base = [it["selected"] for it in self._items] if additive else None
        self._band_prev = set()
        if not additive:
            self.clearSelection()

    @Slot(int, int, int, int, int)
    def bandSelect(self, cols, r0, r1, c0, c1):
        """Select the cells of rows r0..r1 x columns c0..c1 of a grid with `cols` columns (list: cols=1)."""
        n = len(self._items)
        new = set()
        cols = max(1, cols)
        if r1 >= r0 and c1 >= c0:
            for r in range(max(0, r0), r1 + 1):
                first = r * cols
                if first >= n:
                    break
                for c in range(max(0, c0), min(cols - 1, c1) + 1):
                    if first + c < n:
                        new.add(first + c)
        changed = new ^ self._band_prev
        if not changed:
            return
        base = self._band_base
        s = self._selset()
        for i in changed:
            was = bool(base[i]) if base and i < len(base) else False
            on = (i in new) != was
            self._items[i]["selected"] = on
            if on:
                s.add(i)
            else:
                s.discard(i)
        self._band_prev = new
        if new:
            self._anchor = min(new)
        self._changed_sel(min(changed), max(changed))

    @Slot(int, str)
    def select(self, i, mode):
        """mode: 'single' | 'toggle' | 'range' | 'add'"""
        if i < 0 or i >= len(self._items):
            if mode == "single":
                self.clearSelection()
            return
        s = self._selset()
        touched = {i}
        if mode == "single":
            touched |= self._unselect_all()
            self._items[i]["selected"] = True
            s.add(i)
            self._anchor = i
        elif mode == "toggle":
            on = not self._items[i]["selected"]
            self._items[i]["selected"] = on
            if on:
                s.add(i)
            else:
                s.discard(i)
            self._anchor = i
        elif mode == "add":
            self._items[i]["selected"] = True
            s.add(i)
        elif mode == "range":
            a = self._anchor if self._anchor >= 0 else i
            touched |= self._unselect_all()
            for k in range(min(a, i), max(a, i) + 1):
                self._items[k]["selected"] = True
            s.update(range(min(a, i), max(a, i) + 1))
            touched.add(min(a, i))
            touched.add(max(a, i))
        self._changed_sel(min(touched), max(touched))

    @Slot()
    def selectAll(self):
        for it in self._items:
            it["selected"] = True
        self._sel = set(range(len(self._items)))
        self._changed_sel()

    @Slot()
    def clearSelection(self):
        was = self._unselect_all()
        if was:
            self._changed_sel(min(was), max(was))

    @Slot(str)
    def selectPath(self, path):
        touched = self._unselect_all()
        s = self._selset()
        for k, it in enumerate(self._items):
            if it["path"] == path:
                it["selected"] = True
                s.add(k)
                touched.add(k)
                self._anchor = k
        if touched:
            self._changed_sel(min(touched), max(touched))
        else:
            self._changed_sel(0, -1)

    @Slot(result="QVariantList")
    def selectedPaths(self):
        return [self._items[k]["path"] for k in sorted(self._selset())]

    @Slot(result=int)
    def selectedCount(self):
        return self._sel_stats()[0]

    @Slot(result=int)
    def firstSelected(self):
        return self._sel_stats()[2]

    @Slot(int, result=bool)
    def isSelected(self, i):
        return 0 <= i < len(self._items) and bool(self._items[i]["selected"])

    @Slot(int, result="QVariant")
    def get(self, i):
        if 0 <= i < len(self._items):
            return dict(self._items[i])
        return None

    @Slot(str, result=int)
    def indexOf(self, path):
        for k, it in enumerate(self._items):
            if it["path"] == path:
                return k
        return -1

    def selected_bytes(self):
        return self._sel_stats()[1]


# 주의(성능): 이걸 바꾸면 느려져요 — 휴지통 항목마다 불려요. strptime 은 느려서 흔한 날짜 모양은 손으로 잘라 읽어요
def _trash_date(s):
    """DeletionDate of a .trashinfo ("2026-12-04T13:05:09") as a local time stamp, the same value as
    time.mktime(time.strptime(s, "%Y-%m-%dT%H:%M:%S")). The common case is taken apart by hand: strptime costs
    tens of µs per item (a regex and a lock) and its first call imports _strptime, calendar and locale.
    Anything unusual (and days past the 28th, which strptime checks against the month) goes to strptime."""
    if len(s) == 19 and s[4] == "-" and s[7] == "-" and s[10] == "T" and s[13] == ":" and s[16] == ":":
        try:
            y, mo, d = int(s[0:4]), int(s[5:7]), int(s[8:10])
            h, mi, sec = int(s[11:13]), int(s[14:16]), int(s[17:19])
        except ValueError:
            y = 0
        if y > 0 and 1 <= mo <= 12 and 1 <= d <= 28 and 0 <= h <= 23 and 0 <= mi <= 59 and 0 <= sec <= 59 \
                and s[0:4].isdigit() and s[5:7].isdigit() and s[8:10].isdigit() \
                and s[11:13].isdigit() and s[14:16].isdigit() and s[17:19].isdigit():
            return time.mktime((y, mo, d, h, mi, sec, 0, 0, -1))
    return time.mktime(time.strptime(s, "%Y-%m-%dT%H:%M:%S"))


class Backend(QObject):
    pathChanged = Signal()
    listingChanged = Signal()
    statusChanged = Signal()
    toast = Signal(str, str, str)         # kind ("pill"|"card"), title, body
    error = Signal(str)
    busyChanged = Signal()
    pinnedChanged = Signal()
    undoChanged = Signal()
    opDone = Signal(str)                  # path to select after an op
    sizeReady = Signal(str, str)
    jobChanged = Signal()                 # copy/move progress card
    conflict = Signal("QVariant")         # a name already exists in the target: ask 덮어쓰기 / 건너뛰기 / 둘 다 유지
    _opFinished = Signal()
    _jobTick = Signal()
    _searchFinished = Signal()
    _scanFinished = Signal()
    viewChanged = Signal()                # sort order, hidden files or free space may have changed (viewRev)
    driveListChanged = Signal()           # a drive was plugged in, mounted, unmounted or pulled out
    driveMounted = Signal(str)            # mountDrive finished: where it is mounted ("" = failed, message sent)
    _mainCall = Signal(object)            # run a function on the GUI thread (from a worker thread)

    def __init__(self):
        super().__init__()
        self.model = FileModel()
        self.model.selectionChanged.connect(self.statusChanged)
        self.model.selectionChanged.connect(self._warm_db)
        # 주의(성능): 이걸 바꾸면 느려져요 — 앱 목록(.desktop)을 창이 뜨고 한가할 때 미리 읽어요. 첫 선택 때 읽기 시작하면 바로 이어지는 첫 오른쪽 클릭이 그 읽기를 기다려요
        # The .desktop index for 연결 프로그램 used to start building at the first selection only. A right-click
        # selects and opens the menu in one go, so openWith() then waited for the whole build (expected:
        # 20-80 ms, more from a cold disk), and the build ran exactly while the user clicked. Now it starts
        # 1.5 s after start, about a second after the first frame, when the window is idle; a selection
        # before that still starts it at once (_warm_db starts it only once).
        QTimer.singleShot(1500, self._warm_db)
        self._path = "home:"
        self._filter = ""
        self._showHidden = False
        self._sort = "name"
        self._desc = False
        self._vrev = 0
        self._busy = False
        self._busy_kinds = set()       # "scan", "search", "op": busy shows while any runs; only "op" blocks operations
        self._op_result = None         # (sel, err, msg) of the finished background operation
        self._search_gen = 0
        self._undo = []
        self.watcher = QFileSystemWatcher(self)
        self.watcher.directoryChanged.connect(self._dir_changed)
        self._exposed = True           # False while the window is minimised or on another desktop (lean.py)
        self._stale = False            # the folder changed while not exposed: read it again when shown
        self._reload_soon = QTimer(self)
        self._reload_soon.setSingleShot(True)
        self._reload_soon.setInterval(200)
        self._reload_soon.timeout.connect(self.reload)
        # USB sticks and other drives: the list follows plugging, mounting and ejecting while the window is open.
        # _drv_poll compares /proc/mounts and /dev/disk/by-id (two small reads, no process); only a change
        # reads the drives again (lsblk). Nothing while the window is hidden; windowExposed() looks at once.
        # 주의(성능): 이걸 바꾸면 느려져요 — 2초마다 확인하지 않고, 커널이 "마운트가 바뀌었다 / 디스크가 꽂혔다"고 알려 줄 때만 확인해요
        # It is asked for by the kernel now (_drv_watch), not by a timer: the 2 s timer woke this process
        # for as long as it ran, also while minimised (the poll returned at once then, the wake-up stayed).
        # Expected: 0 wake-ups of an idle 파일 탐색기 (was 0.5 per second); a drive shows up 0.3 s after it
        # is there (was up to 2 s). Where the watch cannot be set up the 2 s timer runs as before.
        self._drv_sig = None
        self._drv_list = []
        self._drv_gen = 0
        self._drv_busy = set()            # devices being mounted / ejected (a second click waits)
        self._mainCall.connect(self._call_main)
        self._drv_timer = QTimer(self)
        self._drv_timer.setInterval(2000)
        self._drv_timer.timeout.connect(self._drv_poll)
        if not self._drv_watch():
            self._drv_timer.start()
        self._drv_poll()
        self._conf = {"pinned": [], "view": "grid", "showHidden": False, "sort": "name", "desc": False, "details": False}
        try:
            with open(CONF, encoding="utf-8") as f:
                self._conf.update(json.load(f))
        except (OSError, ValueError, TypeError):      # (TypeError: the file holds a list or null, not an object)
            pass
        self._showHidden = bool(self._conf.get("showHidden"))
        self._sort = self._conf.get("sort", "name")
        self._desc = bool(self._conf.get("desc"))
        self.opDone.connect(self._after_op)
        self._opFinished.connect(self._finish)
        self._searchFinished.connect(self._search_done)
        self._scanFinished.connect(self._scan_done)
        self._scan = None                 # the folder as it was read last
        self._pending = None              # a reading that is taking long
        self._jobTick.connect(self._job_tick)
        self._card = None
        self._job = None
        self._job_state = {"active": False, "title": "", "detail": "", "fraction": 0.0}
        self._answer = None
        self._answer_ev = threading.Event()
        self._drag = []                   # local paths of the drag in progress (ours or another app's)
        self._drag_internal = False
        self._drag_key = None

    def _save_conf(self):
        try:
            with open(CONF, "w", encoding="utf-8") as f:
                json.dump(self._conf, f, ensure_ascii=False)
        except OSError:
            pass

    # 주의(성능): 이걸 바꾸면 느려져요 — 창이 안 보이는 동안에는 폴더가 바뀌어도 다시 읽지 않고 표시만 해 둬요. 없애면 숨어 있는 동안에도(내려받는 중인 폴더 등) 계속 읽어요
    # The folder watcher fired while the window is minimised or on another desktop: every change used to read
    # the folder again and update a list nobody sees (a download writing into the open folder: several times a
    # second, for as long as it runs). Now it is only noted; windowExposed() reads the folder once, before the
    # first frame after the window is back. Expected: no work while hidden; the same list on screen.
    def _dir_changed(self, _path=None):
        if not self._exposed:
            self._stale = True
            return
        self._reload_soon.start()

    def windowExposed(self, exposed):
        # called by lean.py (through delayapp.run) when the window stops or starts being shown
        self._exposed = exposed
        if exposed:
            self._drv_poll()
        if exposed and self._stale:
            self._stale = False
            self.reload()

    # ---------- properties ----------
    def _get_path(self):
        return self._path
    path = Property(str, _get_path, notify=pathChanged)

    def _get_model(self):
        return self.model
    files = Property(QObject, _get_model, constant=True)

    def _get_busy(self):
        return self._busy
    busy = Property(bool, _get_busy, notify=busyChanged)

    def _get_canUndo(self):
        return bool(self._undo)
    canUndo = Property(bool, _get_canUndo, notify=undoChanged)

    def _get_job(self):
        return self._job_state
    job = Property("QVariant", _get_job, notify=jobChanged)

    # 어려운 부분: sortKey() 같은 슬롯은 QML 이 한 번만 읽어요. QML 쪽에서 viewRev 를 같이 읽게 해서, 값이 바뀌면 다시 읽게 만들어요
    # sortKey() / sortDesc() / showHidden() / drive() are plain slots: QML read them once, and the column
    # chevron, the 정렬/보기 menu checks and the free space stayed as they were at start. The bindings read
    # viewRev with them, which changes whenever one of them may have.
    def _get_vrev(self):
        return self._vrev
    viewRev = Property(int, _get_vrev, notify=viewChanged)

    def _bump_view(self):
        self._vrev += 1
        self.viewChanged.emit()

    @Slot(str, result="QVariant")
    def conf(self, key):
        return self._conf.get(key)

    @Slot(str, "QVariant")
    def setConf(self, key, val):
        self._conf[key] = val
        self._save_conf()

    # ---------- navigation ----------
    @Slot(str)
    def open(self, path):
        if path.startswith("file:"):
            path = QUrl(path).toLocalFile()
        job = None
        if path not in ("home:", TRASH_URL) and not path.startswith("search:"):
            path = os.path.abspath(os.path.expanduser(path))
            # 주의(성능): 이걸 바꾸면 느려져요 — 폴더는 다른 스레드가 읽고 창은 OPEN_WAIT(0.03초)만 기다려요. 여기서 바로 읽으면 느린 폴더에서 창이 멈춰요
            # The folder is read in a thread, and this one waits for it only briefly: a folder on a
            # network drive that does not answer, or one with tens of thousands of files, must not
            # freeze the window. Nearly every folder is done within the wait and nothing changes for it.
            job = self._start_scan(path, True)
            job.waited = True
            if job.done.wait(self.OPEN_WAIT) and not job.isdir:
                self.error.emit(tr("“%s” 폴더를 찾을 수 없어요") % path)
                return
        if not self._path.startswith("search:") and self._path != path:
            self._before = self._path
        self._path = path
        self._filter = ""
        for d in self.watcher.directories():
            self.watcher.removePath(d)
        if path == TRASH_URL:
            if os.path.isdir(fileops.TRASH_FILES):
                self.watcher.addPath(fileops.TRASH_FILES)
        self.pathChanged.emit()
        self.reload(job)

    OPEN_WAIT = 0.03            # s the window waits for a folder it opens
    RELOAD_WAIT = 0.25          # ... and for one it reads again (after a file operation the new entry is selected)

    def _start_scan(self, path, opening=False):
        job = _Scan(path, self._showHidden, opening)
        threading.Thread(target=self._scan_run, args=(job,), daemon=True).start()
        return job

    def _scan_run(self, job):
        items = job.items
        t0 = time.monotonic()
        try:
            job.isdir = os.path.isdir(job.path)
            with os.scandir(job.path) as it:
                entries = [e for e in it if job.hidden or not e.name.startswith(".")]
            fast = len(entries) > 300
            for e in entries:
                try:
                    st = e.stat(follow_symlinks=True)
                    is_dir = e.is_dir(follow_symlinks=True)
                except OSError:
                    try:
                        st = e.stat(follow_symlinks=False)
                    except OSError:
                        continue
                    is_dir = False
                items.append(self._item(e.path, e.name, st, is_dir, fast))
        except PermissionError:
            job.err = tr("이 폴더를 열 수 있는 권한이 없어요")
        except OSError as ex:
            job.err = str(ex)
        finally:
            # 주의(성능): 이걸 바꾸면 느려져요 — 큰 폴더(300개 넘음)는 읽는 스레드에서 미리 정렬해요. 창 스레드에서 정렬하면 그동안 창이 멈춰요
            if len(items) > 300:        # a big folder: put it in order here, not in the window's thread
                try:
                    order = (self._sort, self._desc)
                    job.sorted = self._sorted(items)
                    job.order = order
                except Exception:
                    pass
            job.took = time.monotonic() - t0
            job.done.set()
            self._scanFinished.emit()

    def _scan_done(self):
        job = self._pending
        if job is None or not job.done.is_set():
            return
        self._pending = None
        self._set_busy(False)
        if job.path != self._path:
            return
        if job.opening and not job.isdir:
            self.error.emit(tr("“%s” 폴더를 찾을 수 없어요") % job.path)
            self.open(getattr(self, "_before", "home:"))
            return
        self.reload(job)

    @Slot()
    def reload(self, job=None, rescan=True):
        p = self._path
        same = getattr(self, "_listed", None) == p
        if p == "home:":
            items = []
        elif p == TRASH_URL:
            items = self._list_trash()
        elif p.startswith("search:"):
            return
        else:
            scan = self._scan
            if job is not None or rescan or scan is None or scan.path != p or scan.hidden != self._showHidden:
                if job is None:
                    if self._pending is not None and self._pending.path == p and self._pending.hidden == self._showHidden:
                        return                      # being read right now
                    job = self._start_scan(p)
                # 어려운 부분: 읽기를 얼마나 기다릴지 정해요. open() 이 이미 기다렸거나 지난번에 오래 걸린 폴더는 기다리지 않고, 끝나면 _scan_done() 이 이어받아요
                wait = self.OPEN_WAIT if job.opening else self.RELOAD_WAIT
                if getattr(job, "waited", False):
                    wait = 0            # open() has waited for it already
                if not job.opening and scan is not None and scan.path == p and scan.took > wait / 2:
                    wait = 0            # it took long the last time: do not wait for it at all
                if not job.done.wait(wait):
                    self._pending = job             # _scan_done() comes back here with it
                    if not same:
                        self.model.set_items([])
                        self._listed = None
                        self.listingChanged.emit()
                        self.statusChanged.emit()
                    self._set_busy(True)
                    return
                if self._pending is not None:
                    self._pending = None
                    self._set_busy(False)
                scan = self._scan = job
                if scan.err:
                    self.error.emit(scan.err)
                if p not in self.watcher.directories() and scan.isdir:
                    self.watcher.addPath(p)
            f = self._filter.lower()
            # 주의(성능): 이걸 바꾸면 느려져요 — 큰 폴더는 이미 정렬해 둔 목록에서 걸러요. 거른 다음 다시 정렬하면 검색 칸에 글자를 칠 때마다 정렬해요
            # scan.sorted is in the order shown (folders first, each part sorted, made by the reading thread
            # for folders of more than 300 entries). Picking the matching entries out of it gives the same
            # list as sorting the matches again (the sort is stable), without sorting at every key typed in
            # the filter box (expected: 0.5-1.5 ms less per key in a folder of 2,000 files).
            if scan.order == (self._sort, self._desc):
                items = [i for i in scan.sorted if f in i["name"].lower()] if f else list(scan.sorted)
            else:
                items = self._sorted([i for i in scan.items if f in i["name"].lower()] if f else scan.items)
        keep = set(self.model.selectedPaths()) if same else set()
        for it in items:
            it["selected"] = it["path"] in keep
        old = self.model._items
        if same and [i["path"] for i in old] == [i["path"] for i in items]:
            # 주의(성능): 이걸 바꾸면 느려져요 — 항목이 그대로면 목록을 새로 만들지 않고 값만 바꿔요. set_items 로 바꾸면 타일을 전부 다시 만들고 스크롤 위치도 잃어요
            # same entries: update in place (keeps scroll position and selection)
            self.model._items = items
            self.model._sel = None
            self.model._stats = None
            if items:
                self.model.dataChanged.emit(self.model.index(0), self.model.index(len(items) - 1))
            self.model.selectionChanged.emit()
        else:
            self.model.set_items(items)
        self._listed = p
        self.listingChanged.emit()
        self.statusChanged.emit()

    def _item(self, full, name, st, is_dir, fast=False):
        ext = os.path.splitext(name)[1].lower()
        if is_dir:
            kind, icon = tr("폴더"), "folder"
        elif fast:
            kind, icon = mime_info(full, name)
        else:
            mime = MIMEDB.mimeTypeForFile(full, QMimeDatabase.MatchMode.MatchExtension)
            kind, icon = kind_of(full, False, mime), icon_of(full, False, mime)
        return {"name": name, "path": full, "isDir": is_dir, "size": 0 if is_dir else st.st_size,
                "sizeText": "" if is_dir else human_size(st.st_size), "mtime": st.st_mtime,
                "mtimeText": human_time(st.st_mtime), "kind": kind, "icon": icon,
                "isImage": ext in IMAGE_EXT, "selected": False, "hidden": name.startswith("."), "orig": "", "ext": ext}

    def _sorted(self, items):
        key = {"name": _sort_name, "date": lambda x: x["mtime"], "size": lambda x: x["size"],
               "type": lambda x: (x["kind"], _sort_name(x))}[self._sort]
        dirs = sorted([i for i in items if i["isDir"]], key=key, reverse=self._desc)
        files = sorted([i for i in items if not i["isDir"]], key=key, reverse=self._desc)
        return dirs + files

    def _list_trash(self):
        out = []
        f = self._filter.lower()
        for t in fileops.trash_items():
            name = os.path.basename(t["orig"]) or t["tname"]
            if f and f not in name.lower():
                continue
            try:
                st = os.lstat(t["path"])
            except OSError:
                continue
            it = self._item(t["path"], name, st, os.path.isdir(t["path"]))
            it["orig"] = t["orig"]
            try:
                it["mtime"] = _trash_date(t["date"])
                it["mtimeText"] = human_time(it["mtime"])
            except ValueError:
                pass
            out.append(it)
        return self._sorted(out)

    @Slot(str)
    def setFilter(self, text):
        self._filter = text
        if not self._path.startswith(("home:", "search:")):
            self.reload(rescan=False)       # from the entries read last; a change in the folder reads it again anyway

    @Slot(str)
    def search(self, text):
        """Recursive search below the current folder (background thread)."""
        if self._path.startswith("search:"):        # a second search from the results: the same folder, not the home folder
            base = self._path[7:].split("\x1f", 1)[0]
        else:
            base = self._path if not self._path.startswith(("home:", "trash")) else HOME
        text = text.strip().lower()
        if not text:
            return
        self._path = "search:" + base + "\x1f" + text
        self.pathChanged.emit()
        self._set_busy(True, "search")
        self._search_gen += 1
        gen, path = self._search_gen, self._path

        # 어려운 부분: 검색마다 번호(gen)를 매겨요. 새 검색이 시작되면 옛 검색 스레드는 번호가 달라진 걸 보고 스스로 그만둬요
        def work():
            res = []
            for dp, dns, fns in os.walk(base):
                if gen != self._search_gen:
                    return          # a newer search replaced this one: stop walking the tree for nothing
                dns[:] = [d for d in dns if self._showHidden or not d.startswith(".")]
                for n in dns + fns:
                    if text in n.lower():
                        full = os.path.join(dp, n)
                        try:
                            st = os.stat(full)
                        except OSError:
                            continue
                        res.append((full, n, st, os.path.isdir(full)))
                        if len(res) >= 1500:
                            break
                if len(res) >= 1500:
                    break
            # Only the current search hands in a result. Before, every thread wrote the one _search_res: when
            # an older search ended after the newer one, both notices found the old generation there, the
            # list stayed empty and the "searching" state never ended.
            if gen == self._search_gen:
                self._search_res = (gen, path, res)
                self._searchFinished.emit()
        threading.Thread(target=work, daemon=True).start()

    def _search_done(self):
        gen, path, res = getattr(self, "_search_res", (0, "", []))
        if gen != self._search_gen:
            return                  # a newer search is running; its result clears busy
        self._set_busy(False, "search")
        if path != self._path:
            return                  # the user went to another folder meanwhile
        items = [self._item(*r) for r in res]
        self.model.set_items(self._sorted(items))
        self.listingChanged.emit()

    @Slot(str, bool)
    def setSort(self, key, desc):
        self._sort, self._desc = key, desc
        self._conf["sort"], self._conf["desc"] = key, desc
        self._save_conf()
        self.reload(rescan=False)
        self._bump_view()

    @Slot(result=str)
    def sortKey(self):
        return self._sort

    @Slot(result=bool)
    def sortDesc(self):
        return self._desc

    @Slot(bool)
    def setShowHidden(self, v):
        self._showHidden = v
        self._conf["showHidden"] = v
        self._save_conf()
        self.reload()
        self._bump_view()

    @Slot(result=bool)
    def showHidden(self):
        return self._showHidden

    def _set_busy(self, v, kind="scan"):
        (self._busy_kinds.add if v else self._busy_kinds.discard)(kind)
        v = bool(self._busy_kinds)
        if v == self._busy:
            return
        self._busy = v
        self.busyChanged.emit()

    # ---------- info ----------
    @Slot(str, result=str)
    def displayName(self, path):
        return display_name(path)

    @Slot(str, result="QVariantList")
    def crumbs(self, path):
        """[{name, path}] — "내 파일 › 문서" (paths under home start at 내 파일)."""
        if path == "home:":
            return [{"name": tr("홈"), "path": "home:"}]
        if path == TRASH_URL:
            return [{"name": tr("휴지통"), "path": TRASH_URL}]
        if path.startswith("search:"):
            base, text = path[7:].split("\x1f", 1)
            return self.crumbs(base) + [{"name": tr("“%s” 검색 결과") % text, "path": path}]
        out = []
        p = path
        while True:
            out.append({"name": display_name(p), "path": p})
            if p == HOME or p == "/":
                break
            p = os.path.dirname(p)
        if path != HOME and not path.startswith(HOME.rstrip("/") + "/"):       # (not "/home/ab" for the home "/home/a")
            out[-1]["name"] = tr("이 컴퓨터")
        return list(reversed(out))

    @Slot(result="QVariant")
    def status(self):
        m = self.model
        n = m.rowCount()
        s = m.selectedCount()
        if self._path == "home:":
            return {"left": tr("빠른 액세스에 항목 7개"), "count": 7}
        if s:
            b = m.selected_bytes()
            left = tr("항목 %d개 중 %d개 선택함") % (n, s) + ("  ·  " + human_size(b) if b else "")
        else:
            left = tr("항목 %d개") % n
        return {"left": left, "count": n}

    @Slot(result="QVariant")
    def drive(self):
        try:
            st = os.statvfs(HOME)
            total = st.f_blocks * st.f_frsize
            free = st.f_bavail * st.f_frsize
        except OSError:
            return {"free": "", "total": "", "used": 0}
        used = 1.0 - free / total if total else 0
        return {"free": human_size(free), "total": human_size(total), "used": used,
                "text": tr("%(total)s 중 %(free)s 사용 가능") % {"total": human_size(total), "free": human_size(free)},
                "pct": tr("%d%% 사용됨") % round(used * 100)}

    # ---------- drives: USB sticks, card readers, other disks ----------
    def _drv_watch(self):
        """Ask for _drv_poll when its two inputs change, instead of every 2 s. True when both watches are set:
          - /proc/self/mounts: the kernel reports a changed mount table on the open file as an "exception"
            (POLLPRI), once per change, which is what systemd and udisks wait for too;
          - /dev/disk/by-id (and /dev/disk, for a by-id folder that udev removed and made again): inotify.
        udev adds a disk's links one by one, so the poll runs 0.3 s after the last event."""
        byid = "/dev/disk/by-id"
        fd, notifier = -1, None
        try:
            if not os.path.isdir(byid):
                return False
            from PySide6.QtCore import QSocketNotifier
            fd = os.open("/proc/self/mounts", os.O_RDONLY | getattr(os, "O_CLOEXEC", 0))
            soon = QTimer(self)
            soon.setSingleShot(True)
            soon.setInterval(300)
            soon.timeout.connect(self._drv_poll)
            dirs = QFileSystemWatcher(self)
            dirs.addPath(byid)
            dirs.addPath("/dev/disk")
            if byid not in dirs.directories():
                os.close(fd)
                dirs.deleteLater()
                soon.deleteLater()
                return False

            def changed(*_):
                if byid not in dirs.directories() and os.path.isdir(byid):
                    dirs.addPath(byid)
                if self._exposed:           # hidden: windowExposed() polls when the window is back
                    soon.start()
            notifier = QSocketNotifier(fd, QSocketNotifier.Type.Exception, self)
            notifier.activated.connect(changed)
            dirs.directoryChanged.connect(changed)
            self._drv_events = (fd, notifier, dirs, soon, changed)       # kept alive with the backend
            return True
        except Exception:
            try:
                if notifier is not None:
                    notifier.setEnabled(False)
                if fd >= 0:
                    os.close(fd)
            except Exception:
                pass
            return False

    def _drv_poll(self):
        if not self._exposed:
            return
        try:
            with open("/proc/mounts") as f:
                m = f.read()
        except OSError:
            m = ""
        try:
            ids = tuple(sorted(os.listdir("/dev/disk/by-id")))
        except OSError:
            ids = ()
        if (m, ids) == self._drv_sig:
            return
        self._drv_sig = (m, ids)
        # lsblk runs in a thread (it can hang on a slow device); a newer poll wins over an older one
        self._drv_gen += 1
        gen = self._drv_gen

        def work():
            lst = self._read_drives(m)
            self._post(lambda: self._drv_set(gen, lst))
        threading.Thread(target=work, daemon=True).start()

    def _drv_set(self, gen, lst):
        if gen != self._drv_gen:
            return
        self._drv_list = lst
        self.driveListChanged.emit()

    @Slot(object)
    def _call_main(self, fn):
        fn()

    def _post(self, fn):
        """From a worker thread: run fn on the GUI thread (nothing when the window has closed meanwhile)."""
        try:
            self._mainCall.emit(fn)
        except RuntimeError:     # the backend was deleted (window closed while lsblk / udisksctl ran)
            pass

    def _read_drives(self, mounts):
        """Mounted disks (/run/media, /media, /mnt) and the partitions of USB / removable disks that are not
        mounted yet (plugged in before login, or after 꺼내기 without pulling the stick out).
        Runs in a worker thread (lsblk and statvfs can hang on a slow device)."""
        try:
            r = subprocess.run(["lsblk", "-J", "-b", "-p", "-o", "PATH,LABEL,SIZE,FSTYPE,MOUNTPOINT,RM,HOTPLUG,TRAN,TYPE,PKNAME"],
                               capture_output=True, text=True, timeout=5)
            devs = json.loads(r.stdout or "{}").get("blockdevices", [])
        except (OSError, ValueError, subprocess.SubprocessError):
            devs = []
        flat = []
        def walk(lst):
            for d in lst:
                flat.append(d)
                walk(d.get("children") or [])
        walk(devs)
        byp = {d.get("path"): d for d in flat}

        def removable(d):
            top = byp.get(d.get("pkname")) or d
            return bool(d.get("rm") or d.get("hotplug") or top.get("rm") or top.get("hotplug") or top.get("tran") == "usb")
        out, seen = [], set()
        for line in mounts.splitlines():
            parts = line.split()
            if len(parts) < 2:
                continue
            dev, mnt = parts[0], parts[1].replace("\\040", " ")
            if mnt.startswith(("/run/media/", "/media/", "/mnt/")) and dev.startswith("/dev/"):
                try:
                    st = os.statvfs(mnt)
                except OSError:
                    continue        # one unreadable mount must not drop the others
                total = st.f_blocks * st.f_frsize
                free = st.f_bavail * st.f_frsize
                seen.add(dev)
                d = byp.get(dev) or byp.get(os.path.realpath(dev)) or {}
                # 꺼내기 is offered only for USB / removable disks (an internal disk mounted under /mnt is not
                # pulled out, and powering it off would take its other partitions with it)
                out.append({"name": os.path.basename(mnt), "path": mnt, "device": dev, "mounted": True,
                            "removable": removable(d) if d else False,
                            "used": 1 - free / total if total else 0,
                            "text": tr("%(total)s 중 %(free)s 사용 가능") % {"total": human_size(total), "free": human_size(free)}})
        for d in flat:
            if d.get("type") not in ("part", "disk") or d.get("mountpoint") or d.get("path") in seen:
                continue
            fs = d.get("fstype") or ""
            if not fs or fs in ("swap", "crypto_LUKS", "LVM2_member", "linux_raid_member", "iso9660", "udf"):
                continue
            if not removable(d):
                continue
            out.append({"name": d.get("label") or tr("USB 드라이브"), "path": "", "device": d.get("path"),
                        "mounted": False, "removable": True, "used": 0,
                        "text": "%s  ·  %s" % (human_size(int(d.get("size") or 0)), tr("두 번 눌러 연결"))})
        return out

    @Property("QVariantList", notify=driveListChanged)
    def driveList(self):
        return self._drv_list

    @Slot(result="QVariantList")
    def drives(self):
        return self._drv_list

    @Slot(str, result=bool)
    def canEject(self, path):
        return any(d.get("path") == path and d.get("removable") for d in self._drv_list)

    def _drv_refresh(self):
        self._drv_sig = None
        self._drv_poll()

    @Slot(str)
    def mountDrive(self, dev):
        """Mounts a drive of driveList that is not mounted yet (udisks, as the desktop's automounter does) in a
        thread, then sends driveMounted(where); "" and a message when it could not."""
        if dev in self._drv_busy:
            return
        self._drv_busy.add(dev)

        def work():
            try:
                r = subprocess.run(["udisksctl", "mount", "-b", dev, "--no-user-interaction"],
                                   capture_output=True, text=True, timeout=30)
            except (OSError, subprocess.SubprocessError):
                r = None
            mnt = ""
            if r is not None and r.returncode == 0:
                mt = re.search(r" at (/.+?)\.?$", r.stdout.strip())
                mnt = mt.group(1) if mt else ""
            msg = "" if mnt else tr("드라이브를 연결하지 못했어요") + ((": " + r.stderr.strip().splitlines()[-1]) if r is not None and r.stderr.strip() else "")

            def done():
                self._drv_busy.discard(dev)
                self._drv_refresh()
                if msg:
                    self.error.emit(msg)
                self.driveMounted.emit(mnt)
            self._post(done)
        threading.Thread(target=work, daemon=True).start()

    @Slot(str)
    def ejectDrive(self, path):
        """꺼내기: unmounts the drive mounted at path (or the device path) and, for a USB / removable disk with no
        other partition still mounted, powers it off, so it can be pulled out (like Windows' "하드웨어 안전하게
        제거"). Runs in a thread; the toast tells the result."""
        dev, rem = (path, True) if path.startswith("/dev/") else ("", False)
        if not dev:
            for d in self._drv_list:
                if d.get("path") == path:
                    dev, rem = d.get("device") or "", bool(d.get("removable"))
        if not dev or dev in self._drv_busy:
            return
        self._drv_busy.add(dev)
        if path.startswith("/") and not path.startswith("/dev/"):
            self.watcher.removePaths([p for p in self.watcher.directories() if p == path or p.startswith(path + "/")] or [path])

        def work():
            try:
                r = subprocess.run(["udisksctl", "unmount", "-b", dev, "--no-user-interaction"],
                                   capture_output=True, text=True, timeout=30)
                ok = r.returncode == 0 or "not mounted" in (r.stderr or "").lower()
            except (OSError, subprocess.SubprocessError):
                ok = False
            if ok and rem:
                try:
                    lb = json.loads(subprocess.run(["lsblk", "-J", "-p", "-o", "PATH,PKNAME,MOUNTPOINT,RM,HOTPLUG,TRAN,TYPE"],
                                                   capture_output=True, text=True, timeout=5).stdout or "{}")
                    flat = []
                    def walk(lst):
                        for d in lst:
                            flat.append(d)
                            walk(d.get("children") or [])
                    walk(lb.get("blockdevices", []))
                    me = next((d for d in flat if d.get("path") == dev), {})
                    disk = me.get("pkname") or dev
                    top = next((d for d in flat if d.get("path") == disk), {})
                    usb = bool(top.get("rm") or top.get("hotplug") or top.get("tran") == "usb")
                    # a partition of the same disk still mounted (or the disk itself) keeps the power on
                    busy = any(d.get("mountpoint") for d in flat if d.get("path") == disk or d.get("pkname") == disk)
                    if usb and not busy and top.get("type") == "disk":
                        subprocess.run(["udisksctl", "power-off", "-b", disk, "--no-user-interaction"],
                                       capture_output=True, text=True, timeout=30)
                except (OSError, ValueError, subprocess.SubprocessError):
                    pass

            def done():
                self._drv_busy.discard(dev)
                self._drv_refresh()
                if ok:
                    self.toast.emit("pill", "", tr("이제 안전하게 뺄 수 있어요"))
                else:
                    self.error.emit(tr("사용 중인 파일이 있어 꺼낼 수 없어요. 열린 파일을 닫고 다시 해 보세요"))
            self._post(done)
        threading.Thread(target=work, daemon=True).start()

    @Slot(str, result=bool)
    def isDrive(self, path):
        """'/' (이 컴퓨터) or a mount point of a disk: 속성 shows the drive page (used / free / capacity)."""
        if path == "/":
            return True
        try:
            return os.path.ismount(path) and path.startswith(("/run/media/", "/media/", "/mnt/"))
        except OSError:
            return False

    @Slot(str, result="QVariant")
    def volumeInfo(self, path):
        """Drive properties like Windows' 로컬 디스크 속성: type, file system, used / free / capacity (bytes
        and short form), device and mount point. '/' (이 컴퓨터) is the drive that holds the home folder."""
        target = HOME if path == "/" else path
        best = None
        rootdev = None
        try:
            with open("/proc/self/mountinfo") as f:
                for line in f:
                    a, sep, b = line.partition(" - ")
                    if not sep:
                        continue
                    left, right = a.split(), b.split()
                    mnt = left[4].replace("\\040", " ")
                    if mnt == "/" and len(right) > 1:
                        rootdev = right[1]
                    if (target == mnt or target.startswith(mnt.rstrip("/") + "/")) and (best is None or len(mnt) >= len(best[0])):
                        best = (mnt, right[0], right[1] if len(right) > 1 else "")
        except (OSError, IndexError):
            pass
        mnt, fstype, dev = best or ("/", "", "")
        try:
            st = os.statvfs(mnt)
        except OSError:
            return {}
        if path == "/" and dev and dev == rootdev:
            mnt = "/"            # /home as a Btrfs subvolume of the system drive: it is the drive "/"
        total = st.f_blocks * st.f_frsize
        free = st.f_bavail * st.f_frsize
        used = max(0, total - free)      # used + free = capacity, as Windows shows it (ext4's reserve counts as used)
        label, removable, model = "", False, ""
        if dev.startswith("/dev/"):
            real = os.path.realpath(dev)
            try:
                for n in os.listdir("/dev/disk/by-label"):
                    if os.path.realpath("/dev/disk/by-label/" + n) == real:
                        label = n.encode().decode("unicode_escape").encode("latin-1").decode("utf-8", "replace")
                        break
            except (OSError, UnicodeError):
                pass
            # the whole disk behind the partition (dm / LUKS: its first slave) for 이동식 and the model name
            name = os.path.basename(real)
            for _ in range(4):
                sl = "/sys/class/block/%s/slaves" % name
                try:
                    s = os.listdir(sl)
                except OSError:
                    s = []
                if not s:
                    break
                name = s[0]
            try:
                parent = os.path.basename(os.path.dirname(os.path.realpath("/sys/class/block/" + name)))
                disk = parent if os.path.exists("/sys/block/%s/device" % parent) else name
                with open("/sys/block/%s/removable" % disk) as f:
                    removable = f.read().strip() == "1"
                try:
                    with open("/sys/block/%s/device/model" % disk) as f:
                        model = f.read().strip()
                except OSError:
                    pass
                if not removable:
                    try:     # USB sticks and card readers often say removable=0; the bus tells
                        removable = "/usb" in os.path.realpath("/sys/block/" + disk)
                    except OSError:
                        pass
            except OSError:
                pass
        names = {"ext4": "ext4", "btrfs": "Btrfs", "xfs": "XFS", "ntfs3": "NTFS", "ntfs": "NTFS", "fuseblk": "NTFS",
                 "vfat": "FAT32", "exfat": "exFAT", "f2fs": "F2FS", "iso9660": "ISO 9660", "overlay": tr("overlay (라이브)")}
        loc = tr("%s바이트") % format(used, ",")
        return {"name": label or (tr("로컬 디스크") if path == "/" else os.path.basename(mnt) or tr("로컬 디스크")),
                "kind": tr("이동식 디스크") if removable else tr("로컬 디스크"),
                "fs": names.get(fstype, fstype.upper() if fstype else "—"),
                "used": used, "free": free, "total": total,
                "usedBytes": loc, "freeBytes": tr("%s바이트") % format(free, ","), "totalBytes": tr("%s바이트") % format(total, ","),
                "usedText": human_size(used), "freeText": human_size(free), "totalText": human_size(total),
                "ratio": used / total if total else 0, "device": dev or "—", "mount": mnt, "model": model}

    @Slot(result="QVariantList")
    def quickAccess(self):
        out = []
        for path, (name, glyph) in SPECIAL.items():
            out.append({"name": name, "path": path, "glyph": glyph, "sub": tr("내 폴더") if path == HOME else tr("내 파일"),
                        "exists": os.path.isdir(path)})
        return out

    @Slot(result="QVariantList")
    def places(self):
        return [{"name": n, "path": p, "glyph": g} for p, (n, g) in SPECIAL.items()]

    @Slot(result="QVariantList")
    def recent(self):
        """Recently used files (freedesktop recently-used.xbel), newest first."""
        path = os.path.join(os.environ.get("XDG_DATA_HOME", os.path.join(HOME, ".local/share")), "recently-used.xbel")
        out = []
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                data = f.read()
            for m in re.finditer(r'<bookmark href="([^"]+)"[^>]*modified="([^"]+)"', data):
                u = m.group(1)
                if not u.startswith("file://"):
                    continue
                p = urllib.parse.unquote(u[7:])
                # temporary files (캡처 도구 grabs in $XDG_RUNTIME_DIR, /tmp) are not "recent files" of the user
                if p.startswith(_TEMP_DIRS):
                    continue
                out.append((m.group(2), p))
        except OSError:
            pass
        out.sort(reverse=True)
        # 주의(성능): 이걸 바꾸면 느려져요 — 8개를 찾으면 바로 멈춰요. 홈 화면 첫 장면 전에 불리므로 모든 항목을 확인하면 시작이 늦어져요
        # newest first, and only until 8 are found: it used to test every bookmark of the file (GTK apps keep
        # hundreds) before the home page's first frame. Same result: a regular file, newest first, no repeats.
        seen, res = set(), []
        for _, p in out:
            if p in seen:
                continue
            seen.add(p)
            try:
                st = os.stat(p)
            except OSError:
                continue                # removed since it was listed
            if st.st_mode & 0o170000 != 0o100000:
                continue                # not a regular file (as os.path.isfile)
            res.append(self._item(p, os.path.basename(p), st, False))
            if len(res) >= 8:
                break
        return res

    @Slot(result="QVariant")
    def greeting(self):
        now = datetime.datetime.now()
        try:
            full = pwd.getpwuid(os.getuid()).pw_gecos.split(",")[0].strip()
        except KeyError:
            full = ""
        name = full or os.environ.get("USER", "")
        g = tr("좋은 아침이에요") if now.hour < 12 else (tr("좋은 오후예요") if now.hour < 18 else tr("좋은 저녁이에요"))
        return {"title": tr("%s, %s님") % (g, name) if name else g,
                "date": tr("%(m)d월 %(d)d일 %(wd)s") % {"m": now.month, "d": now.day, "wd": WEEK[now.weekday()]}}

    @Slot(str, result="QVariant")
    def info(self, path):
        try:
            st = os.lstat(path)
        except OSError:
            return {}
        is_dir = os.path.isdir(path)
        d = {"name": (display_name(path) if is_dir else os.path.basename(path)) or path, "path": path, "isDir": is_dir,
             "kind": kind_of(path, is_dir), "icon": icon_of(path, is_dir),
             "modified": human_time(st.st_mtime), "created": human_time(getattr(st, "st_birthtime", 0) or st.st_ctime),
             "opened": human_time(st.st_atime), "where": " › ".join(c["name"] for c in self.crumbs(os.path.dirname(path))),
             "size": human_size(st.st_size), "bytes": st.st_size, "modifiedLong": human_time(st.st_mtime, True),
             "isImage": os.path.splitext(path)[1].lower() in IMAGE_EXT, "isText": False, "preview": ""}
        if os.path.dirname(path) == fileops.TRASH_FILES:
            # only this item's .trashinfo (it re-read the whole trash at every selection inside it)
            t = fileops.trash_item(os.path.basename(path))
            if t is not None:
                d["name"] = os.path.basename(t["orig"])
                d["where"] = tr("휴지통 (원래 위치: %s)") % os.path.dirname(t["orig"])
        if is_dir:
            try:
                n = len([x for x in os.listdir(path) if self._showHidden or not x.startswith(".")])
            except OSError:
                n = 0
            d["contains"] = tr("항목 %d개") % n
        else:
            mt = MIMEDB.mimeTypeForFile(path)
            if TEXT_LIKE.match(mt.name()) or mt.inherits("text/plain"):
                d["isText"] = True
                try:
                    with open(path, encoding="utf-8", errors="replace") as f:
                        d["preview"] = f.read(4000)
                except OSError:
                    pass
        return d

    @Slot(str)
    def computeSize(self, path):
        def work():
            total, n, more = fileops.dir_size(path)
            self.sizeReady.emit(path, tr("%s (파일 %d개%s)") % (human_size(total), n, tr(" 이상") if more else ""))
        threading.Thread(target=work, daemon=True).start()

    # ---------- opening ----------
    @Slot(str)
    def openFile(self, path):
        if os.path.isfile(path) and self._native_opener("--auto", os.path.abspath(path)):
            return
        QDesktopServices.openUrl(QUrl.fromLocalFile(path))

    @staticmethod
    def _native_opener(*args):
        try:
            subprocess.Popen(["/usr/lib/delayos/delay-open-with-native", *args], start_new_session=True)
        except OSError:
            return False
        return True

    # 주의(성능): 이걸 바꾸면 느려져요 — 앱 목록(.desktop) 읽기는 20~80 ms 라서 스레드에서 미리 해 둬요. 창 스레드로 옮기면 첫 오른쪽 클릭이 멈칫해요
    # The .desktop index for 연결 프로그램 (every .desktop file parsed, 20-80 ms cold) was built on the GUI
    # thread at the first right-click. It is now built by a thread when something is first selected (a
    # right-click selects first), and the menu waits for that thread only if it is still running.
    def _warm_db(self):
        if hasattr(self, "_db") or getattr(self, "_db_thread", None) is not None:
            return
        try:
            self.model.selectionChanged.disconnect(self._warm_db)
        except (RuntimeError, TypeError):
            pass
        self._db_thread = threading.Thread(target=self._build_db, daemon=True)
        self._db_thread.start()

    def _build_db(self):
        from desktopdb import DesktopDB
        db = DesktopDB()
        db.for_mime("")                 # makes its MIME index too
        self._db = db

    @Slot(str, result="QVariantList")
    def openWith(self, path):
        if not hasattr(self, "_db"):
            t = getattr(self, "_db_thread", None)
            if t is not None:
                t.join()
            if not hasattr(self, "_db"):
                self._build_db()
        mt = MIMEDB.mimeTypeForFile(path).name()
        apps = self._db.for_mime(mt)
        if not apps:
            parent = MIMEDB.mimeTypeForName(mt).parentMimeTypes()
            for pm in parent:
                apps += self._db.for_mime(pm)
        seen, out = set(), []
        for e in apps:
            if e["_id"] in seen:
                continue
            seen.add(e["_id"])
            out.append({"id": e["_id"], "name": e["_name"], "icon": e.get("Icon", "")})
        out = out[:12]
        if os.access("/usr/lib/delayos/delay-open-with-native", os.X_OK):
            out.append({"id": "", "name": tr("다른 앱 선택…"), "icon": "folder-open"})
        return out

    @Slot(str, "QVariantList")
    def launchWith(self, desktop_id, paths):
        if not desktop_id and len(paths) == 1:
            self._native_opener(os.path.abspath(paths[0]))
            return
        e = getattr(self, "_db").entries.get(desktop_id) if hasattr(self, "_db") else None
        if not e:
            return
        ex = e.get("Exec", "")
        try:
            args = shlex.split(ex)
        except ValueError:
            args = ex.split()
        out = []
        for a in args:
            if a in ("%f", "%u"):
                out.append(paths[0])
            elif a in ("%F", "%U"):
                out.extend(paths)
            elif a.startswith("%"):
                continue
            else:
                out.append(a)
        if not any(x in ex for x in ("%f", "%F", "%u", "%U")):
            out.extend(paths)
        subprocess.Popen(out, start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    @Slot(str)
    def openTerminal(self, path):
        import shutil
        term = "delay-terminal" if shutil.which("delay-terminal") else "konsole"
        subprocess.Popen([term, "--workdir", path if os.path.isdir(path) else os.path.dirname(path)],
                         start_new_session=True)

    @Slot(str)
    def setWallpaper(self, path):
        try:
            subprocess.Popen(["plasma-apply-wallpaperimage", path], start_new_session=True,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError:
            self.error.emit(tr("배경을 바꾸지 못했어요"))
            return
        # the shell's OSD pill: "배경을 바꿨어요 / Aurora.jpg"
        subprocess.Popen(["qdbus6", "org.kde.plasmashell", "/org/kde/osdService", "org.kde.osdService.showText",
                          "preferences-desktop-wallpaper", tr("배경을 바꿨어요\n") + os.path.basename(path)],
                         start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    # ---------- clipboard ----------
    @Slot("QVariantList", bool)
    def setClipboard(self, paths, cut):
        md = QMimeData()
        md.setUrls([QUrl.fromLocalFile(p) for p in paths])
        md.setText("\n".join(paths))
        md.setData("application/x-kde-cutselection", QByteArray(b"1" if cut else b"0"))
        QGuiApplication.clipboard().setMimeData(md)
        self.toast.emit("pill", "", (tr("항목 %d개를 잘라냈어요") if cut else tr("항목 %d개를 복사했어요")) % len(paths))

    @Slot(str)
    def paste(self, dstdir):
        md = QGuiApplication.clipboard().mimeData()
        if not md or not md.hasUrls():
            return
        paths = [u.toLocalFile() for u in md.urls() if u.isLocalFile()]
        cut = bytes(md.data("application/x-kde-cutselection").data()) == b"1"
        self.transfer(paths, dstdir, not cut)
        if cut:
            QGuiApplication.clipboard().clear()

    @Slot(str, result=str)
    def copyText(self, text):
        QGuiApplication.clipboard().setText(text)
        return text

    # ---------- operations (background thread, undo stack) ----------
    def _run(self, fn, done_msg=None):
        if "op" in self._busy_kinds:
            self.error.emit(tr("다른 작업이 진행 중이에요"))
            return
        self._set_busy(True, "op")

        def work():
            sel = ""
            err = None
            try:
                sel = fn() or ""
            except OSError as e:
                err = e.strerror or str(e)
            except Exception as e:  # pragma: no cover
                err = str(e)
            self._op_result = (sel, err, done_msg)
            self._opFinished.emit()
        threading.Thread(target=work, daemon=True).start()

    def _finish(self):
        sel, err, msg = self._op_result
        self._op_result = None
        self._set_busy(False, "op")
        if self._job is not None:
            self._job = None
            if self._job_state.get("active"):
                self._job_state = {"active": False, "title": "", "detail": "", "fraction": 0.0}
                self.jobChanged.emit()
        if err:
            self.error.emit(err)
        elif self._card:
            self.toast.emit("card", *self._card)
        elif msg:
            self.toast.emit("pill", "", msg)
        self._card = None
        self.reload()
        self.undoChanged.emit()
        self._bump_view()            # free space after a copy / move / delete
        if sel:
            self.opDone.emit(sel)

    def _after_op(self, sel):
        self.model.selectPath(sel)

    # ---------- drag and drop ----------
    @staticmethod
    def _local(u):
        if isinstance(u, QUrl):
            return u.toLocalFile() if u.isLocalFile() else ""
        u = str(u)
        if u.startswith("file:"):
            return QUrl(u).toLocalFile()
        return u if u.startswith("/") else ""

    @Slot("QVariantList", result=str)
    def beginDrag(self, paths):
        """Our own drag starts: remember the paths, return the text/uri-list payload."""
        self._drag = [p for p in paths if p]
        self._drag_internal = True
        return "\r\n".join(QUrl.fromLocalFile(p).toString(QUrl.ComponentFormattingOption.FullyEncoded)
                           for p in self._drag) + "\r\n"

    @Slot()
    def endDrag(self):
        self._drag = []
        self._drag_internal = False
        self._drag_key = None

    @Slot("QVariantList")
    def setDragUrls(self, urls):
        """A drag from another application entered the window."""
        if self._drag_internal:
            return
        key = (len(urls), str(urls[0]) if urls else "")
        if key != self._drag_key:
            self._drag_key = key
            self._drag = [p for p in (self._local(u) for u in urls) if p]

    def _drop_mode(self, paths, target, proposed, supported):
        if not paths:
            return "none"
        if target == TRASH_URL:
            return "none" if any(p.startswith(fileops.TRASH_FILES) for p in paths[:50]) else "trash"
        if not target or target.startswith(("home:", "search:", "trash")):
            return "none"
        target = os.path.abspath(target)
        if not os.path.isdir(target):
            return "none"
        if not os.access(target, os.W_OK | os.X_OK):
            return "denied"
        for p in paths[:500]:
            if transfer.is_real_dir(p) and transfer.inside(target, p):
                return "none"                       # onto itself or into its own subtree
        mods = QGuiApplication.queryKeyboardModifiers()
        ctrl = bool(mods & Qt.KeyboardModifier.ControlModifier)
        shift = bool(mods & Qt.KeyboardModifier.ShiftModifier)
        can_move = supported == 0 or bool(supported & 2)
        can_copy = supported == 0 or bool(supported & 1)
        if ctrl and not shift and can_copy:
            mode = "copy"
        elif shift and not ctrl and can_move:
            mode = "move"
        elif not can_move:
            mode = "copy"
        elif not can_copy:
            mode = "move"
        else:                                       # like Explorer: same drive = move, another drive = copy
            mode = "move" if transfer.same_device(paths[0], target) else "copy"
        if mode == "move" and all(os.path.dirname(p.rstrip("/")) == target for p in paths[:500]):
            return "same"                           # already there
        return mode

    @Slot(str, int, int, result=str)
    def dropMode(self, target, proposed, supported):
        """What a drop on `target` would do now: move | copy | trash | same | denied | none."""
        return self._drop_mode(self._drag, target, proposed, supported)

    @Slot(str, int, int, result=str)
    def drop(self, target, proposed, supported):
        paths = list(self._drag)
        mode = self._drop_mode(paths, target, proposed, supported)
        if mode == "trash":
            self.trash(paths)
        elif mode in ("move", "copy"):
            self.transfer(paths, target, mode == "copy")
        elif mode == "denied":
            self.error.emit(tr("“%s”에 쓸 수 있는 권한이 없어요") % display_name(target))
        return mode

    # ---------- copy / move with progress, conflicts and undo ----------
    def _job_tick(self):
        j = self._job
        if not j:
            return
        if time.monotonic() - j.started < 0.45:      # quick jobs never flash a progress card
            return
        title = tr("항목 %d개 복사 중") if j.copy else tr("항목 %d개 이동 중")
        if j.by_bytes:
            frac = (j.pos / j.total) if (j.exact and j.total > 0) else -1.0
            amount = "%s / %s" % (human_size(j.pos), human_size(j.total)) if j.exact else human_size(j.pos)
        else:
            frac = j.pos / j.total if j.total else -1.0
            amount = "%d / %d" % (j.pos, j.total)
        self._job_state = {"active": True, "title": title % j.count,
                           "detail": ("“%s”  ·  %s" % (j.current, amount)) if j.current else amount,
                           "fraction": min(1.0, frac), "to": display_name(j.dstdir)}
        self.jobChanged.emit()

    # 어려운 부분: 복사 스레드가 여기서 멈춰 기다리고, 창의 대화 상자가 resolveConflict() 로 답을 넣어 주면 다시 움직여요
    def _ask_conflict(self, info):                   # worker thread; blocks until the dialog answers
        def side(st):
            size, mtime, is_dir = st
            return (tr("폴더") if is_dir else human_size(size)) + "  ·  " + human_time(mtime)
        self._answer = None
        self._answer_ev.clear()
        self.conflict.emit({"name": info["name"], "where": display_name(info["dir"]), "isDir": info["isDir"],
                            "srcText": side(info["srcStat"]), "dstText": side(info["dstStat"]),
                            "more": info["more"], "copy": self._job.copy if self._job else True})
        while not self._answer_ev.wait(0.2):
            if self._job is None or self._job.cancel.is_set():
                return ("cancel", False)
        return self._answer or ("cancel", False)

    @Slot(str, bool)
    def resolveConflict(self, choice, to_all):
        self._answer = (choice, bool(to_all))
        self._answer_ev.set()

    @Slot()
    def cancelJob(self):
        if self._job:
            self._job.cancel.set()
        self._answer = ("cancel", False)
        self._answer_ev.set()

    @Slot("QVariantList", str, bool)
    def transfer(self, paths, dstdir, copy):
        paths = [p for p in paths if p]
        if not paths or dstdir.startswith(("home:", "trash", "search:")):
            return
        if "op" in self._busy_kinds:
            self.error.emit(tr("다른 작업이 진행 중이에요"))
            return
        job = transfer.Job(paths, dstdir, copy, self._ask_conflict, lambda _j: self._jobTick.emit())
        self._job = job
        self._set_busy(True, "op")

        def work():
            sel, err, cancelled = "", None, False
            try:
                sel = job.run()
            except transfer.Cancelled:
                cancelled = True
            except OSError as e:
                err = e.strerror or str(e)
                if e.filename and e.strerror:
                    err = "“%s”: %s" % (os.path.basename(str(e.filename)), e.strerror)
            except Exception as e:  # pragma: no cover
                err = str(e)
            if job.done:
                self._undo.append(("transfer", job.done))
            n = sum(1 for d in job.done if d[0] in ("copy", "move"))
            msg = None
            if cancelled:
                msg = tr("작업을 취소했어요")
            elif n and not err:
                what = "“%s”" % os.path.basename(paths[0].rstrip("/")) if len(paths) == 1 else tr("항목 %d개") % (len(paths) - job.skipped)
                msg = (tr("%s을(를) “%s”에 복사했어요") if copy else tr("%s을(를) “%s”에 옮겼어요")) % (what, display_name(dstdir))
                if job.skipped:
                    msg += tr(" (%d개 건너뜀)") % job.skipped
            self._op_result = (sel, err, msg)
            self._opFinished.emit()
        threading.Thread(target=work, daemon=True).start()

    @Slot("QVariantList")
    def trash(self, paths):
        paths = [p for p in paths if p and not p.startswith(fileops.TRASH_FILES)]
        if not paths:
            return

        def fn():
            done = []
            try:
                for p in paths:
                    done.append((p, fileops.trash(p)))
            finally:
                if done:                # what did reach the trash can still be undone
                    self._undo.append(("trash", done))
            return ""
        n = len(paths)
        self._run(fn, tr("“%s”을(를) 휴지통으로 옮겼어요") % os.path.basename(paths[0]) if n == 1 else tr("항목 %d개를 휴지통으로 옮겼어요") % n)

    @Slot("QVariantList")
    def deleteForever(self, paths):
        def fn():
            for p in paths:
                fileops.delete_forever(p)
            return ""
        self._run(fn, tr("영구 삭제했어요"))

    @Slot("QVariantList")
    def restore(self, paths):
        def fn():
            for p in paths:
                fileops.restore(os.path.basename(p))
            return ""
        self._run(fn, tr("원래 위치로 되돌렸어요"))

    @Slot()
    def emptyTrash(self):
        self._run(lambda: fileops.empty_trash(), tr("휴지통을 비웠어요"))

    @Slot(str, str, result=str)
    def rename(self, path, newname):
        newname = newname.strip()
        if not newname or "/" in newname or newname == os.path.basename(path):
            return ""
        dst = os.path.join(os.path.dirname(path), newname)
        if os.path.lexists(dst):
            self.error.emit(tr("“%s” 이름이 이미 있어요") % newname)
            return ""
        try:
            os.rename(path, dst)
        except OSError as e:
            self.error.emit(e.strerror or str(e))
            return ""
        self._undo.append(("rename", path, dst))
        self.undoChanged.emit()
        self.reload()
        self.model.selectPath(dst)
        return dst

    @Slot(str, str, result=str)
    def newItem(self, dirpath, kind):
        if dirpath.startswith(("home:", "trash", "search:")):
            return ""
        name = fileops.unique_name(dirpath, tr("새 폴더") if kind == "folder" else tr("새 텍스트 문서.txt"))
        p = os.path.join(dirpath, name)
        try:
            if kind == "folder":
                os.mkdir(p)
            else:
                open(p, "x").close()
        except OSError as e:
            self.error.emit(e.strerror or str(e))
            return ""
        self._undo.append(("new", p))
        self.undoChanged.emit()
        self.reload()
        self.model.selectPath(p)
        return p

    @Slot("QVariantList", str)
    def compress(self, paths, dstdir):
        def fn():
            out = fileops.zip_paths(paths, dstdir)
            self._undo.append(("new", out))
            return out
        self._run(fn, tr("ZIP 파일을 만들었어요"))

    @Slot(str)
    def extract(self, path):
        def fn():
            return fileops.extract_here(path)
        self._run(fn, tr("압축을 풀었어요"))

    @Slot()
    def undo(self):
        if not self._undo or "op" in self._busy_kinds:
            return
        op = self._undo.pop()
        kind = op[0]

        def fn():
            if kind == "trash":
                last = ""
                for orig, tname in reversed(op[1]):
                    last = fileops.restore(tname)
                self._card = (tr("실행 취소함"), tr("“%s”을(를) 휴지통에서 되돌렸어요") % os.path.basename(op[1][0][0])
                                  if len(op[1]) == 1 else tr("항목 %d개를 휴지통에서 되돌렸어요") % len(op[1]))
                return last
            if kind == "rename":
                if os.path.lexists(op[1]):
                    self._undo.append(op)       # keep it: the user can rename the other file and try again
                    raise OSError(17, tr("“%s”(이)라는 이름이 이미 있어요") % os.path.basename(op[1]))
                os.rename(op[2], op[1])
                self._card = (tr("실행 취소함"), tr("이름을 “%s”(으)로 되돌렸어요") % os.path.basename(op[1]))
                return op[1]
            if kind == "new":
                fileops.trash(op[1])
                self._card = (tr("실행 취소함"), tr("“%s”을(를) 휴지통으로 옮겼어요") % os.path.basename(op[1]))
                return ""
            if kind == "transfer":
                import shutil
                n, last = 0, ""
                for d in reversed(op[1]):
                    try:
                        if d[0] == "copy":
                            if os.path.lexists(d[1]):
                                fileops.trash(d[1])
                                n += 1
                        elif d[0] == "move":
                            if os.path.lexists(d[2]) and not os.path.lexists(d[1]):
                                os.makedirs(os.path.dirname(d[1]), exist_ok=True)
                                shutil.move(d[2], d[1])
                                last = d[1]
                                n += 1
                        elif d[0] == "replaced":        # the item that was overwritten comes back from the trash
                            fileops.restore(d[2])
                    except OSError:
                        continue
                self._card = (tr("실행 취소함"), tr("항목 %d개를 되돌렸어요") % n)
                return last
            return ""

        self._card = None
        self._run(fn)


    # ---------- pins ----------
    @Slot(result="QVariantList")
    def pinned(self):
        return [{"name": display_name(p), "path": p} for p in self._conf.get("pinned", []) if os.path.isdir(p)]

    @Slot(str)
    def pin(self, path):
        if path.startswith("file:"):
            path = QUrl(path).toLocalFile()
        if not os.path.isdir(path):
            return
        pins = self._conf.setdefault("pinned", [])
        if path not in pins:
            pins.append(path)
            self._save_conf()
            self.pinnedChanged.emit()
            self.toast.emit("pill", "", tr("“%s”을(를) 사이드바에 고정했어요") % display_name(path))

    @Slot(str)
    def unpin(self, path):
        pins = self._conf.setdefault("pinned", [])
        if path in pins:
            pins.remove(path)
            self._save_conf()
            self.pinnedChanged.emit()

    @Slot(str, result=str)
    def parentOf(self, path):
        if path in ("home:", TRASH_URL) or path.startswith("search:"):
            return ""
        if path == "/":
            return ""
        return os.path.dirname(path.rstrip("/")) or "/"

    @Slot(str, result=str)
    def toUrl(self, path):
        return QUrl.fromLocalFile(path).toString()

    @Slot(str, result=str)
    def localPath(self, url):
        return QUrl(url).toLocalFile() if url.startswith("file:") else url
# ---------- thumbnails (freedesktop cache) ----------
# 어려운 부분: 미리보기 그림을 "이미지 프로바이더" 방식으로 되돌리면 창이 완전히 멈춰요(서로 기다리는 교착). 아래 영어 설명을 꼭 읽으세요
# Made by up to four Python threads of our own and written to the freedesktop cache; QML then loads the PNG as a
# plain file:// URL. (It was a Python image provider: Qt Quick calls a provider in its image thread, the provider
# needs the GIL, and the GUI thread may hold the GIL while a folder listing makes QML load images and wait for that
# thread: a deadlock that froze the window. A minimal PySide test locks up within seconds.) QImageReader and the
# PNG writer run with the GIL released, so the threads really decode side by side.
def _make_thumbs():
    cache = os.path.join(os.environ.get("XDG_CACHE_HOME", os.path.join(HOME, ".cache")), "thumbnails")

    def make(path, big):
        """Path of a valid cached thumbnail (made now if needed), the picture itself if it cannot be cached, ""."""
        flavor, px = ("large", 256) if big else ("normal", 128)
        uri = QUrl.fromLocalFile(path).toString(QUrl.ComponentFormattingOption.FullyEncoded)
        tp = os.path.join(cache, flavor, hashlib.md5(uri.encode()).hexdigest() + ".png")
        try:
            mtime = int(os.stat(path).st_mtime)
        except OSError:
            return ""
        if path.startswith(cache):
            return path
        if os.path.exists(tp):
            r = QImageReader(tp)
            if r.text("Thumb::MTime") in ("", str(mtime)) and r.canRead():
                return tp
        r = QImageReader(path)
        r.setAutoTransform(True)
        s = r.size()
        if s.isValid() and (s.width() > px or s.height() > px):
            s.scale(px, px, Qt.AspectRatioMode.KeepAspectRatio)
            r.setScaledSize(s)
        img = r.read()
        if img.isNull():
            return ""
        try:
            os.makedirs(os.path.join(cache, flavor), exist_ok=True)
            img.setText("Thumb::URI", uri)
            img.setText("Thumb::MTime", str(mtime))
            tmp = tp + ".%d.tmp" % threading.get_ident()
            if img.save(tmp, "PNG"):
                os.replace(tmp, tp)
                return tp
        except OSError:
            pass
        return path                 # no cache to write to: Qt scales the picture itself (sourceSize)

    class Thumbs(QObject):
        """QML: thumbs.url(path, big) -> file URL or "" (being made / none); read thumbs.rev in the binding."""
        revChanged = Signal()
        _made = Signal()

        def __init__(self):
            super().__init__()
            self._rev = 0
            self._ready = {}            # (path, big) -> (url, time checked, local file of the url)
            self._pending = set()
            self._queue = []
            self._cv = threading.Condition()
            self._threads = 0
            self._bump = QTimer(self)
            self._bump.setSingleShot(True)
            self._bump.setInterval(40)
            self._bump.timeout.connect(self._next_rev)
            self._made.connect(self._bump.start)        # queued: emitted in the worker threads

        def _next_rev(self):
            self._rev += 1
            self.revChanged.emit()

        def _get_rev(self):
            return self._rev
        rev = Property(int, _get_rev, notify=revChanged)

        @Slot(str, bool, result=str)
        def url(self, path, big):
            key = (path, big)
            hit = self._ready.get(key)
            # 주의(성능): 이걸 바꾸면 느려져요 — 보이는 그림마다, rev 가 바뀔 때마다 불려요. 여기서는 기억해 둔 답만 돌려주고 무거운 일은 스레드(_work)가 해요
            # (the local file name is kept next to the URL: this runs for every visible picture at every rev)
            if hit is not None and hit[0] and not os.path.exists(hit[2]):
                hit = None              # the cached thumbnail was deleted meanwhile (cache cleaned): make it again
            if hit is not None and time.monotonic() - hit[1] < 10:
                return hit[0]
            with self._cv:              # unknown or checked more than 10 s ago (the picture may have changed)
                if key not in self._pending:
                    self._pending.add(key)
                    self._queue.append(key)
                    if self._threads < min(4, max(2, os.cpu_count() or 2)):
                        self._threads += 1
                        threading.Thread(target=self._work, name="thumbs", daemon=True).start()
                    self._cv.notify()
            return hit[0] if hit is not None else ""

        def _work(self):
            # 주의(성능): 이걸 바꾸면 느려져요 — 첫 화면이 그려진 뒤에 일을 시작해요. 이 기다림을 빼면 시작할 때 CPU 를 뺏어서 창이 늦게 떠요
            STARTUP_GATE.wait(2)
            while True:
                with self._cv:
                    if not self._queue:
                        self._cv.wait(10)
                        if not self._queue:
                            self._threads -= 1          # idle threads leave
                            return
                    key = self._queue.pop()             # newest first: what was just scrolled into view
                old = self._ready.get(key)
                # the file the picture was last shown from (a cache cleaned meanwhile: 설정 › 저장소 › 정리)
                gone = old is not None and bool(old[0]) and not os.path.exists(old[2])
                try:
                    p = make(*key)
                except Exception:
                    p = ""
                u = QUrl.fromLocalFile(p).toString() if p else ""
                if gone and u and u == old[0]:
                    # Made again under the same name: an Image that tried the missing file keeps its error for
                    # the same source, so the new URL differs by a fragment (ignored for a local file)
                    self._gen = getattr(self, "_gen", 0) + 1
                    u += "#%d" % self._gen
                if len(self._ready) >= 20000 and key not in self._ready:
                    # one entry per picture ever shown: bounded, the first one seen goes (asked for again, it is
                    # taken from the thumbnail cache on disk)
                    try:
                        self._ready.pop(next(iter(self._ready)))
                    except (StopIteration, KeyError, RuntimeError):
                        pass
                self._ready[key] = (u, time.monotonic(), p)
                with self._cv:
                    self._pending.discard(key)
                if old is None or old[0] != u:
                    self._made.emit()
    return Thumbs()


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    start = args[0] if args else ""

    def context():
        # created after the QGuiApplication: QFileSystemWatcher needs the event dispatcher
        return {"backend": Backend(), "startPath": start, "homePath": HOME, "trashUrl": TRASH_URL,
                "thumbs": _make_thumbs()}

    return run("org.delayos.Files", os.path.join(HERE, "qml", "Main.qml"),
               context=context,
               widgets=False, name="파일 탐색기",
               light_theme=True)     # no native dialog, own icons: Qt's built-in platform theme (13 ms sooner)


if __name__ == "__main__":
    sys.exit(main())
