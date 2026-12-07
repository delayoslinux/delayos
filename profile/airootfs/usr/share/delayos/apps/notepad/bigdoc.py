# 하는 일: 큰 파일용 편집기의 문서 저장소예요. 글을 줄 단위로 들고 있고 찾기, 바꾸기, 되돌리기, 저장을 해요.
# 부르는 곳: notepad/main.py의 Backend.newDoc (화면은 notepad/qml/LargeEditor.qml).
"""메모장: the document behind the large-file editor (qml/LargeEditor.qml).

Qt Quick's TextEdit lays out the whole document, so a 50 MB file froze the window for seconds and cost
30 to 100 ms per key. Files above Main.qml's `largeFile` are kept here instead and the view only ever asks
for the rows it shows.

Store: a Python list of rows (str) and a parallel bytearray `soft`. A row is one line of the file, or,
for a line longer than MAXROW characters, a piece of it of SEG characters; soft[r] == 1 says "row r+1
continues the same line" (no newline between them). The last row is never soft. A position is (row,
column); the end of a soft row and the start of the next row are the same place, and the second form is
the one that is kept. Columns are Python characters in here and UTF-16 units towards QML (they differ
only for characters outside the BMP; `_astral` says whether the document has any).

Undo keeps, per step, the rows that were replaced (the str objects are shared, nothing is copied), so
"replace all" in a 50 MB file is one step that holds the old list.

Everything that walks the whole document (load, save, find, count, replace all) runs in a thread over a
snapshot of the list and reports back with a signal.

Imported only when the first large file is opened: a small file never pays for this module.
"""
import codecs
import os
import re
import sys
import threading
from bisect import bisect_right

from PySide6.QtCore import QObject, Property, QRectF, Qt, Signal, Slot
from PySide6.QtGui import QGuiApplication
from PySide6.QtQuick import QQuickItem

try:
    from i18n import tr            # apps/common, put on sys.path by main.py
except ImportError:
    def tr(text):
        return text

ENC_ERR = tr("“%s”(으)로는 저장할 수 없는 문자(%s)가 있어요. 아래 인코딩을 UTF-8로 바꾼 뒤 저장하세요.")

SEG = 2048                  # characters per piece of a very long line
MAXROW = 2 * SEG            # a row longer than this is cut into pieces
BLOCK = 8192                # rows searched / written at a time
MAXUNDO = 2000
_ASTRAL = re.compile("[\U00010000-\U0010ffff]")
# a regular expression that can match across a line end is searched in the document as one text
_MULTI = re.compile(r"\\[nsSWDrfv]|\[\^|\(\?[a-zA-Z]*s|\\x0[aAdD]|\\u000[aAdD]|\n")

_registered = False

# 주의(성능): 이걸 바꾸면 느려져요 — 작업 스레드가 GIL을 오래 쥐면 창이 버벅여요. 그래서 스레드 교대 간격을 줄였어요.
# A worker (find, count, save, replace all) holds the GIL while the window's thread waits for it at every
# call into Python; the default 5 ms turn would be that much per call while a thread runs.
sys.setswitchinterval(0.0005)


def register():
    """The input item as a QML type (import DelayNotepad). Called before LargeEditor.qml is loaded."""
    global _registered
    if not _registered:
        from PySide6.QtQml import qmlRegisterType
        qmlRegisterType(LargeInput, "DelayNotepad", 1, 0, "LargeInput")
        _registered = True


# ---------------------------------------------------------------- input item
class LargeInput(QQuickItem):
    """The focus item of the large-file editor: takes the input method's composition (한글 preedit) and
    committed text. Keys are handled in QML (Keys.onPressed on this item)."""
    committed = Signal(str)
    preeditChanged = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self._pre = ""
        self.setFlag(QQuickItem.Flag.ItemAcceptsInputMethod, True)

    def _get_pre(self):
        return self._pre

    preedit = Property(str, _get_pre, notify=preeditChanged)

    def inputMethodEvent(self, e):
        commit = e.commitString()
        pre = e.preeditString()
        if commit:
            if self._pre:
                self._pre = ""
                self.preeditChanged.emit()
            self.committed.emit(commit)
        if pre != self._pre:
            self._pre = pre
            self.preeditChanged.emit()
        e.accept()

    def inputMethodQuery(self, query):
        q = Qt.InputMethodQuery
        if query == q.ImEnabled:
            return True
        if query in (q.ImCursorRectangle, q.ImAnchorRectangle):
            return QRectF(0, 0, 1, self.height())
        if query == q.ImHints:
            return int(Qt.InputMethodHint.ImhMultiLine.value | Qt.InputMethodHint.ImhNoPredictiveText.value)
        if query in (q.ImSurroundingText, q.ImCurrentSelection, q.ImTextBeforeCursor, q.ImTextAfterCursor):
            return ""
        if query in (q.ImCursorPosition, q.ImAnchorPosition, q.ImAbsolutePosition):
            return 0
        return None

    @Slot()
    def updateIm(self):
        """The caret moved: tell the input method where it is."""
        if self.hasActiveFocus():
            QGuiApplication.inputMethod().update(Qt.InputMethodQuery.ImCursorRectangle)

    @Slot()
    def commitPreedit(self):
        """Finish a running composition where it stands (mouse click, focus leaving)."""
        if not self._pre:
            return
        QGuiApplication.inputMethod().commit()
        if self._pre:                       # the input method did not hand it over: take it ourselves
            text, self._pre = self._pre, ""
            self.preeditChanged.emit()
            self.committed.emit(text)
            QGuiApplication.inputMethod().reset()


# ---------------------------------------------------------------- helpers on a (rows, soft) snapshot
def _chunk(line, end_soft, rows, soft):
    """Append a line as one row, or as pieces when it is too long. Returns the index of its first row."""
    first = len(rows)
    if len(line) <= MAXROW:
        rows.append(line)
        soft.append(end_soft)
    else:
        for k in range(0, len(line), SEG):
            rows.append(line[k:k + SEG])
            soft.append(1)
        soft[-1] = end_soft
    return first


def _extend(lines, rows, soft):
    """Append complete lines (each ends with a newline)."""
    if not lines:
        return
    if max(map(len, lines)) <= MAXROW:
        rows.extend(lines)
        soft.extend(bytes(len(lines)))
    else:
        for line in lines:
            _chunk(line, 0, rows, soft)


def _block_end(soft, a, n, size):
    b = min(n, a + size)
    while b < n and soft[b - 1]:
        b += 1
    return b


def _block_text(rows, soft, a, b, nl="\n"):
    """Rows a..b-1 as one text (a block starts and ends at line ends; no newline after the last row)."""
    if soft.find(1, a, b) < 0:
        return nl.join(rows[a:b])
    parts = []
    for r in range(a, b):
        parts.append(rows[r])
        if not soft[r] and r < b - 1:
            parts.append(nl)
    return "".join(parts)


def _cum(rows, soft, a, b):
    """cum[k] = offset in _block_text() just after row a+k and its newline."""
    out = []
    t = 0
    if soft.find(1, a, b) < 0:
        for s in rows[a:b]:
            t += len(s) + 1
            out.append(t)
    else:
        for r in range(a, b):
            t += len(rows[r]) + (0 if soft[r] else 1)
            out.append(t)
    return out


def _pos(cum, a, off):
    k = bisect_right(cum, off)
    return a + k, off - (cum[k - 1] if k else 0)


def _template(rep):
    """A replacement written the JavaScript way ($1, $&, $$) as a Python template."""
    out = []
    i = 0
    n = len(rep)
    while i < n:
        ch = rep[i]
        if ch == "\\":
            out.append("\\\\")
        elif ch == "$" and i + 1 < n:
            nx = rep[i + 1]
            if nx == "$":
                out.append("$")
                i += 1
            elif nx == "&":
                out.append("\\g<0>")
                i += 1
            elif nx.isdigit() and nx.isascii():
                j = i + 2
                if j < n and rep[j].isdigit() and rep[j].isascii() and int(rep[i + 1:j + 1]) < 100 and rep[i + 1] != "0":
                    j += 1
                out.append("\\g<%d>" % int(rep[i + 1:j]))
                i = j - 1
            else:
                out.append("$")
        else:
            out.append(ch)
        i += 1
    return "".join(out)


def _cls(ch):
    if ch.isspace():
        return 0
    return 1 if (ch.isalnum() or ch == "_") else 2


def _decode_file(path):
    """(rows, soft, eol, encoding label, astral). Same detection order as Backend.readFile()."""
    with open(path, "rb") as f:
        head = f.read(4)
    bom16 = head.startswith((b"\xff\xfe", b"\xfe\xff"))
    for enc, label in (("utf-8-sig", "UTF-8"), ("utf-16", "UTF-16"), ("cp949", "ANSI (EUC-KR)"), ("latin-1", "ANSI")):
        if enc == "utf-16" and not bom16:
            continue
        try:
            if enc == "utf-8-sig" and head.startswith(b"\xef\xbb\xbf"):
                label = "UTF-8 BOM"
            return _decode_as(path, enc, "strict") + (label,)
        except UnicodeDecodeError:
            continue
    return _decode_as(path, "utf-8", "replace") + ("UTF-8",)


def _decode_as(path, enc, errors):
    # 주의(성능): 이걸 바꾸면 느려져요 — 1MB씩 읽어요. 통째로 읽으면 원본과 풀린 글이 메모리에 같이 올라가요.
    # read and decode 1 MB at a time: the raw file and the whole decoded text never exist at once
    dec = codecs.getincrementaldecoder(enc)(errors)
    rows = []
    soft = bytearray()
    tail = []                    # the pieces of the line that is not complete yet
    carry = False                # a "\r" at the end of the last piece: wait for what follows
    crlf = cr = astral = False
    four = (b"\xf0", b"\xf1", b"\xf2", b"\xf3", b"\xf4")
    with open(path, "rb") as f:
        while True:
            raw = f.read(1 << 20)
            t = dec.decode(raw, not raw)
            if carry:
                t = "\r" + t
                carry = False
            if raw and t.endswith("\r"):
                t = t[:-1]
                carry = True
            if not astral:
                if enc.startswith("utf-8"):
                    astral = any(x in raw for x in four)
                elif enc == "utf-16":
                    astral = _ASTRAL.search(t) is not None
            if "\r" in t:
                if "\r\n" in t:
                    crlf = True
                    t = t.replace("\r\n", "\n")
                if "\r" in t:
                    cr = True
                    t = t.replace("\r", "\n")
            if "\n" in t:
                parts = t.split("\n")
                tail.append(parts[0])
                _chunk("".join(tail), 0, rows, soft)
                _extend(parts[1:-1], rows, soft)
                tail = [parts[-1]]
            elif t:
                tail.append(t)
            if not raw:
                break
    _chunk("".join(tail), 0, rows, soft)
    return rows, soft, ("CRLF" if crlf else ("CR" if cr else "LF")), astral


def _write(path, rows, soft, eol, encoding, keep_mode):
    nl = {"CRLF": "\r\n", "CR": "\r"}.get(eol, "\n")
    enc = {"UTF-8 BOM": "utf-8", "UTF-16": "utf-16-le", "ANSI (EUC-KR)": "cp949", "ANSI": "latin-1"}.get(encoding, "utf-8")
    n = len(rows)
    tmp = path + ".delay-tmp"
    with open(tmp, "wb") as f:
        if encoding == "UTF-8 BOM":
            f.write(b"\xef\xbb\xbf")
        elif encoding == "UTF-16":
            f.write(b"\xff\xfe")
        a = 0
        while a < n:
            b = _block_end(soft, a, n, BLOCK)
            t = _block_text(rows, soft, a, b, nl)
            if b < n:
                t += nl
            f.write(t.encode(enc))       # strict: a character the encoding cannot hold is an error, not "?"
            a = b
    if keep_mode and os.path.exists(path):
        try:
            os.chmod(tmp, os.stat(path).st_mode & 0o7777)
        except OSError:
            pass
    os.replace(tmp, path)


# ---------------------------------------------------------------- the document
class LargeDoc(QObject):
    loaded = Signal(bool, str)                  # ok, error
    reset = Signal()                            # every row may have changed (load, replace all)
    rowsChanged = Signal(int, int, bool)        # first, last row (new numbering); the number of rows changed
    cursorChanged = Signal()
    edited = Signal()
    stateChanged = Signal()                     # canUndo, canRedo, busy, length, softRows
    findChanged = Signal()
    found = Signal(bool)                        # findNext(): a match is selected / there is none
    findStats = Signal(int, int)                # number of matches, ordinal of the one at the cursor (0: none)
    replaced = Signal(int)
    saved = Signal(int, bool, str, bool)        # token, ok, error, the text has not changed since

    _job = Signal(object)                       # a worker's result, delivered on the window's thread

    def __init__(self, parent=None):
        super().__init__(parent)
        self._rows = [""]
        self._soft = bytearray(1)
        self._len = 0
        self._astral = False
        self._busy = False
        self._eol = "LF"
        self._enc = "UTF-8"
        self._ar = self._ac = self._cr = self._cc = 0
        self._tick = 0
        self._rev = 0
        self._undo = []
        self._redo = []
        self._rx = None
        self._lit = None
        self._whole = False
        self._regex = False
        self._find_gen = 0
        self._count_gen = 0
        self._token = 0
        self._closed = False
        self._job.connect(self._on_job)

    # ---- properties
    def _p_rows(self):
        return len(self._rows)

    def _p_len(self):
        return self._len

    def _p_busy(self):
        return self._busy

    def _p_undo(self):
        return bool(self._undo) and not self._busy

    def _p_redo(self):
        return bool(self._redo) and not self._busy

    def _p_softrows(self):
        return self._soft.find(1) >= 0

    def _p_cr(self):
        return self._cr

    def _p_cc(self):
        return self._o(self._cr, self._cc)

    def _p_sel(self):
        return (self._ar, self._ac) != (self._cr, self._cc)

    def _p_sr(self):
        return min((self._ar, self._ac), (self._cr, self._cc))[0]

    def _p_sc(self):
        r, c = min((self._ar, self._ac), (self._cr, self._cc))
        return self._o(r, c)

    def _p_er(self):
        return max((self._ar, self._ac), (self._cr, self._cc))[0]

    def _p_ec(self):
        r, c = max((self._ar, self._ac), (self._cr, self._cc))
        return self._o(r, c)

    def _p_tick(self):
        return self._tick

    def _p_rev(self):
        return self._rev

    def _p_find(self):
        return self._rx is not None

    def _p_eol(self):
        return self._eol

    def _p_enc(self):
        return self._enc

    rowCount = Property(int, _p_rows, notify=stateChanged)
    length = Property(int, _p_len, notify=stateChanged)
    busy = Property(bool, _p_busy, notify=stateChanged)
    canUndo = Property(bool, _p_undo, notify=stateChanged)
    canRedo = Property(bool, _p_redo, notify=stateChanged)
    softRows = Property(bool, _p_softrows, notify=stateChanged)
    rev = Property(int, _p_rev, notify=stateChanged)
    cursorRow = Property(int, _p_cr, notify=cursorChanged)
    cursorCol = Property(int, _p_cc, notify=cursorChanged)
    hasSelection = Property(bool, _p_sel, notify=cursorChanged)
    selStartRow = Property(int, _p_sr, notify=cursorChanged)
    selStartCol = Property(int, _p_sc, notify=cursorChanged)
    selEndRow = Property(int, _p_er, notify=cursorChanged)
    selEndCol = Property(int, _p_ec, notify=cursorChanged)
    tick = Property(int, _p_tick, notify=cursorChanged)     # changes with every cursor move
    findActive = Property(bool, _p_find, notify=findChanged)
    eol = Property(str, _p_eol, notify=stateChanged)
    encoding = Property(str, _p_enc, notify=stateChanged)

    # ---- columns: Python characters <-> UTF-16 units
    # 주의(성능): 이걸 바꾸면 느려져요 — 이모지 같은 글자가 없는 문서는 세지 않고 바로 돌려줘요.
    def _o(self, r, c):
        if not self._astral or c == 0:
            return c
        s = self._rows[r]
        if s.isascii():
            return c
        return len(s[:c].encode("utf-16-le")) >> 1

    def _i(self, r, u):
        s = self._rows[r]
        if u <= 0:
            return 0
        if not self._astral or s.isascii():
            return min(u, len(s))
        return len(s.encode("utf-16-le")[:2 * u].decode("utf-16-le", "ignore"))

    # ---- threads
    def _start(self, fn, *args):
        def run():
            try:
                res = fn(*args)
            except Exception as e:      # noqa: BLE001 - reported to the window
                res = ("error", fn.__name__, e)
            if not self._closed:
                try:
                    self._job.emit(res)
                except RuntimeError:
                    pass
        threading.Thread(target=run, daemon=True).start()

    def _on_job(self, res):
        if self._closed:
            return
        kind = res[0]
        if kind == "error":
            what, e = res[1], res[2]
            if what == "_load_job":
                self._set_busy(False)
                self.loaded.emit(False, getattr(e, "strerror", None) or str(e))
            elif what == "_replace_job":
                self._set_busy(False)
                self.replaced.emit(-1)
            elif what == "_find_job":
                self.found.emit(False)
        elif kind == "loaded":
            _, rows, soft, eol, astral, enc, length = res
            self._rows, self._soft = rows, soft
            self._eol, self._enc, self._astral = eol, enc, astral
            self._len = length
            self._undo.clear()
            self._redo.clear()
            self._ar = self._ac = self._cr = self._cc = 0
            self._tick += 1
            self._rev += 1
            self._busy = False
            self.stateChanged.emit()
            self.reset.emit()
            self.cursorChanged.emit()
            self.loaded.emit(True, "")
        elif kind == "saved":
            _, token, err, rev = res
            self.saved.emit(token, err is None, err or "", rev == self._rev)
        elif kind == "found":
            _, gen, hit = res
            if gen != self._find_gen:
                return
            if hit is None:
                self.found.emit(False)
            else:
                r1, c1, r2, c2 = hit
                self._set(r1, c1, r2, c2)
                self.found.emit(True)
        elif kind == "count":
            _, gen, total, index = res
            if gen == self._count_gen:
                self.findStats.emit(total, index)
        elif kind == "replaced":
            _, rows, soft, count, astral, length = res
            line = self.lineCol()[0]
            self._busy = False
            if count > 0:
                before = (self._ar, self._ac, self._cr, self._cc)
                old_rows, old_soft = self._rows, self._soft
                self._rows, self._soft = rows, soft
                self._len = length
                self._astral = self._astral or astral
                self._rev += 1
                r = self._line_row(line)
                self._ar, self._ac, self._cr, self._cc = r, 0, r, 0
                self._tick += 1
                self._push((0, old_rows, old_soft, len(rows), before, (r, 0, r, 0), None))
                self._redo.clear()
                self.stateChanged.emit()
                self.reset.emit()
                self.cursorChanged.emit()
                self.edited.emit()
            else:
                self.stateChanged.emit()
            self.replaced.emit(count)

    def _set_busy(self, on):
        if self._busy != on:
            self._busy = on
            self.stateChanged.emit()

    @Slot()
    def close(self):
        """The tab is gone: results of running threads are dropped, the text is released."""
        self._closed = True
        self._find_gen += 1
        self._count_gen += 1
        self._rows = [""]
        self._soft = bytearray(1)
        self._undo = []
        self._redo = []

    # ---- load / save
    @Slot(str)
    def load(self, path):
        self._set_busy(True)
        self._start(self._load_job, path)

    @staticmethod
    def _load_job(path):
        rows, soft, eol, astral, enc = _decode_file(path)
        return ("loaded", rows, soft, eol, astral, enc, sum(map(len, rows)) + soft.count(0) - 1)

    @Slot(str, str, str, result=int)
    def save(self, path, eol, encoding):
        """Write the file in a thread; saved(token, ok, error, unchanged) follows."""
        self._token += 1
        # 줄 목록을 복사해서 스레드에 넘겨요. 저장하는 동안 글을 고쳐도 저장 내용이 섞이지 않아요.
        self._start(self._save_job, self._token, path, self._rows[:], bytes(self._soft), eol, encoding, self._rev, True)
        return self._token

    @staticmethod
    def _save_job(token, path, rows, soft, eol, encoding, rev, keep_mode):
        try:
            _write(path, rows, soft, eol, encoding, keep_mode)
        except UnicodeEncodeError as e:
            try:
                os.remove(path + ".delay-tmp")
            except OSError:
                pass
            return ("saved", token, ENC_ERR % (encoding, e.object[e.start]), rev)
        except OSError as e:
            return ("saved", token, e.strerror or str(e), rev)
        return ("saved", token, None, rev)

    def stash(self, path, wait):
        """The unsaved text as UTF-8 with LF, for the session (Backend.stashDoc)."""
        rows, soft = self._rows[:], bytes(self._soft)

        def work():
            try:
                os.makedirs(os.path.dirname(path), exist_ok=True)
                _write(path, rows, soft, "LF", "UTF-8", False)
            except OSError:
                pass
        if wait:
            work()
        else:
            threading.Thread(target=work, daemon=True).start()

    @Slot(result=str)
    def allText(self):
        return _block_text(self._rows, self._soft, 0, len(self._rows))

    # ---- what the view asks for
    @Slot(int, result=str)
    def rowText(self, r):
        try:
            return self._rows[r]
        except IndexError:
            return ""

    @Slot(result="QVariantList")
    def lineCol(self):
        """[line, column] (1-based) of the cursor, counted in lines of the file."""
        r, c = self._cr, self._cc
        soft = self._soft
        line = r + 1 - soft.count(1, 0, r)
        col = self._o(r, c)
        k = r - 1
        while k >= 0 and soft[k]:
            col += self._o(k, len(self._rows[k]))
            k -= 1
        return [line, col + 1]

    @Slot(result=int)
    def lineCount(self):
        return self._soft.count(0)

    def _line_row(self, line):
        """First row of a line (1-based, clamped)."""
        soft = self._soft
        n = len(soft)
        want = max(0, line - 1)
        if soft.find(1) < 0:
            return min(want, n - 1)
        lo, hi = 0, n - 1           # smallest r with want line ends before it
        while lo < hi:
            mid = (lo + hi) // 2
            if soft.count(0, 0, mid) >= want:
                hi = mid
            else:
                lo = mid + 1
        while lo > 0 and soft[lo - 1]:
            lo -= 1
        return lo

    @Slot(int)
    def goToLine(self, line):
        r = self._line_row(line)
        self._set(r, 0, r, 0)

    @Slot(result=int)
    def selectedLength(self):
        if not self._p_sel():
            return 0
        (r1, c1), (r2, c2) = self._range()
        if r1 == r2:
            return c2 - c1
        return (len(self._rows[r1]) - c1 + c2 + sum(map(len, self._rows[r1 + 1:r2])) + self._soft.count(0, r1, r2))

    @Slot(int, result=str)
    def selectedText(self, limit):
        """The selection; "" when it is longer than `limit` characters (0: no limit)."""
        if not self._p_sel():
            return ""
        (r1, c1), (r2, c2) = self._range()
        if limit > 0 and (r2 - r1 > limit or self.selectedLength() > limit):
            return ""
        return self._text(r1, c1, r2, c2)

    def _text(self, r1, c1, r2, c2):
        rows = self._rows
        if r1 == r2:
            return rows[r1][c1:c2]
        soft = self._soft
        if soft.find(1, r1, r2) < 0:
            return "\n".join([rows[r1][c1:]] + rows[r1 + 1:r2] + [rows[r2][:c2]])
        parts = [rows[r1][c1:]]
        for r in range(r1 + 1, r2 + 1):
            if not soft[r - 1]:
                parts.append("\n")
            parts.append(rows[r] if r < r2 else rows[r2][:c2])
        return "".join(parts)

    # ---- cursor
    def _range(self):
        a, b = (self._ar, self._ac), (self._cr, self._cc)
        return (a, b) if a <= b else (b, a)

    def _norm(self, r, c):
        n = len(self._rows)
        r = max(0, min(r, n - 1))
        c = max(0, min(c, len(self._rows[r])))
        if self._soft[r] and c == len(self._rows[r]) and r + 1 < n:
            return r + 1, 0
        return r, c

    def _set(self, ar, ac, cr, cc):
        ar, ac = self._norm(ar, ac)
        cr, cc = self._norm(cr, cc)
        if (ar, ac, cr, cc) != (self._ar, self._ac, self._cr, self._cc):
            self._ar, self._ac, self._cr, self._cc = ar, ac, cr, cc
            self._tick += 1
            self.cursorChanged.emit()

    def _move(self, r, c, keep):
        if keep:
            self._set(self._ar, self._ac, r, c)
        else:
            self._set(r, c, r, c)

    def _next(self, r, c):
        if c < len(self._rows[r]):
            return self._norm(r, c + 1)
        if r + 1 < len(self._rows):
            return r + 1, 0
        return r, c

    def _prev(self, r, c):
        if c > 0:
            return r, c - 1
        if r == 0:
            return 0, 0
        k = len(self._rows[r - 1])
        return (r - 1, max(0, k - 1)) if self._soft[r - 1] else (r - 1, k)

    def _word_next(self, r, c):
        s = self._rows[r]
        n = len(s)
        if c >= n:
            return self._next(r, c)
        i = c
        k = _cls(s[i])
        if k:
            while i < n and _cls(s[i]) == k:
                i += 1
        while i < n and s[i].isspace():
            i += 1
        return self._norm(r, i)

    def _word_prev(self, r, c):
        if c == 0:
            return self._prev(r, c)
        s = self._rows[r]
        i = c
        while i > 0 and s[i - 1].isspace():
            i -= 1
        if i > 0:
            k = _cls(s[i - 1])
            while i > 0 and _cls(s[i - 1]) == k:
                i -= 1
        return r, i

    @Slot(int, int, bool)
    def setCursor(self, row, col, keep):
        row = max(0, min(row, len(self._rows) - 1))
        self._move(row, self._i(row, col), keep)

    @Slot(int, bool)
    def moveChar(self, d, keep):
        if not keep and self._p_sel():
            a, b = self._range()
            r, c = a if d < 0 else b
        else:
            r, c = self._prev(self._cr, self._cc) if d < 0 else self._next(self._cr, self._cc)
        self._move(r, c, keep)

    @Slot(int, bool)
    def moveWord(self, d, keep):
        r, c = self._word_prev(self._cr, self._cc) if d < 0 else self._word_next(self._cr, self._cc)
        self._move(r, c, keep)

    @Slot(bool, bool)
    def moveDoc(self, end, keep):
        if end:
            r = len(self._rows) - 1
            self._move(r, len(self._rows[r]), keep)
        else:
            self._move(0, 0, keep)

    @Slot()
    def selectAll(self):
        r = len(self._rows) - 1
        self._set(0, 0, r, len(self._rows[r]))

    @Slot(int, int)
    def selectWord(self, row, col):
        row = max(0, min(row, len(self._rows) - 1))
        s = self._rows[row]
        c = self._i(row, col)
        if not s:
            self._set(row, 0, row, 0)
            return
        i = min(c, len(s) - 1)
        k = _cls(s[i])
        a = i
        b = i + 1
        while a > 0 and _cls(s[a - 1]) == k:
            a -= 1
        while b < len(s) and _cls(s[b]) == k:
            b += 1
        self._set(row, a, row, b)

    @Slot(int)
    def selectRow(self, row):
        row = max(0, min(row, len(self._rows) - 1))
        if row + 1 < len(self._rows) and not self._soft[row]:
            self._set(row, 0, row + 1, 0)       # with its line end, as TextEdit does on a triple click
        else:
            self._set(row, 0, row, len(self._rows[row]))

    # ---- editing
    def _push(self, rec):
        self._undo.append(rec)
        if len(self._undo) > MAXUNDO:
            del self._undo[0]

    def _apply(self, r1, n_old, new_rows, new_soft):
        rows, soft = self._rows, self._soft
        old = rows[r1:r1 + n_old]
        self._len += (sum(map(len, new_rows)) + new_soft.count(0)
                      - sum(map(len, old)) - soft.count(0, r1, r1 + n_old))
        rows[r1:r1 + n_old] = new_rows
        soft[r1:r1 + n_old] = new_soft
        self._rev += 1
        self.rowsChanged.emit(r1, r1 + len(new_rows) - 1, len(new_rows) != n_old)

    def _replace(self, r1, c1, r2, c2, text, kind=None):
        """Put `text` in place of (r1, c1)..(r2, c2); the cursor ends up behind it."""
        rows, soft = self._rows, self._soft
        before = (self._ar, self._ac, self._cr, self._cc)
        pre = rows[r1][:c1]
        suf = rows[r2][c2:]
        end_soft = soft[r2]
        if "\r" in text:
            text = text.replace("\r\n", "\n").replace("\r", "\n")
        if text and not self._astral and not text.isascii() and _ASTRAL.search(text):
            self._astral = True
        new_rows = []
        new_soft = bytearray()
        if "\n" in text:
            parts = text.split("\n")
            off = len(parts[-1])
            _chunk(pre + parts[0], 0, new_rows, new_soft)
            _extend(parts[1:-1], new_rows, new_soft)
            last = parts[-1] + suf
        else:
            off = len(pre) + len(text)
            last = pre + text + suf
        first = _chunk(last, end_soft, new_rows, new_soft)
        k = len(new_rows) - first               # rows the last line was cut into
        if k > 1:
            i = min(off // SEG, k - 1)
            cur = [first + i, off - i * SEG]
        else:
            cur = [first, off]
        n_old = r2 - r1 + 1
        if not new_rows[-1]:
            if new_soft[-1]:
                # an empty piece in front of the rest of its line: the rest starts the line now
                del new_rows[-1], new_soft[-1]
            elif len(new_rows) > 1 and new_soft[-2]:
                del new_rows[-1], new_soft[-1]
                new_soft[-1] = 0
                cur = [len(new_rows) - 1, len(new_rows[-1])]
            elif len(new_rows) == 1 and r1 > 0 and soft[r1 - 1]:
                # the line now ends with the piece before the change
                r1 -= 1
                n_old += 1
                new_rows = [rows[r1]]
                new_soft = bytearray(1)
                cur = [0, len(new_rows[0])]
        old = (rows[r1:r1 + n_old], bytes(soft[r1:r1 + n_old]))
        self._apply(r1, n_old, new_rows, new_soft)
        cr, cc = self._norm(r1 + cur[0], cur[1])
        after = (cr, cc, cr, cc)
        last_rec = self._undo[-1] if self._undo else None
        # 이어서 친 글자는 되돌리기 한 번으로 묶어요.
        if (kind == "type" and last_rec and last_rec[6] == "type" and last_rec[0] == r1 and n_old == 1
                and len(new_rows) == 1 and last_rec[3] == 1 and last_rec[5] == before):
            self._undo[-1] = last_rec[:5] + (after, "type")      # one undo step for a run of typing
        else:
            self._push((r1, old[0], old[1], len(new_rows), before, after, kind))
        self._redo.clear()
        self._set(cr, cc, cr, cc)
        self.stateChanged.emit()
        self.edited.emit()

    @Slot(str)
    def insert(self, text):
        if self._busy or not text:
            return
        (r1, c1), (r2, c2) = self._range()
        typing = (r1, c1) == (r2, c2) and len(text) <= 16 and "\n" not in text and "\r" not in text
        self._replace(r1, c1, r2, c2, text, "type" if typing else None)

    @Slot(result=bool)
    def removeSelection(self):
        if self._busy or not self._p_sel():
            return False
        (r1, c1), (r2, c2) = self._range()
        self._replace(r1, c1, r2, c2, "")
        return True

    @Slot(bool)
    def backspace(self, word):
        if self._busy or self.removeSelection():
            return
        r, c = self._cr, self._cc
        a = self._word_prev(r, c) if word else self._prev(r, c)
        if a != (r, c):
            self._replace(a[0], a[1], r, c, "")

    @Slot(bool)
    def deleteForward(self, word):
        if self._busy or self.removeSelection():
            return
        r, c = self._cr, self._cc
        b = self._word_next(r, c) if word else self._next(r, c)
        if b != (r, c):
            self._replace(r, c, b[0], b[1], "")

    @Slot()
    def undo(self):
        if self._busy or not self._undo:
            return
        r1, rows, soft, n_new, before, after, kind = self._undo.pop()
        cur = (self._rows[r1:r1 + n_new], bytes(self._soft[r1:r1 + n_new]))
        self._swap(r1, n_new, rows, soft)
        self._redo.append((r1, cur[0], cur[1], len(rows), before, after, kind))
        r, c = max(before[:2], before[2:])      # behind what came back, nothing selected (as TextEdit does)
        self._set(r, c, r, c)
        self.stateChanged.emit()
        self.edited.emit()

    @Slot()
    def redo(self):
        if self._busy or not self._redo:
            return
        r1, rows, soft, n_cur, before, after, kind = self._redo.pop()
        cur = (self._rows[r1:r1 + n_cur], bytes(self._soft[r1:r1 + n_cur]))
        self._swap(r1, n_cur, rows, soft)
        self._undo.append((r1, cur[0], cur[1], len(rows), before, after, None))
        self._set(*after)
        self.stateChanged.emit()
        self.edited.emit()

    def _swap(self, r1, n, rows, soft):
        if r1 == 0 and n == len(self._rows) and n > BLOCK:
            # the whole document (undo of "replace all"): take the list instead of copying it over
            self._rows, self._soft = list(rows), bytearray(soft)
            self._len = sum(map(len, rows)) + self._soft.count(0) - 1
            self._rev += 1
            self.reset.emit()
        else:
            self._apply(r1, n, rows, bytearray(soft))

    @Slot()
    def copy(self):
        t = self.selectedText(0)
        if t:
            QGuiApplication.clipboard().setText(t)

    @Slot()
    def cut(self):
        if self._busy:
            return
        self.copy()
        self.removeSelection()

    @Slot()
    def paste(self):
        if self._busy:
            return
        t = QGuiApplication.clipboard().text()
        if t:
            (r1, c1), (r2, c2) = self._range()
            self._replace(r1, c1, r2, c2, t)

    # ---- find / replace
    @Slot(str, bool, bool, result=bool)
    def setFind(self, pattern, match_case, regex):
        """The pattern of the find bar; "" ends the search. False: not a valid regular expression."""
        rx = lit = None
        ok = True
        if pattern:
            try:
                rx = re.compile(pattern if regex else re.escape(pattern),
                                re.MULTILINE | (0 if match_case else re.IGNORECASE))
            except (re.error, RecursionError, OverflowError):
                ok = False
            if rx is not None and not regex and match_case:
                lit = pattern
        self._rx, self._lit, self._regex = rx, lit, regex
        self._whole = bool(rx is not None and regex and _MULTI.search(pattern))
        self._find_gen += 1
        self._count_gen += 1
        self.findChanged.emit()
        return ok

    @Slot(int, result="QVariantList")
    def rowMatches(self, r):
        """[start, end, start, end, ...] of the matches in a row, for the highlight boxes."""
        rx = self._rx
        out = []
        if rx is None or r < 0 or r >= len(self._rows):
            return out
        s = self._rows[r]
        if self._lit is not None and self._lit not in s:
            return out
        for m in rx.finditer(s):
            if m.end() > m.start():
                out.append(self._o(r, m.start()))
                out.append(self._o(r, m.end()))
                if len(out) >= 400:
                    break
        return out

    def _starts(self, soft, n):
        size = n if self._whole else BLOCK
        out = []
        a = 0
        while a < n:
            out.append(a)
            a = _block_end(soft, a, n, size)
        return out

    @Slot(bool, bool)
    def findNext(self, forward, inclusive):
        """Select the next (previous) match from the selection, wrapping around; found() follows."""
        if self._rx is None:
            self.found.emit(False)
            return
        (r1, c1), (r2, c2) = self._range()
        start = (r1, c1) if (inclusive or not forward) else (r2, c2)
        self._find_gen += 1
        rows, soft = self._rows[:], bytes(self._soft)
        self._start(self._find_job, self._find_gen, rows, soft, self._rx, self._starts(soft, len(rows)), start, forward)

    def _find_job(self, gen, rows, soft, rx, starts, start, forward):
        n = len(rows)
        nb = len(starts)
        bi = bisect_right(starts, start[0]) - 1
        ends = starts[1:] + [n]
        # the block of the cursor first (from the cursor on), then the others, then its other part
        order = [bi] + ([(bi + k) % nb for k in range(1, nb)] if forward else [(bi - k) % nb for k in range(1, nb)]) + [bi]
        for step, b in enumerate(order):
            if gen != self._find_gen:
                return ("found", gen, None)
            a, e = starts[b], ends[b]
            text = _block_text(rows, soft, a, e)
            cum = None
            lo, hi = 0, len(text) + 1
            if b == bi:
                cum = _cum(rows, soft, a, e)
                off = (cum[start[0] - a - 1] if start[0] > a else 0) + start[1]
                if (step == 0) == forward:
                    lo = off                    # matches that start at or behind the cursor
                else:
                    hi = off                    # matches that start in front of it
            hit = None
            for m in rx.finditer(text, lo):
                if m.start() >= hi:
                    break
                if m.end() > m.start():
                    hit = m
                    if forward:
                        break
            if hit is not None:
                if cum is None:
                    cum = _cum(rows, soft, a, e)
                return ("found", gen, _pos(cum, a, hit.start()) + _pos(cum, a, hit.end()))
        return ("found", gen, None)

    @Slot()
    def countMatches(self):
        """Count all matches in a thread; findStats(total, ordinal at the cursor) follows."""
        self._count_gen += 1
        if self._rx is None:
            self.findStats.emit(0, 0)
            return
        rows, soft = self._rows[:], bytes(self._soft)
        self._start(self._count_job, self._count_gen, rows, soft, self._rx, self._lit, self._starts(soft, len(rows)),
                    self._range()[0])

    def _count_job(self, gen, rows, soft, rx, lit, starts, cur):
        n = len(rows)
        ends = starts[1:] + [n]
        bi = bisect_right(starts, cur[0]) - 1
        total = 0
        index = 0
        for b, a in enumerate(starts):
            if gen != self._count_gen:
                return ("count", -1, 0, 0)
            e = ends[b]
            text = _block_text(rows, soft, a, e)
            if b == bi:
                cum = _cum(rows, soft, a, e)
                off = (cum[cur[0] - a - 1] if cur[0] > a else 0) + cur[1]
                k = 0
                at = False
                for m in rx.finditer(text):
                    if m.end() > m.start():
                        k += 1
                        if m.start() < off:
                            index = total + k
                        elif m.start() == off:
                            index = total + k
                            at = True
                total += k
                if not at:
                    index = 0
            elif lit is not None:
                total += text.count(lit)
            else:
                k = 0
                for m in rx.finditer(text):
                    if m.end() > m.start():
                        k += 1
                total += k
        return ("count", gen, total, index)

    def _repl(self, rep):
        if not self._regex:
            return lambda m: rep
        if "$" not in rep and "\\" not in rep:
            return lambda m: rep
        return _template(rep)

    @Slot(str, result=bool)
    def replaceCurrent(self, rep):
        """Replace the selection when it is a match (the one findNext() selected)."""
        if self._busy or self._rx is None or not self._p_sel():
            return False
        sel = self.selectedText(1 << 20)
        if not sel or not self._rx.fullmatch(sel):
            return False
        try:
            new = self._rx.sub(self._repl(rep), sel, count=1)
        except (re.error, IndexError):
            new = rep
        (r1, c1), (r2, c2) = self._range()
        self._replace(r1, c1, r2, c2, new)
        return True

    @Slot(str)
    def replaceAll(self, rep):
        """Replace every match, in a thread; one undo step. replaced(count) follows (-1: failed)."""
        if self._busy or self._rx is None:
            return
        self._set_busy(True)
        soft = bytes(self._soft)
        self._start(self._replace_job, self._rows[:], soft, self._rx, self._repl(rep), rep,
                    self._starts(soft, len(self._rows)))

    @staticmethod
    def _replace_job(rows, soft, rx, repl, rep, starts):
        n = len(rows)
        ends = starts[1:] + [n]
        new_rows = []
        new_soft = bytearray()
        count = 0
        for a, e in zip(starts, ends):
            text = _block_text(rows, soft, a, e)
            try:
                t2, k = rx.subn(repl, text)
            except (re.error, IndexError):
                repl = (lambda s: (lambda m: s))(rep)       # not a valid template: take it literally
                t2, k = rx.subn(repl, text)
            if k == 0:
                new_rows.extend(rows[a:e])
                new_soft.extend(soft[a:e])
            else:
                count += k
                _extend(t2.split("\n"), new_rows, new_soft)
        astral = bool(count) and not rep.isascii() and _ASTRAL.search(rep) is not None
        length = sum(map(len, new_rows)) + new_soft.count(0) - 1 if count else 0
        return ("replaced", new_rows, new_soft, count, astral, length)
