# 하는 일: 게임 컨트롤 오버레이와 입력 도우미(delay-gamecontrols-input, gcinput.c) 사이를 이어요.
#   배치(칩)를 도우미가 알아듣는 줄로 바꾸고, 지금 앞에 있는 창이 Android 게임인지 KWin에게서 들어요.
# 부르는 곳: /usr/bin/delay-gamecontrols (QML에서 gcin으로 보여요), qml/GameControls.qml.
#
# The overlay only draws; the helper (root, pkexec, org.delayos.gamecontrols.policy) turns keys and the mouse
# into touches. It is started with the first layout that has controls and lives as long as its stdin pipe, which
# is this process: closing the overlay (or a crash) ends it and releases every grab.
import json
import os
import subprocess
import threading

from PySide6.QtCore import QObject, Signal, Slot, ClassInfo, QCoreApplication
from PySide6.QtDBus import QDBusConnection

HELPER = "/usr/lib/delayos/delay-gamecontrols-input"
SERVICE = "org.delayos.GameControls"

# key names the editor stores (GameControls.qml keyName) -> evdev codes (US layout positions)
_KEYS = {"SPACE": 57, "SHIFT": 42, "CTRL": 29, "TAB": 15, "CLICK": 0x110, "RIGHT CLICK": 0x111, "MIDDLE": 0x112,
         "WHEEL UP": 0x1000, "WHEEL DOWN": 0x1001, "F11": 87, "F12": 88}
for _i, _c in enumerate("QWERTYUIOP"):
    _KEYS[_c] = 16 + _i
for _i, _c in enumerate("ASDFGHJKL"):
    _KEYS[_c] = 30 + _i
for _i, _c in enumerate("ZXCVBNM"):
    _KEYS[_c] = 44 + _i
for _i, _c in enumerate("1234567890"):
    _KEYS[_c] = 2 + _i
for _i, _c in enumerate("!@#$%^&*()"):
    _KEYS[_c] = 2 + _i
for _i in range(10):
    _KEYS["F%d" % (_i + 1)] = 59 + _i
_KEYS.update({"-": 12, "_": 12, "=": 13, "+": 13, "[": 26, "{": 26, "]": 27, "}": 27, ";": 39, ":": 39, "'": 40,
              '"': 40, "`": 41, "~": 41, "\\": 43, "|": 43, ",": 51, "<": 51, ".": 52, ">": 52, "/": 53, "?": 53})
# 한글 자판(두벌식)으로 눌러 저장된 배치: 같은 자리의 영문 키
for _j, _c in zip("ㅂㅈㄷㄱㅅㅛㅕㅑㅐㅔㅁㄴㅇㄹㅎㅗㅓㅏㅣㅋㅌㅊㅍㅠㅜㅡㅃㅉㄸㄲㅆㅒㅖ", "QWERTYUIOPASDFGHJKLZXCVBNMQWERTOP"):
    _KEYS[_j] = _KEYS[_c]


def code(name):
    return _KEYS.get((name or "").strip().upper(), 0)


def commands(layout, area, speed):
    """Layout (normalised to the game area) -> helper lines in screen px."""
    ax, ay, aw, ah = area
    out = ["clear"]
    has_aim = False
    for c in layout.get("controls", []):
        try:
            x, y = round(ax + float(c["x"]) * aw), round(ay + float(c["y"]) * ah)
            r = round(float(c.get("r") or 0) * ah)
            t = c.get("type")
            if t == "joystick":
                k = [code(n) for n in (c.get("keys") or [])[:4]]
                if len(k) == 4 and any(k):
                    out.append("stick %d %d %d %d %d %d %d" % (*k, x, y, max(r, 8)))
            elif t == "aim":
                has_aim = True
                out.append("aim %d %d %d" % (x, y, max(r, 8)))
            elif t in ("tap", "repeat", "swipe") and code(c.get("key")):
                out.append("%s %d %d %d" % (t, code(c.get("key")), x, y))
        except (KeyError, TypeError, ValueError):
            continue
    out.append("speed %.3f" % speed)
    out.append("capture %d" % has_aim)
    return out, len(out) > 3


@ClassInfo({"D-Bus Interface": SERVICE})
class Injector(QObject):
    activeGame = Signal(str)        # package of the Android window that became active, "" for any other window

    def __init__(self):
        super().__init__()
        self._p = None
        self._lock = threading.Lock()
        self._game = False
        self._mapped = False
        self._screen = ""
        self._touch = ""
        self._failed = False

    # ---- KWin tells us the active window (androidback.OVERLAY_JS) ----
    @Slot()
    def start(self):
        bus = QDBusConnection.sessionBus()
        if bus.isConnected() and bus.registerService(SERVICE):
            bus.registerObject("/gc", self, QDBusConnection.ExportAllSlots)
        app = QCoreApplication.instance()
        if app:
            app.aboutToQuit.connect(self.stop)

    @Slot(str)
    def active(self, cls):
        cls = cls or ""
        self._game = cls.lower().startswith("waydroid")
        self._send(["active %d" % (self._game and self._mapped)])
        self.activeGame.emit(cls[9:] if cls.startswith("waydroid.") else "")

    # ---- the overlay hands over the layout and the settings ----
    @Slot(str, str, float, float, float, float, float, float, str, bool)
    def apply(self, layout, cfg, ax, ay, aw, ah, sw, sh, screen, editing):
        try:
            layout, cfg = json.loads(layout or "{}"), json.loads(cfg or "{}")
        except ValueError:
            layout, cfg = {}, {}
        on = cfg.get("enabled", True) is not False and not editing
        try:
            speed = 0.25 + 2.0 * min(1.0, max(0.0, float(cfg.get("aimSpeed", 0.45))))
        except (TypeError, ValueError):
            speed = 1.15
        lines, any_ = commands(layout if on else {}, (ax, ay, aw, ah), speed)
        self._mapped = any_
        if not any_ and self._p is None:
            return                      # nothing to send: no root helper for an empty layout
        self._screen = screen
        self._send(["screen %d %d" % (round(sw), round(sh))] + lines + ["active %d" % (self._game and any_)])

    @Slot()
    def stop(self):
        with self._lock:
            p, self._p = self._p, None
        if p:
            try:
                p.stdin.close()         # the helper's end: releases the grabs, removes its devices
                p.wait(1)
            except Exception:
                pass
        subprocess.run(["busctl", "--user", "call", "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting",
                        "unloadScript", "s", "delay-gamecontrols"], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=3, check=False)

    # ---- helper process ----
    def _send(self, lines):
        with self._lock:
            if self._p is None:
                if self._failed or not self._mapped or not os.access(HELPER, os.X_OK):
                    return
                try:
                    self._p = subprocess.Popen(["pkexec", HELPER], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                               stderr=subprocess.DEVNULL, bufsize=0, close_fds=True)
                except OSError:
                    self._failed = True
                    return
                threading.Thread(target=self._read, args=(self._p,), daemon=True).start()
            try:
                self._p.stdin.write(("\n".join(lines) + "\n").encode())
            except (BrokenPipeError, OSError, ValueError):
                self._p = None
                self._failed = True     # refused or gone: the overlay keeps drawing, no new prompt every activation

    def _read(self, p):
        for raw in p.stdout:
            line = raw.decode(errors="replace").strip()
            if line.startswith("touch ") and self._screen:
                # the touchscreen belongs to the screen the overlay covers (KWin maps it to one output)
                self._touch = line[6:]
                subprocess.run(["busctl", "--user", "set-property", "org.kde.KWin",
                                "/org/kde/KWin/InputDevice/" + self._touch, "org.kde.KWin.InputDevice",
                                "outputName", "s", self._screen], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=3, check=False)
        with self._lock:
            if self._p is p:
                self._p = None
                self._failed = p.wait() != 0     # 126/127: pkexec refused; a clean end is the overlay closing
