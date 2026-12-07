# 하는 일: 최소화됐거나 뒤에 있는 내 앱 창을 KWin에 부탁해서 앞으로 꺼내요.
# 부르는 곳: common/delayapp.py와 syskit/syskit.py의 raiseWindow.
"""Bring this app's window to the front, out of the minimised state, through KWin (round 18, GitHub issue #1).

A second start of a single-instance app (설정 opened again from the desktop menu while it is minimised) hands
its arguments to the running one. That one may only activate its window with an activation token from the
user's launch (instance.py forwards it when there is one). Starts from the shell's own menus run a plain
process and have none, so KWin's focus-stealing prevention left the window minimised. A KWin script (the
user's own session; Task Manager loads one the same way) un-minimises and activates the window whose desktop
file name is this app's. Used only right after a start the user made, never on its own.
"""
import os

SCRIPT = """(function () {
    var want = %s;
    var list = workspace.windowList ? workspace.windowList() : workspace.clientList();
    for (var i = list.length - 1; i >= 0; i--) {
        var w = list[i];
        if (w.desktopFileName !== want || !w.normalWindow) continue;
        if (w.minimized) w.minimized = false;
        workspace.activeWindow = w;
        break;
    }
})();
"""


def _call(path, iface, method, *args):
    from PySide6.QtDBus import QDBusConnection, QDBusMessage
    msg = QDBusMessage.createMethodCall("org.kde.KWin", path, iface, method)
    if args:
        msg.setArguments(list(args))
    return QDBusConnection.sessionBus().call(msg).arguments()


def raise_window(desktop_file_name):
    """True when KWin ran the script. Errors (no KWin: the sway session) are ignored."""
    if not desktop_file_name:
        return False
    import json
    name = "delay-raise-" + desktop_file_name
    path = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), name + ".js")
    try:
        with open(path, "w", encoding="utf-8") as f:
            f.write(SCRIPT % json.dumps(desktop_file_name))
        # 순서가 중요해요. 같은 이름의 예전 스크립트를 내리고(unload), 새로 올리고(load), 실행해요.
        _call("/Scripting", "org.kde.kwin.Scripting", "unloadScript", name)
        r = _call("/Scripting", "org.kde.kwin.Scripting", "loadScript", path, name)
        if not (r and isinstance(r[0], int) and not isinstance(r[0], bool) and r[0] >= 0):
            return False
        # KWin reads the file and runs it after this call returns: the file and the loaded script stay
        # (a few hundred bytes in the runtime folder) and the next raise replaces both
        _call("/Scripting/Script%d" % r[0], "org.kde.kwin.Script", "run")
        return True
    except Exception:
        return False
