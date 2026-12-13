# 하는 일: 메모장의 파이썬 쪽이에요. 파일 읽기와 쓰기, 인코딩 처리, 탭 상태 저장, 줄/칸 계산을 맡아요.
# 부르는 곳: /usr/bin/delay-notepad.
"""메모장 (DelayOS Notepad) — PySide6 backend."""
import os
import sys

sys.path.insert(0, "/usr/share/delayos/apps/common")
from delayapp import run  # noqa: E402
from i18n import tr  # noqa: E402

from PySide6.QtCore import QObject, Signal, Slot, QUrl  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(os.environ.get("XDG_DATA_HOME", os.path.expanduser("~/.local/share")), "delayos", "notepad")
SESSION = os.path.join(DATA, "session.json")
# shown when the text has a character the chosen encoding cannot hold (the same text is in bigdoc.py)
ENC_ERR = tr("“%s”(으)로는 저장할 수 없는 문자(%s)가 있어요. 아래 인코딩을 UTF-8로 바꾼 뒤 저장하세요.")


def _decode(raw):
    for enc, label in (("utf-8-sig", "UTF-8"), ("utf-16", "UTF-16"), ("cp949", "ANSI (EUC-KR)"), ("latin-1", "ANSI")):
        if enc == "utf-16" and not raw.startswith((b"\xff\xfe", b"\xfe\xff")):
            continue
        try:
            text = raw.decode(enc)
            if enc == "utf-8-sig" and raw.startswith(b"\xef\xbb\xbf"):
                label = "UTF-8 BOM"
            return text, label
        except UnicodeDecodeError:
            continue
    return raw.decode("utf-8", "replace"), "UTF-8"


class Backend(QObject):
    @Slot(str, result="QVariant")
    def readFile(self, path):
        path = self._local(path)
        try:
            with open(path, "rb") as f:
                raw = f.read()
        except OSError as e:
            return {"ok": False, "error": e.strerror or str(e)}
        text, enc = _decode(raw)
        eol = "CRLF" if "\r\n" in text else ("CR" if "\r" in text else "LF")
        text = text.replace("\r\n", "\n").replace("\r", "\n")
        return {"ok": True, "text": text, "eol": eol, "encoding": enc, "path": path,
                "name": os.path.basename(path)}

    fileRead = Signal(str, "QVariant")      # readFileAsync(): path, the same dict readFile() returns

    @Slot(str, result=float)
    def fileSize(self, path):
        try:
            return float(os.path.getsize(self._local(path)))
        except OSError:
            return 0.0

    @Slot(str)
    def readFileAsync(self, path):
        """readFile() in a thread, for big files: the window stays free while the file is read and decoded."""
        import threading
        path = self._local(path)
        threading.Thread(target=lambda: self.fileRead.emit(path, self.readFile(path)), daemon=True).start()

    # ---- unsaved text of big documents: one file each next to the session file (see Main.qml saveSession) ----
    @staticmethod
    def _stash(key):
        return os.path.join(DATA, "stash-%s.txt" % "".join(c for c in key if c.isalnum())[:40])

    @Slot(str, QObject, bool)
    def stashText(self, key, qdoc, wait):
        import threading
        try:
            text = qdoc.textDocument().toPlainText()
        except Exception:
            return
        path = self._stash(key)

        def work():
            try:
                os.makedirs(DATA, exist_ok=True)
                with open(path + ".tmp", "w", encoding="utf-8", newline="") as f:
                    f.write(text)
                os.replace(path + ".tmp", path)
            except OSError:
                pass
        if wait:
            work()                      # the app is closing
        else:
            threading.Thread(target=work, daemon=True).start()

    @Slot(str, result="QVariant")
    def readStash(self, key):
        try:
            with open(self._stash(key), encoding="utf-8", newline="") as f:
                return {"ok": True, "text": f.read()}
        except OSError:
            return {"ok": False, "text": ""}

    # ---- large files (bigdoc.py, qml/LargeEditor.qml): the text stays in Python, the view asks for rows ----
    @Slot(result=QObject)
    def newDoc(self):
        """A document for the large-file editor. The module is imported at the first large file only."""
        if HERE not in sys.path:
            sys.path.insert(0, HERE)        # started by the pre-start server: the script's folder is not on the path
        # 주의(성능): 이걸 바꾸면 느려져요 — bigdoc은 큰 파일을 열 때만 불러와요. 맨 위에서 불러오면 시작이 늦어져요.
        import bigdoc
        bigdoc.register()
        return bigdoc.LargeDoc(self)

    @Slot(QObject)
    def dropDoc(self, doc):
        try:
            doc.close()
            doc.setParent(None)
            doc.deleteLater()
        except Exception:
            pass

    @Slot(str, QObject, bool)
    def stashDoc(self, key, doc, wait):
        try:
            doc.stash(self._stash(key), wait)
        except Exception:
            pass

    @Slot(str, result=str)
    def stashPath(self, key):
        return self._stash(key)

    @Slot("QVariantList")
    def pruneStash(self, keep):
        keep = {os.path.basename(self._stash(str(k))) for k in keep}
        try:
            for n in os.listdir(DATA):
                if n.startswith("stash-") and n.endswith(".txt") and n not in keep:
                    os.remove(os.path.join(DATA, n))
        except OSError:
            pass

    @Slot(str, str, str, str, result="QVariant")
    def writeFile(self, path, text, eol, encoding):
        path = self._local(path)
        if eol == "CRLF":
            text = text.replace("\n", "\r\n")
        elif eol == "CR":
            text = text.replace("\n", "\r")
        enc = {"UTF-8 BOM": "utf-8-sig", "UTF-16": "utf-16", "ANSI (EUC-KR)": "cp949", "ANSI": "latin-1"}.get(encoding, "utf-8")
        try:
            data = text.encode(enc)          # strict: never turn characters into "?" without a word
        except UnicodeEncodeError as e:
            return {"ok": False, "error": ENC_ERR % (encoding, text[e.start])}
        try:
            # 임시 파일에 먼저 쓰고 나서 원래 파일과 바꿔요. 쓰다가 꺼져도 원래 파일이 남아요.
            tmp = path + ".delay-tmp"
            with open(tmp, "wb") as f:
                f.write(data)
            if os.path.exists(path):
                try:
                    os.chmod(tmp, os.stat(path).st_mode & 0o7777)
                except OSError:
                    pass
            os.replace(tmp, path)
        except OSError as e:
            return {"ok": False, "error": e.strerror or str(e)}
        return {"ok": True, "path": path, "name": os.path.basename(path)}

    @Slot(QObject, int, result="QVariantList")
    def lineCol(self, qdoc, pos):
        """[line, column] (1-based) of a cursor position; qdoc is the TextArea's textDocument."""
        try:
            block = qdoc.textDocument().findBlock(pos)
            if block.isValid():
                return [block.blockNumber() + 1, pos - block.position() + 1]
        except Exception:
            pass
        return [1, pos + 1]

    @Slot(QObject, int, result=int)
    def linePos(self, qdoc, line):
        """Cursor position of the start of a line (1-based); for "go to line" in the small editor."""
        try:
            doc = qdoc.textDocument()
            block = doc.findBlockByNumber(max(0, min(line, doc.blockCount()) - 1))
            return block.position() if block.isValid() else 0
        except Exception:
            return 0

    @Slot(str, result=str)
    def baseName(self, path):
        return os.path.basename(self._local(path))

    @Slot(str, result=str)
    def localPath(self, url):
        return self._local(url)

    @Slot(result=str)
    def documentsUrl(self):
        # 주의(성능): 이걸 바꾸면 느려져요 — 설정 파일을 직접 읽어요. xdg-user-dir을 띄우면 켤 때마다 6ms가 더 걸려요.
        # read from user-dirs.dirs: this runs while the window is built (the open dialog's start folder), and
        # starting the xdg-user-dir script for it (plus importing subprocess) was about 6 ms of every launch
        from userdirs import user_dir
        return QUrl.fromLocalFile(user_dir("DOCUMENTS")).toString()

    @Slot(result=str)
    def loadSession(self):
        try:
            with open(SESSION, encoding="utf-8") as f:
                return f.read()
        except OSError:
            return ""

    @Slot(str)
    def saveSession(self, data):
        try:
            os.makedirs(DATA, exist_ok=True)
            tmp = SESSION + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                f.write(data)
            os.replace(tmp, SESSION)
        except OSError:
            pass

    @staticmethod
    def _local(p):
        if p.startswith("file:"):
            return QUrl(p).toLocalFile()
        return p


def main():
    backend = Backend()
    # as /usr/bin/delay-notepad hands them to a running instance: a URL (file://…) stays a URL (abspath made
    # "/cwd/file:/…" of it, a file that does not exist)
    files = [a if "://" in a else os.path.abspath(a) for a in sys.argv[1:] if not a.startswith("-")]
    return run("org.delayos.Notepad", os.path.join(HERE, "qml", "Main.qml"),
               context={"backend": backend, "startFiles": files}, widgets=True,
               single_instance=True, name="메모장")


if __name__ == "__main__":
    sys.exit(main())
