# 하는 일: 창이 안 보일 때(최소화, 다른 데스크톱) 앱이 메모리와 CPU를 덜 쓰게 해요. 다시 보이면 원래대로 돌려요.
# 부르는 곳: common/delayapp.py의 run, syskit/syskit.py의 run_app.
"""What an app does while nobody can see its window (minimised, other desktop).

    import lean
    lean.attach(app, engine, listeners=[backend.windowExposed])     # after engine.load()

Qt tells us when a window's scene graph stops rendering: the window is no longer exposed (a window that
is merely covered by another one stays exposed). From that one signal, with nothing polled:

1. Every listener is called with False at once, and with True just before the first frame after the
   window is back (작업 관리자 stops and restarts its sampling with it).

2. Three seconds later, if the window still is not exposed, memory is given back:
   - always: Python garbage and the free part of the C heap (costs nothing when the window returns);
   - only when memory is short: the OpenGL context and Qt Quick's scene graph (textures, glyph caches,
     geometry) and unused QML components, 16 to 26 MB per app. Qt builds them again when the window
     comes back, so its first frame then takes 20 to 30 ms instead of 1 ms. "Short" is: a PC with less
     than 8 GB, or at that moment less than 15 % of the memory available, or the kernel reporting
     memory pressure (/proc/pressure/memory, "some" over the last 10 s above 1 %).

DELAY_LEAN=0: never give memory back. DELAY_LEAN=1: always give back the graphics memory too.
DELAY_LEAN_SMALL_KB=<kB> moves the 8 GB line (for tests on a small machine).
"""
import os

SMALL_KB = 7600000          # what an "8 GB" PC reports is a little less than 8 GB
LOW_AVAILABLE = 0.15
PRESSURE_SOME_AVG10 = 1.0


def _meminfo():
    total = avail = 0
    try:
        with open("/proc/meminfo", "rb") as f:
            for line in f:
                if line.startswith(b"MemTotal:"):
                    total = int(line.split()[1])
                elif line.startswith(b"MemAvailable:"):
                    avail = int(line.split()[1])
                    break
    except (OSError, ValueError, IndexError):
        pass
    return total, avail


def short_of_memory():
    mode = os.environ.get("DELAY_LEAN")
    if mode == "1":
        return True
    total, avail = _meminfo()
    if not total:
        return False
    try:
        small = int(os.environ.get("DELAY_LEAN_SMALL_KB", SMALL_KB))
    except ValueError:
        small = SMALL_KB
    if total < small or avail < total * LOW_AVAILABLE:
        return True
    try:
        with open("/proc/pressure/memory", "rb") as f:
            for line in f:
                if line.startswith(b"some"):
                    return float(line.split(b"avg10=")[1].split()[0]) > PRESSURE_SOME_AVG10
    except (OSError, ValueError, IndexError):
        pass
    return False


def attach(app, engine, listeners=()):
    listeners = list(listeners)
    trim = os.environ.get("DELAY_LEAN") != "0"
    if not trim and not listeners:
        return
    try:
        from PySide6.QtCore import QObject, QTimer, Qt, Slot
        import PySide6.QtQuick  # noqa: F401  (the windows are QQuickWindows only with this loaded)
    except ImportError:
        return
    wins = [o for o in engine.rootObjects() if hasattr(o, "setPersistentSceneGraph")]
    if not wins:
        return
    debug = bool(os.environ.get("DELAY_LEAN_DEBUG"))

    def say(*a):
        if debug:
            import sys
            print("lean:", *a, file=sys.stderr)

    class Lean(QObject):
        def __init__(self):
            super().__init__(app)
            self.timer = QTimer(self)
            self.timer.setSingleShot(True)
            self.timer.setInterval(3000)
            self.timer.timeout.connect(self.release)
            self.lost = False               # the scene graph was destroyed
            self.away = False               # no window is exposed
            self.unpersist = False

        def tell(self, exposed):
            for fn in listeners:
                try:
                    fn(exposed)
                except Exception:
                    pass

        @Slot()
        def stopped(self):                  # queued from the render thread: a window stopped rendering
            try:
                if self.away or any(w.isVisible() and w.isExposed() for w in wins):
                    return
                self.away = True
                for w in wins:
                    w.afterAnimating.connect(self.back)     # GUI thread, before the next frame is built
            except RuntimeError:
                return
            self.tell(False)
            if trim:
                self.timer.start()
            say("not exposed")

        @Slot()
        def back(self):
            if not self.away:
                return
            self.away = False
            self.timer.stop()
            for w in wins:
                try:
                    w.afterAnimating.disconnect(self.back)
                except (RuntimeError, TypeError):
                    pass
            self.tell(True)
            say("exposed")

        @Slot()
        def invalidated(self):              # queued from the render thread: the scene graph is gone
            self.lost = True

        @Slot()
        def started(self):                  # queued from the render thread: the scene graph is back
            if not self.lost:
                return
            self.lost = False
            # 화면을 다시 만들면 선 아이콘(Shapes)이 비어 보여요. dashOffset을 건드려 다시 그리게 해요.
            # Qt Quick Shapes (every line icon) come back empty after the scene graph is rebuilt unless
            # one of their paths is marked changed; dashOffset is the one property nothing binds to.
            n = 0
            try:
                for w in wins:
                    if self.unpersist:
                        w.setPersistentGraphics(True)
                        w.setPersistentSceneGraph(True)
                    todo = [w.contentItem()]
                    while todo:
                        it = todo.pop()
                        todo.extend(it.childItems())
                        if not it.metaObject().className().startswith("QQuickShape"):
                            continue
                        for sp in it.children():
                            if sp.metaObject().className().startswith("QQuickShapePath"):
                                d = sp.property("dashOffset")
                                sp.setProperty("dashOffset", d + 1.0)
                                sp.setProperty("dashOffset", d)
                                n += 1
            except RuntimeError:            # a window that is being closed
                pass
            self.unpersist = False
            say("scene graph back,", n, "shape paths refreshed")

        @Slot()
        def release(self):
            try:
                if not self.away or any(w.isVisible() and w.isExposed() for w in wins):
                    return
                # 주의(성능): 이걸 바꾸면 느려져요 — 메모리가 모자랄 때만 그래픽 자원까지 내려놓아요. 늘 내려놓으면 창이 돌아올 때 20~30ms 늦어져요.
                full = short_of_memory()
                if full:
                    self.unpersist = True
                    for w in wins:
                        w.setPersistentGraphics(False)
                        w.setPersistentSceneGraph(False)
                        w.releaseResources()
                    engine.trimComponentCache()
                    engine.collectGarbage()
            except RuntimeError:
                return
            import gc
            gc.collect()
            try:
                import ctypes
                ctypes.CDLL(None).malloc_trim(0)
            except Exception:
                pass
            say("released", "graphics and heap" if full else "heap only")

    lean = Lean()
    for w in wins:
        # 이 신호는 그리기 스레드에서 와요. QueuedConnection이라야 파이썬 코드가 GUI 스레드에서 돌아요.
        w.sceneGraphAboutToStop.connect(lean.stopped, Qt.QueuedConnection)
        w.sceneGraphInvalidated.connect(lean.invalidated, Qt.QueuedConnection)
        w.sceneGraphInitialized.connect(lean.started, Qt.QueuedConnection)
    app._delay_lean = lean
