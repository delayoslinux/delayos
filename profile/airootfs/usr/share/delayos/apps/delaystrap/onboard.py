#!/usr/bin/python3
# 하는 일: Sober를 처음 켤 때 나오는 약관·설정 창의 [Continue]를 대신 눌러 주고, Roblox 내려받기가 끝나면 알려요.
# 부르는 곳: DelayStrap 창(qml/main.qml)이 [동의하고 계속]을 누른 뒤 sys.spawn("sober-setup")으로 실행해요.
#           main.qml은 플레이 전에 onboard.need, 취소할 때 onboard.cancel을 불러요.
"""Guided first start of Sober (12-11).

Sober's first start shows its own window: a terms page with [Continue], an options page with [Continue],
then "Installing Roblox" (it downloads the Roblox APKs itself) and it starts Roblox. DelayStrap asks for the
agreement once in its own dialog (qml/SetupConsent.qml, with the link to Sober's terms) and then this script
  1. starts the accessibility bus for the time of the setup (DelayOS keeps it off: at-spi-dbus-bus drop-in),
  2. keeps Sober's window off the screen with a KWin script (nothing is drawn over it; it is only minimised),
  3. presses the [Continue] buttons through AT-SPI,
  4. follows the APK files and tells the window how far the download is,
  5. closes Sober when the APKs are complete and applies DelayStrap's first-run preset, so the first real
     start already has it (before: the preset only reached the second start).
Whenever something is not as expected (no accessibility bus, another page, the terms text changed since the
agreement, a download that stands still) Sober's own window is shown and the person finishes there.

Lines on stdout for the window:  EV <tab> stage <tab> percent(-1 = not known) <tab> text
Exit code 0: Roblox is downloaded.  1: failed (an EV error line said why).  2: stopped by the person.
"""
import glob
import os
import signal
import subprocess
import sys
import time

if "/usr/share/delayos/apps/common" not in sys.path:
    sys.path.append("/usr/share/delayos/apps/common")
try:                                     # texts the window shows (qml/main.qml setupEvent) in the session language
    from i18n import tr
except ImportError:
    def tr(text):
        return text

APP = "org.vinegarhq.Sober"
VAR = os.path.expanduser("~/.var/app/" + APP)
PKG_GLOB = os.path.join(VAR, "data/sober/packages/*/com.roblox.client")
RUN = os.environ.get("XDG_RUNTIME_DIR") or "/tmp"
PIDFILE = os.path.join(RUN, "delaystrap-setup.pid")
HIDE_JS = os.path.join(RUN, "delaystrap-setup-hide.js")
SHOW_JS = os.path.join(RUN, "delaystrap-setup-show.js")
STATE = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.expanduser("~/.local/state"), "delayos/delaystrap")
TERMS = os.path.join(STATE, "sober-terms")          # the terms line the person agreed to (Sober names its date there)

_JS = """function f(w) {
    if (!w || w.resourceClass != "%s") return;
    w.skipTaskbar = %s; w.skipSwitcher = %s; w.skipPager = %s; w.minimized = %s;
}
var l = workspace.windowList();
for (var i = 0; i < l.length; i++) f(l[i]);
%s
"""


# ---- called from the window (sys.call) ---------------------------------------------------------------
def _apks():
    out = []
    for d in glob.glob(PKG_GLOB):
        out += glob.glob(os.path.join(d, "*.apk"))
    return out


def _zip_done(path):
    """An APK is a ZIP: a finished one has the end-of-central-directory record in its last 64 KiB."""
    try:
        with open(path, "rb") as f:
            f.seek(0, 2)
            n = f.tell()
            if n < 22:
                return False
            f.seek(max(0, n - 65557))
            return b"PK\x05\x06" in f.read()
    except OSError:
        return False


def _ready():
    a = _apks()
    return any(os.path.basename(p) == "base.apk" for p in a) and all(_zip_done(p) for p in a)


def need():
    """Before 플레이: True while Roblox has not been downloaded by Sober yet."""
    return {"need": not _ready()}


def cancel():
    try:
        with open(PIDFILE) as f:
            pid = int(f.read().strip())
        with open("/proc/%d/cmdline" % pid, "rb") as f:
            if b"onboard.py" not in f.read():
                return {"ok": False}
        os.kill(pid, signal.SIGTERM)
        return {"ok": True}
    except (OSError, ValueError):
        return {"ok": False}


# ---- the setup itself (python3 onboard.py --agreed) ---------------------------------------------------
def ev(stage, pct=-1, text=""):
    print("EV\t%s\t%s\t%s" % (stage, pct, text.replace("\t", " ").replace("\n", " ")), flush=True)


def _dbg(what, e):
    if os.environ.get("DELAYSTRAP_SETUP_DEBUG"):
        print("DBG", what, repr(e), file=sys.stderr, flush=True)


class Setup:
    def __init__(self):
        self.sober = None
        self.a11y = None
        self.hidden = False
        self.kwin = None

    # -- KWin: keep Sober's window off the screen / bring it back
    def _kwin_run(self, path, name, hide):
        try:
            from gi.repository import Gio, GLib
            if self.kwin is None:
                self.kwin = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            b = "true" if hide else "false"
            tail = "workspace.windowAdded.connect(f);" if hide else ""
            with open(path, "w") as f:
                f.write(_JS % (APP, b, b, b, b, tail))

            def c(obj, iface, method, args=None, ret=None):
                return self.kwin.call_sync("org.kde.KWin", obj, iface, method, args, ret, Gio.DBusCallFlags.NONE, 3000, None)
            c("/Scripting", "org.kde.kwin.Scripting", "unloadScript", GLib.Variant("(s)", (name,)))
            n = c("/Scripting", "org.kde.kwin.Scripting", "loadScript", GLib.Variant("(ss)", (path, name)),
                  GLib.VariantType("(i)")).unpack()[0]
            c("/Scripting/Script%d" % n, "org.kde.kwin.Script", "run")
            return True
        except Exception as e:
            _dbg("kwin", e)
            return False

    def hide(self):
        self.hidden = self._kwin_run(HIDE_JS, "delaystrap-setup", True)
        return self.hidden

    def show(self):
        """Sober's own window, for the person to finish in. The hide script goes first (it would catch new windows)."""
        try:
            from gi.repository import Gio, GLib
            if self.kwin is not None:
                self.kwin.call_sync("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript",
                                    GLib.Variant("(s)", ("delaystrap-setup",)), None, Gio.DBusCallFlags.NONE, 3000, None)
        except Exception:
            pass
        if self.hidden:
            self._kwin_run(SHOW_JS, "delaystrap-setup-show", False)
            try:
                from gi.repository import Gio, GLib
                self.kwin.call_sync("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript",
                                    GLib.Variant("(s)", ("delaystrap-setup-show",)), None, Gio.DBusCallFlags.NONE, 3000, None)
            except Exception:
                pass
        self.hidden = False

    # -- accessibility bus: DelayOS does not start it by itself
    def start_a11y(self):
        try:
            from gi.repository import Gio, GLib
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            r = bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
                              GLib.Variant("(s)", ("org.a11y.Bus",)), GLib.VariantType("(b)"), Gio.DBusCallFlags.NONE, 3000, None)
            if r.unpack()[0]:
                return True
        except Exception:
            return False
        exe = "/usr/lib/at-spi-bus-launcher"
        if not os.access(exe, os.X_OK):
            return False
        self.a11y = subprocess.Popen([exe, "--launch-immediately"], stdin=subprocess.DEVNULL,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        for _ in range(30):
            time.sleep(0.1)
            try:
                if bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
                                 GLib.Variant("(s)", ("org.a11y.Bus",)), GLib.VariantType("(b)"), Gio.DBusCallFlags.NONE,
                                 1000, None).unpack()[0]:
                    return True
            except Exception:
                pass
        return False

    def cleanup(self, kill_sober):
        if kill_sober:
            subprocess.run(["flatpak", "kill", APP], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if self.sober is not None:
                try:
                    self.sober.wait(timeout=5)
                except Exception:
                    pass
        try:
            from gi.repository import Gio, GLib
            if self.kwin is not None:
                for n in ("delaystrap-setup", "delaystrap-setup-show"):
                    self.kwin.call_sync("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript",
                                        GLib.Variant("(s)", (n,)), None, Gio.DBusCallFlags.NONE, 3000, None)
        except Exception:
            pass
        if self.a11y is not None:
            try:
                os.killpg(self.a11y.pid, signal.SIGTERM)
            except OSError:
                pass
            # the registry daemon is started by the accessibility bus itself and outlives the launcher (one was left
            # per run); the bus was off before this script, so every one of this user's is ours
            subprocess.run(["pkill", "-U", str(os.getuid()), "-f", "^/usr/lib/at-spi2-registryd"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for p in (HIDE_JS, SHOW_JS, PIDFILE):
            try:
                os.unlink(p)
            except OSError:
                pass


def _walk(o, depth=0):
    if o is None or depth > 30:
        return
    yield o
    try:
        n = o.get_child_count()
    except Exception:
        return
    for i in range(n):
        try:
            c = o.get_child_at_index(i)
        except Exception:
            c = None
        yield from _walk(c, depth + 1)


def _page(Atspi):
    """What Sober's window shows: (found, continue button or None, terms line, installing page)."""
    desk = Atspi.get_desktop(0)
    app = None
    try:
        for i in range(desk.get_child_count()):
            a = desk.get_child_at_index(i)
            if a is not None and "sober" in (a.get_name() or "").lower():
                app = a
                break
    except Exception:
        return False, None, "", False
    if app is None:
        return False, None, "", False
    button, terms, installing = None, "", False
    for o in _walk(app):
        try:
            role, name = o.get_role_name(), o.get_name() or ""
            if not name:
                continue
            if role == "button" and name == "Continue":
                st = o.get_state_set()
                # GTK 4 sets neither ENABLED on its buttons nor (while minimised) reliably SHOWING: visible is the test
                if st.contains(Atspi.StateType.VISIBLE):
                    button = o
            elif role == "list item" and name.startswith("Privacy and Terms"):
                terms = name
            elif name.startswith("Installing Roblox"):
                installing = True
        except Exception:
            continue
    return True, button, terms, installing


def run():
    s = Setup()
    stopped = []

    def on_term(*_):
        stopped.append(1)
    signal.signal(signal.SIGTERM, on_term)
    signal.signal(signal.SIGINT, on_term)
    os.makedirs(STATE, exist_ok=True)
    with open(PIDFILE, "w") as f:
        f.write(str(os.getpid()))

    def fail(text):
        s.cleanup(True)
        ev("error", -1, text)
        return 1

    if _ready():
        s.cleanup(False)
        return 0
    ev("terms")
    Atspi = None
    try:
        import gi
        gi.require_version("Atspi", "2.0")
        if s.start_a11y():
            from gi.repository import Atspi
    except Exception as e:
        _dbg("atspi", e)
        Atspi = None
    subprocess.run(["flatpak", "kill", APP], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for p in _apks():                       # a half download from an earlier try: Sober starts it again
        if not _zip_done(p):
            try:
                os.unlink(p)
            except OSError:
                pass
    assist = Atspi is not None and s.hide()
    try:
        s.sober = subprocess.Popen(["flatpak", "run", APP], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL, start_new_session=True)
    except OSError:
        return fail(tr("Sober를 시작하지 못했습니다"))
    if not assist:
        s.show()
        ev("manual")

    try:
        with open(TERMS) as f:
            agreed = f.read().strip()
    except OSError:
        agreed = ""
    t0 = time.monotonic()
    seen = 0.0            # when Sober's window was first found
    presses = 0
    last_press = 0.0
    size = -1
    moved = time.monotonic()
    while True:
        if stopped:
            s.cleanup(True)
            return 2
        now = time.monotonic()
        apks = _apks()
        total = 0
        for p in apks:
            try:
                total += os.path.getsize(p)
            except OSError:
                pass
        if total != size:
            size, moved = total, now
        if apks:
            if _ready() and now - moved > 1.5:
                break
            ev("manual" if not assist else "download", -1, tr("Roblox를 내려받는 중…") + " %dMB" % (total >> 20))
        if s.sober.poll() is not None and not apks:
            # closed before the download began: by the person (Sober's own window), or it could not start
            s.cleanup(False)
            if assist:
                ev("error", -1, tr("Sober가 설정 도중 꺼졌습니다. 다시 시도하세요."))
                return 1
            return 2
        if s.sober.poll() is not None and apks and not _ready():
            return fail(tr("Roblox 내려받기가 끝나기 전에 Sober가 꺼졌습니다. 인터넷 연결을 확인한 뒤 다시 시도하세요."))
        if assist:
            found, button, terms, installing = _page(Atspi)
            _dbg("page", (found, button is not None, terms, installing, presses))
            if found and not seen:
                seen = now
            why = ""
            if not found and not apks and now - t0 > 25:
                why = "window"
            elif terms and agreed and terms != agreed and presses == 0:
                why = "terms"              # Sober's terms changed since the agreement: the person reads them there
            elif found and not apks and not installing and button is None and now - seen > 45:
                why = "page"
            elif presses >= 6 and not apks and not installing and now - last_press > 20:
                why = "page"
            elif apks and now - moved > 90:
                why = "stall"
            if why:
                assist = False
                s.show()
                ev("manual")
            elif button is not None and not apks and now - last_press > 1.2:
                if terms and not agreed:
                    try:
                        with open(TERMS, "w") as f:
                            f.write(terms + "\n")
                    except OSError:
                        pass
                    agreed = terms
                try:
                    button.get_action_iface().do_action(0)
                except Exception:
                    pass
                presses += 1
                last_press = now
        time.sleep(0.5)

    # the APKs are complete: Sober would start Roblox now; it is closed, and DelayStrap starts Roblox its own way
    ev("configure")
    s.cleanup(True)
    try:
        sys.path[:0] = ["/usr/share/delayos/apps/syskit", os.path.dirname(os.path.abspath(__file__))]
        import dsback
        dsback.first_run()
    except Exception:
        pass
    ev("start")
    return 0


if __name__ == "__main__":
    if "--agreed" not in sys.argv:
        print("usage: onboard.py --agreed   (DelayStrap's window runs this after the person agreed)", file=sys.stderr)
        sys.exit(64)
    sys.exit(run())
