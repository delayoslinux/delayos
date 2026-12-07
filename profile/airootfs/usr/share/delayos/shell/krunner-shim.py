#!/usr/bin/python3
# 하는 일: KRunner 자리에 대신 앉아서, 빈 바탕 화면에서 친 글자를 DelayOS 검색 창(command bar)으로 넘겨요. 1분 쉬면 꺼져요.
# 부르는 곳: D-Bus 세션 버스가 org.kde.krunner 이름으로 시작해요 (usr/local/share/dbus-1/services/org.kde.krunner.service).
"""Stands in for KRunner on the session bus, so that typing on the empty desktop opens the DelayOS command bar.

Plasma's desktop hands what is typed on it to the service org.kde.krunner (Plasma 6.8: the freedesktop
application call ActivateAction("Query", [text typed so far]) on /org/kde/krunner; older versions:
query(text) on /App, one key per call). With the stock service that opened KRunner's own window, and
Enter there ran its first match (a web search in the browser). The session bus starts this program for
that name instead (/usr/local/share/dbus-1/services/org.kde.krunner.service comes before /usr/share),
and it passes the text on to the command bar (`delay-shell query commandbar <text>`, the Win+S bar).

- Keys of the old interface arrive one call each: they are joined (calls less than 0.7 s apart).
- display / toggleDisplay and the freedesktop Activate call (Alt+F2 starts the `krunner` binary, which
  finds the name taken and asks the owner to show itself) open the bar as well.
- Leaves again after a minute without a call; nothing stays resident.
"""
import sys
import time

from PySide6.QtCore import QCoreApplication, QObject, QProcess, QTimer, Slot, ClassInfo
from PySide6.QtDBus import QDBus, QDBusConnection, QDBusMessage

SHELL = "/usr/bin/delay-shell"


def hangul_on():
    try:
        call = QDBusMessage.createMethodCall("org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx.Controller1",
                                             "CurrentInputMethod")
        reply = QDBusConnection.sessionBus().call(call, QDBus.CallMode.Block, 150)
        args = reply.arguments()
        return bool(args) and args[0] == "hangul"
    except Exception:
        return False


class Bar(QObject):
    def __init__(self, idle):
        super().__init__()
        self._idle = idle
        self._text = ""
        self._last = 0.0
        self._proc = None
        self._next = None

    def send(self, *args):
        # One delay-shell at a time, and of the calls that come in meanwhile only the last one: the
        # desktop sends "1", "12", "123" within a few ms, and two programs started together may finish
        # in either order (the bar then showed the older text).
        self._idle.start()
        if self._proc is not None:
            self._next = args
            return
        self._proc = QProcess(self)
        self._proc.finished.connect(self._done)
        self._proc.errorOccurred.connect(self._done)
        self._proc.start(SHELL, list(args))

    def _done(self, *_):
        if self._proc is None:
            return
        self._proc.deleteLater()
        self._proc = None
        if self._next is not None:
            args, self._next = self._next, None
            self.send(*args)

    def text(self, text):
        if text:
            # The desktop's keys are Latin letters even while the Hangul input method is on. Say so, and
            # the bar turns them into Hangul (CommandBar.qml, hangul.js).
            if any("a" <= c.lower() <= "z" for c in text) and hangul_on():
                text = "\x1e" + text
            self.send("query", "commandbar", text)
        else:
            self.send("show", "commandbar")

    def query(self, term):
        now = time.monotonic()
        self._text = (self._text if now - self._last < 0.7 else "") + term
        self._last = now
        self.text(self._text)


@ClassInfo({"D-Bus Interface": "org.kde.krunner.App"})
class KRunnerApp(QObject):
    def __init__(self, bar):
        super().__init__()
        self._bar = bar

    @Slot(str)
    def query(self, term):
        self._bar.query(term)

    @Slot(str, str)
    def querySingleRunner(self, runner, term):
        self._bar.query(term)

    @Slot()
    def display(self):
        self._bar.send("show", "commandbar")

    @Slot(str)
    def displaySingleRunner(self, runner):
        self._bar.send("show", "commandbar")

    @Slot()
    def displayWithClipboardContents(self):
        self._bar.send("show", "commandbar")

    @Slot()
    def toggleDisplay(self):
        self._bar.send("toggle", "commandbar")


@ClassInfo({"D-Bus Interface": "org.freedesktop.Application"})
class FdoApp(QObject):
    def __init__(self, bar):
        super().__init__()
        self._bar = bar

    @Slot("QVariantMap")
    def Activate(self, platform_data):
        self._bar.send("toggle", "commandbar")

    @Slot(str, "QVariantList", "QVariantMap")
    def ActivateAction(self, name, parameter, platform_data):
        if name == "Query" and parameter:
            self._bar.text(str(parameter[0]))
        else:
            self._bar.send("show", "commandbar")

    @Slot("QStringList", "QVariantMap")
    def Open(self, uris, platform_data):
        self._bar.send("show", "commandbar")


def main():
    app = QCoreApplication(sys.argv)
    bus = QDBusConnection.sessionBus()
    idle = QTimer()
    idle.setSingleShot(True)
    idle.setInterval(60000)
    idle.timeout.connect(app.quit)
    bar = Bar(idle)
    krunner, fdo, fdo2 = KRunnerApp(bar), FdoApp(bar), FdoApp(bar)
    opt = QDBusConnection.RegisterOption.ExportAllSlots
    bus.registerObject("/App", krunner, opt)
    bus.registerObject("/org/kde/krunner", fdo, opt)
    bus.registerObject("/MainApplication", fdo2, opt)
    if not bus.registerService("org.kde.krunner"):
        return 1                    # the real KRunner (or another copy of this) has the name
    idle.start()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())