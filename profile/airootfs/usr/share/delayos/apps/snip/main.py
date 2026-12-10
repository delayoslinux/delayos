# 하는 일: 캡처 도구의 파이썬 쪽이에요. 화면 찍기, 자르기, 클립보드 복사, 스크린샷 폴더 저장을 맡아요.
# 부르는 곳: /usr/bin/delay-snip.
"""캡처 도구 (DelayOS Snip) — PySide6 backend.

delay-snip            → overlay capture (Win+Shift+S / Print), then the editor
delay-snip --app      → editor window (empty state "새 캡처")
delay-snip --full     → capture the whole screen straight away

The frozen screen comes from Spectacle's CLI (`spectacle -b -n -f -o FILE`), which is authorised for KWin's
ScreenShot2 interface; window rectangles come from a one-shot KWin script that calls back over D-Bus.
"""
import os
import sys
import time

sys.path.insert(0, "/usr/share/delayos/apps/common")
from delayapp import run, lazy  # noqa: E402
from i18n import tr  # noqa: E402

# 주의(성능): 이걸 바꾸면 느려져요 — json과 subprocess는 쓸 때 불러와요. 캡처 화면이 뜨는 데는 필요 없어요.
json = lazy("json")                 # strokes and crop of a finished snip: not needed to put the overlay up
subprocess = lazy("subprocess")     # "폴더 열기" only

from PySide6.QtCore import QObject, Slot, Signal, QProcess, QTimer, QRectF, QPointF, Qt, QUrl, ClassInfo  # noqa: E402
from PySide6.QtGui import QImage, QPainter, QPainterPath, QPen, QColor, QGuiApplication, QPolygonF  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
RUN = os.environ.get("XDG_RUNTIME_DIR", "/tmp")
# 주의(성능): 이걸 바꾸면 느려져요 — PNG 압축 3단계가 기본(6단계)보다 약 두 배 빨라요.
# The automatic copy under 사진 › 스크린샷 is written right after every snip: zlib level 3 instead of Qt's default
# (level 6) encodes a screenshot about twice as fast for a file a few percent larger. Same pixels (PNG is
# lossless). Qt maps "quality" to the level as (100 - quality) * 9 / 91, so 65 is level 3. "다른 이름으로 저장"
# keeps the default level.
AUTO_PNG_QUALITY = 65


def pictures_dir():
    from userdirs import user_dir        # user-dirs.dirs read in-process (was a process spawn per call)
    return user_dir("PICTURES", os.path.expanduser("~/Pictures"))


@ClassInfo({"D-Bus Interface": "org.delayos.Snip"})
class WindowSink(QObject):
    got = Signal(str)

    @Slot(str)
    def windows(self, data):
        self.got.emit(data)


KWIN_SCRIPT = r"""
var out = [];
var list = workspace.stackingOrder;
for (var i = list.length - 1; i >= 0; --i) {
    var w = list[i];
    if (!w.normalWindow || w.minimized || String(w.resourceClass).toLowerCase() == "org.delayos.snip") continue;
    if (w.desktops && w.desktops.length && w.desktops.indexOf(workspace.currentDesktop) < 0) continue;
    var g = w.frameGeometry;
    out.push({x: g.x, y: g.y, w: g.width, h: g.height, caption: String(w.caption)});
}
callDBus("org.delayos.Snip", "/snip", "org.delayos.Snip", "windows", JSON.stringify(out));
"""


class Backend(QObject):
    captured = Signal(str, int, int)        # full-screen frozen image (path, px width, px height)
    captureFailed = Signal(str)
    windowsReady = Signal(str)              # JSON list of {x,y,w,h,caption} (logical px), topmost first
    startOverlay = Signal()                 # second launch asked for a new snip
    autoSaved = Signal(str)                 # publish(): path of the copy under 사진 › 스크린샷, "" if it failed
    _toClipboard = Signal(QImage)           # from the publish thread to the window's thread
    _fullDecoded = Signal(str, QImage)      # from the decode-ahead thread to the window's thread (path, picture)

    def __init__(self, mode):
        super().__init__()
        self.mode = mode
        self._proc = None
        self._n = 0
        self._temps = []                    # our pictures in $XDG_RUNTIME_DIR (screen grabs, crops), oldest first
        self.sink = WindowSink()
        self.sink.got.connect(self.windowsReady)
        self._dbus = False
        self._toClipboard.connect(self._setClipboard)
        self._full = None                   # the grab of _fullPath, decoded ahead for crop() (see _decode_ahead)
        self._fullPath = ""
        self._fullDecoded.connect(self._setFull)
        self._grabbedOnce = False

    @Slot(result=str)
    def startMode(self):
        return self.mode

    # ---------- capture ----------
    @Slot(int)
    def grabScreen(self, delay_ms):
        QTimer.singleShot(max(0, delay_ms), self._grab)

    def _grab(self):
        self._n += 1
        self._full, self._fullPath = None, ""           # a decoded older grab is not needed any more
        path = os.path.join(RUN, "delay-snip-full-%d.png" % self._n)
        self._temps.append(path)
        p = QProcess(self)
        p.finished.connect(lambda code, st: self._grabbed(path, code))
        # spectacle missing, or stuck behind a prompt: the window is hidden for the capture, so it must come back
        p.errorOccurred.connect(lambda e: e == QProcess.FailedToStart and self.captureFailed.emit(tr("화면을 캡처하지 못했어요")))
        QTimer.singleShot(15000, lambda: p.state() != QProcess.NotRunning and p.kill())
        p.start("spectacle", ["-b", "-n", "-f", "-o", path])
        self._proc = p

    def _grabbed(self, path, code):
        # 주의(성능): 이걸 바꾸면 느려져요 — 크기만 필요해서 PNG 머리 부분만 읽어요. 통째로 풀면 캡처 화면이 늦게 떠요.
        # only the size is needed here (the overlay loads the picture itself): reading the header instead of
        # decoding the whole screenshot keeps a full-screen PNG decode off the GUI thread before the overlay shows
        from PySide6.QtGui import QImageReader
        reader = QImageReader(path)
        size = reader.size() if reader.canRead() else None
        if size is None or not size.isValid():
            self.captureFailed.emit(tr("화면을 캡처하지 못했어요"))
            return
        self._fullPath = path
        self.captured.emit(QUrl.fromLocalFile(path).toString(), size.width(), size.height())
        self._grabbedOnce = True
        if self._fullPath == path:              # not taken as the snip already (publish(): --full / 전체 화면)
            self._decode_ahead(path)
        for ms in (1500, 6000, 15000):          # KActivities stores the use a few seconds after spectacle reported it
            QTimer.singleShot(ms, self._forget_temps)

    # 주의(성능): 이걸 바꾸면 느려져요 — 영역을 고르는 동안 스레드에서 화면 그림을 미리 풀어 둬요. 안 그러면 마우스를 뗄 때 PNG를 통째로 다시 풀어요.
    # While the overlay is up (the person is choosing the area) the grab is decoded in a thread and kept for
    # crop(), which used to decode the whole screenshot on the GUI thread at the mouse release. The same
    # file through the same decoder, so the crop has the same pixels. Expected: the full-screen PNG decode
    # (tens of ms, more on a 4K screen) leaves the release -> editor path. The decoded picture (4 bytes a
    # pixel) is held only until crop(), a cancel (dropGrab) or the next grab; a release that comes before
    # the thread has finished decodes the file itself, as before.
    def _decode_ahead(self, path):
        import threading

        def work():
            img = QImage(path)
            try:
                self._fullDecoded.emit(path, img)
            except RuntimeError:            # the app is quitting: the backend is gone
                pass
        threading.Thread(target=work, name="snip-decode").start()

    @Slot(str, QImage)
    def _setFull(self, path, img):
        if path == self._fullPath and not img.isNull():     # still the grab on the overlay
            self._full = img

    @Slot()
    def dropGrab(self):
        """The overlay was cancelled: the grab decoded for crop() is not needed."""
        old = self._fullPath
        self._full, self._fullPath = None, ""
        if old:                         # nor is the file: it would stay in $XDG_RUNTIME_DIR (memory) with every cancelled snip
            try:
                os.unlink(old)
            except OSError:
                pass
            if old in self._temps:
                self._temps.remove(old)

    def _on_quit(self):
        for p in self._temps:           # grabs and crops live in $XDG_RUNTIME_DIR (memory) until the session ends
            try:
                os.unlink(p)
            except OSError:
                pass
        if self._grabbedOnce:
            self._forget_temps(True)
            # the last grab is stored by KActivities a few seconds after it was made, maybe after we are gone:
            # a detached shell removes it once more 8 s from now
            QProcess.startDetached("sh", ["-c", "sleep 8; exec qdbus6 org.kde.ActivityManager /ActivityManager/Resources/Scoring "
                                          "org.kde.ActivityManager.ResourcesScoring.DeleteStatsForResource :any :any \"$1\"",
                                          "sh", os.path.join(RUN, "delay-snip-*")])

    def _forget_temps(self, block=False):
        """spectacle records the picture it writes as a recently used document: our temporary grabs then filled
        Start's 추천 ("delay-snip-full-7.png · rootrun/user/1000") and the recent-files search. Remove them from
        the activity statistics (pattern match, any activity and client); async, nothing waits for it."""
        try:
            from PySide6.QtDBus import QDBusConnection, QDBusMessage
            m = QDBusMessage.createMethodCall("org.kde.ActivityManager", "/ActivityManager/Resources/Scoring",
                                              "org.kde.ActivityManager.ResourcesScoring", "DeleteStatsForResource")
            m.setArguments([":any", ":any", os.path.join(RUN, "delay-snip-*")])
            if block:                   # on quit: the process must not end before the bus has the call
                QDBusConnection.sessionBus().call(m, timeout=300)
            else:
                QDBusConnection.sessionBus().send(m)
        except Exception:
            pass

    @Slot()
    def requestWindows(self):
        # 창 목록은 KWin 스크립트와 D-Bus로 받아요. GUI 스레드에서 돌아서 "창" 모드일 때만 불러요.
        try:
            from PySide6.QtDBus import QDBusConnection, QDBusInterface
            bus = QDBusConnection.sessionBus()
            if not self._dbus:
                bus.registerService("org.delayos.Snip")
                bus.registerObject("/snip", self.sink, QDBusConnection.RegisterOption.ExportAllSlots)
                self._dbus = True
            path = os.path.join(RUN, "delay-snip-kwin.js")
            with open(path, "w") as f:
                f.write(KWIN_SCRIPT)
            scr = QDBusInterface("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", bus)
            scr.call("unloadScript", "delay-snip")
            args = scr.call("loadScript", path, "delay-snip").arguments()
            if args:
                QDBusInterface("org.kde.KWin", "/Scripting/Script%d" % args[0], "org.kde.kwin.Script", bus).call("run")
                QTimer.singleShot(1500, lambda: scr.call("unloadScript", "delay-snip"))
        except Exception as e:  # pragma: no cover
            print("window list unavailable:", e, file=sys.stderr)
            self.windowsReady.emit("[]")

    @Slot(str, float, float, float, float, str, result=str)
    def crop(self, url, x, y, w, h, polygon):
        """Crop the frozen screen (device px). polygon: JSON [[x,y],..] in device px for freeform (outside = transparent)."""
        local = QUrl(url).toLocalFile()
        src = self._full if local == self._fullPath else None      # decoded ahead (see _decode_ahead)
        self._full, self._fullPath = None, ""
        if src is None:
            src = QImage(local)
        rect = QRectF(x, y, w, h).toAlignedRect().intersected(src.rect())
        if rect.isEmpty():
            return ""
        out = src.copy(rect)
        pts = json.loads(polygon) if polygon else []
        if len(pts) > 2:
            masked = QImage(out.size(), QImage.Format.Format_ARGB32_Premultiplied)
            masked.fill(Qt.GlobalColor.transparent)
            p = QPainter(masked)
            p.setRenderHint(QPainter.RenderHint.Antialiasing)
            path = QPainterPath()
            path.addPolygon(QPolygonF([QPointF(a - rect.x(), b - rect.y()) for a, b in pts]))
            p.setClipPath(path)
            p.drawImage(0, 0, out)
            p.end()
            out = masked
        self._n += 1
        path = os.path.join(RUN, "delay-snip-%d.png" % self._n)
        # 주의(성능): 이걸 바꾸면 느려져요 — 편집 창에 넘길 임시 파일은 압축 없이 써요. 압축하면 저장이 몇 배 오래 걸려요.
        # This file only carries the crop to the editor window (the user's copy is written by publish()):
        # stored without compression (quality 100 = zlib level 0), same pixels, a fraction of the time of a
        # compressed PNG while the mouse button has just been released.
        out.save(path, "PNG", 100)
        # the editor shows this crop from now on: earlier grabs and crops are not needed any more (they
        # piled up in $XDG_RUNTIME_DIR, which is memory, until the session ended)
        for p in self._temps:
            try:
                os.unlink(p)
            except OSError:
                pass
        self._temps = [path]
        return QUrl.fromLocalFile(path).toString()

    @Slot(str, result="QVariantList")
    def imageSize(self, url):
        """Pixel size of a picture from its header (the editor used to decode the whole picture for it)."""
        from PySide6.QtGui import QImageReader
        s = QImageReader(QUrl(url).toLocalFile()).size()
        return [s.width(), s.height()] if s.isValid() else [0, 0]

    @Slot(str)
    def publish(self, url):
        """A new snip: to the clipboard and saved under 사진 › 스크린샷, as autoSave() + copy() did, but read and
        written in a thread, so the editor window is on screen before the PNG is encoded. autoSaved(path)
        follows; the clipboard is set in the window's thread."""
        # 주의(성능): 이걸 바꾸면 느려져요 — PNG 저장은 스레드에서 해요. GUI 스레드에서 하면 편집 창이 늦게 떠요.
        import threading
        self._full, self._fullPath = None, ""       # (the whole grab is the snip: no crop() will ask for it)
        keep = QUrl(url).toLocalFile()
        for p in [p for p in self._temps if p != keep]:      # a full-screen snip never goes through crop(): drop the older grabs and crops here
            try:
                os.unlink(p)
            except OSError:
                pass
        self._temps = [p for p in self._temps if p == keep]

        def work():
            img = self._compose(url, "[]", "null")
            if not img.isNull():
                self._toClipboard.emit(img)
            try:
                path = self._auto_path()
                ok = not img.isNull() and img.save(path, "PNG", AUTO_PNG_QUALITY)
            except OSError:             # Pictures folder not writable: the clipboard copy stands
                path, ok = "", False
            self.autoSaved.emit(path if ok else "")
        threading.Thread(target=work, name="snip-publish").start()

    @Slot(QImage)
    def _setClipboard(self, img):
        QGuiApplication.clipboard().setImage(img)

    # ---------- export ----------
    def _compose(self, url, strokes_json, crop_json):
        img = QImage(QUrl(url).toLocalFile()).convertToFormat(QImage.Format.Format_ARGB32_Premultiplied)
        strokes = json.loads(strokes_json or "[]")
        if strokes:
            p = QPainter(img)
            p.setRenderHint(QPainter.RenderHint.Antialiasing)
            for s in strokes:
                pts = s.get("points", [])
                if not pts:
                    continue
                c = QColor(s.get("color", "#4D6BFE"))
                if s.get("tool") == "highlighter":
                    c.setAlphaF(0.4)
                    p.setCompositionMode(QPainter.CompositionMode.CompositionMode_Multiply)
                else:
                    p.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceOver)
                pen = QPen(c, float(s.get("width", 4)))
                pen.setCapStyle(Qt.PenCapStyle.RoundCap if s.get("tool") != "highlighter" else Qt.PenCapStyle.SquareCap)
                pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
                p.setPen(pen)
                path = QPainterPath(QPointF(*pts[0]))
                for q in pts[1:]:
                    path.lineTo(QPointF(*q))
                if len(pts) == 1:
                    path.lineTo(QPointF(pts[0][0] + 0.1, pts[0][1]))
                p.drawPath(path)
            p.end()
        crop = json.loads(crop_json or "null")
        if crop:
            img = img.copy(QRectF(*crop).toAlignedRect())
        return img

    @Slot(str, str, str, result=bool)
    def copy(self, url, strokes, crop):
        img = self._compose(url, strokes, crop)
        if img.isNull():
            return False
        QGuiApplication.clipboard().setImage(img)
        return True

    def _auto_path(self):
        pd = pictures_dir()                               # (read once: user-dirs.dirs was parsed three times here)
        d = os.path.join(pd, "Screenshots")
        name = "Screenshot %Y-%m-%d %H%M%S"             # as delay-screenshot-full (Win+PrtScn): English name ...
        if os.path.basename(pd) in ("사진", "그림"):
            d = os.path.join(pd, "스크린샷")
            name = "스크린샷 %Y-%m-%d %H%M%S"              # ... Korean inside the Korean folders
        os.makedirs(d, exist_ok=True)
        base = time.strftime(name)
        name, n = base + ".png", 1
        while os.path.exists(os.path.join(d, name)):      # two captures in the same second
            n += 1
            name = "%s (%d).png" % (base, n)
        return os.path.join(d, name)

    @Slot(str, str, str, str, result=bool)
    def saveAs(self, url, strokes, crop, dest):
        dest = QUrl(dest).toLocalFile() if dest.startswith("file:") else dest
        return self._compose(url, strokes, crop).save(dest)

    @Slot(result=str)
    def screenshotsFolderLabel(self):
        pd = pictures_dir()
        base = os.path.basename(pd)
        # the shown name of the pictures folder, as in 파일 탐색기 (the same "|"-joined text: 5th name)
        names = tr("내 파일|바탕 화면|문서|다운로드|사진|음악|동영상").split("|")
        label = (names[4] if len(names) == 7 else "사진") if base in ("Pictures", "사진", "그림") else base
        sub = "스크린샷" if base in ("사진", "그림") else "Screenshots"     # the folder _auto_path() writes to
        return label + " › " + sub

    @Slot(result=str)
    def screenshotsUrl(self):
        return QUrl.fromLocalFile(pictures_dir()).toString()

    @Slot(str)
    def openFolder(self, path):
        subprocess.Popen(["xdg-open", os.path.dirname(path)], start_new_session=True)


def main():
    args = sys.argv[1:]
    mode = "app" if "--app" in args else ("full" if "--full" in args else "snip")
    backend = Backend(mode)
    os.environ["DELAY_LEAN"] = "0"      # this app hides and shows its window around every capture (see lean.py)

    def setup(engine, app):
        app.aboutToQuit.connect(backend._on_quit)      # (the backend is made before the application object)
    return run("org.delayos.Snip", os.path.join(HERE, "qml", "Main.qml"), context={"backend": backend},
               single_instance=True, name="캡처 도구", setup=setup)


if __name__ == "__main__":
    sys.exit(main())
