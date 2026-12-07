# 하는 일: PySide6를 미리 불러 둔 파이썬을 켜 두고, 앱을 켤 때 그걸 복제(fork)해서 시작 시간을 줄여요.
# 부르는 곳: /usr/bin의 시작 파일들(prefork.handoff), systemd 임시 유닛 delayos-prefork(prefork.py --serve). delay-perfmode가 이 서버를 꺼요.
"""Pre-started interpreter for the DelayOS apps: an app start without the PySide6 import.

Importing PySide6 (shiboken, QtCore, QtGui, QtQml, QtQuick) is about a third of every app start, and it
is the same work every time. One idle process per session does it once and then waits on a socket;
a launcher (/usr/bin/delay-<app>) asks it to fork, and the fork runs the launcher script with Qt already
loaded. No QGuiApplication exists before the fork (no Wayland connection, no threads), so the child is an
ordinary fresh process: it takes the launcher's environment, working directory, arguments, standard
streams, process name, command line and systemd scope (cgroup).

    import prefork
    if prefork.handoff("/usr/bin/delay-calc"):
        sys.exit(0)             # the app is starting in the fork; this launcher is done

handoff() returns False whenever anything is not as expected (no server, old server after a Qt or
Python update, unusable standard streams): the launcher then starts the app the normal way, and asks
systemd to start the server (transient user unit delayos-prefork, 3 s later) for the next start.
Nothing is started on PCs with less than about 3 GB of RAM, and DELAY_PREFORK=0 turns it off. A launcher
that is the main process of a plain systemd service also starts the app itself (see handoff).

The server:  python3 prefork.py --serve <padding>     (the padding is room for the child's command line)
"""
import os
import sys

_NAME = "delayos-prefork.sock"
_PAD = 2048


def _path():
    rt = os.environ.get("XDG_RUNTIME_DIR")
    return os.path.join(rt, _NAME) if rt else None


def _short_of_memory():
    """Less than 10 % of the RAM available: the resident server (tens of MB) is worth more as free memory."""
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
        return False
    return bool(total) and avail < total // 10


def _potato():
    """The potato hardware tier (docs/ko/hw-tier.md: <= 4.5 GB, <= 2 CPUs or software rendering): no resident
    pre-started interpreter there: on such a PC its resident ~60 MB weigh more than the PySide6 import it
    saves per app start. DELAY_PREFORK=force still uses one. The 최소 performance mode (delay-perfmode) counts as
    potato here: it leaves a flag in $XDG_RUNTIME_DIR while it is on."""
    rt = os.environ.get("XDG_RUNTIME_DIR")
    if rt and os.path.exists(os.path.join(rt, "delay-perfmode-lite")):
        return True
    try:
        with open("/run/delay/hwtier", "rb") as f:
            return f.read(16).strip() == b"potato"
    except OSError:
        return False


# ---------------------------------------------------------------- launcher side
def handoff(script):
    """True: the pre-started interpreter forked and runs `script` with our arguments; the caller exits."""
    if getattr(sys, "_delay_forked", False) or os.environ.get("DELAY_PREFORK") == "0":
        return False
    if _potato() and os.environ.get("DELAY_PREFORK") != "force":
        return False
    path = _path()
    if not path:
        return False
    try:
        with open("/proc/self/cgroup") as f:
            cg = f.read().strip().rpartition("::")[2]
    except OSError:
        cg = ""
    # Started as the main process of a plain systemd service (systemd-run --user --collect delay-notepad,
    # a unit somebody wrote): that service ends, and systemd clears its cgroup, the moment this launcher
    # exits, and it would take the app we moved into it along. Plasma's own app units (app-*.service,
    # which live as long as any process is in them) and scopes are fine. So: start normally there.
    unit = cg.rpartition("/")[2]
    if unit.endswith(".service") and not unit.startswith("app-") and os.environ.get("DELAY_PREFORK") != "force":
        return False
    # 주의(성능): 이걸 바꾸면 느려져요 — 시작 파일은 C 모듈 _socket만 써요. socket.py는 불러오는 데 1ms가 걸려요.
    import _socket              # the C module is all a launcher needs (socket.py costs 1 ms of imports)
    s = _socket.socket(_socket.AF_UNIX, _socket.SOCK_STREAM)
    try:
        s.settimeout(0.5)
        s.connect(path)
    except OSError:
        s.close()
        _start_server()
        return False
    try:
        # 보내는 형식(\0로 구분: 스크립트, 폴더, cgroup, 인자 수, 인자들, 환경 변수). delay-launch.c와 서버 쪽 읽기가 같아야 해요.
        parts = [script, os.getcwd(), cg, str(len(sys.argv))] + sys.argv + ["%s=%s" % kv for kv in os.environ.items()]
        data = "\0".join(parts).encode("utf-8", "surrogateescape")
        fds = b"".join(i.to_bytes(4, sys.byteorder) for i in (0, 1, 2))       # our standard streams go along
        s.sendmsg([len(data).to_bytes(4, "little")], [(_socket.SOL_SOCKET, _socket.SCM_RIGHTS, fds)])
        s.sendall(data)
        s.settimeout(5)         # the server may already have forked the app: waiting longer beats starting it twice
        reply = s.recv(8)
    except (OSError, ValueError):
        return False
    finally:
        s.close()
    if reply == b"ok":
        return True
    if reply == b"old":             # it stopped itself: Qt or Python changed on disk since it started
        _start_server(True)
    return False


def _start_server(old=False):
    """Ask the user's systemd for the server, 3 s from now (not while this app is starting). Detached; quiet
    when the unit already exists."""
    try:
        with open("/proc/meminfo", "rb") as f:
            if int(f.readline().split()[1]) < 3100000:
                return              # little memory: no resident helper
        if _short_of_memory() or _potato():
            return
        if not os.path.exists("/usr/bin/systemd-run"):
            return
        pid = os.fork()
        if pid == 0:
            try:
                os.setsid()
                if os.fork() == 0:
                    fd = os.open("/dev/null", os.O_RDWR)
                    for i in (0, 1, 2):
                        os.dup2(fd, i)
                    # a timer left over from the last server (it stopped itself after an update) would make
                    # systemd-run refuse the unit name: clear it first
                    os.execv("/bin/sh", [
                        "sh", "-c", ''
                        + ('systemctl --user stop delayos-prefork.service 2>/dev/null; ' if old else '') +
                        'systemctl --user stop delayos-prefork.timer 2>/dev/null; '
                        'systemctl --user reset-failed delayos-prefork.service delayos-prefork.timer 2>/dev/null; '
                        'exec systemd-run --user --quiet --collect --unit=delayos-prefork --on-active=3 '
                        '--timer-property=AccuracySec=200ms --property=KillMode=process '
                        '--description="DelayOS app pre-start (PySide6 loaded once)" '
                        '/usr/bin/python3 "$0" --serve "$1"',
                        os.path.abspath(__file__), "x" * _PAD])
            finally:
                os._exit(0)
        os.waitpid(pid, 0)
    except (OSError, ValueError, IndexError):
        pass


# ---------------------------------------------------------------- server side
def _stamp():
    """What must not change under a running server: the files its loaded code came from."""
    out = []
    for p in (sys.executable, __file__, "/usr/lib/libQt6Core.so.6", "/usr/lib/libQt6Qml.so.6", "/usr/lib/libQt6Quick.so.6",
              os.path.join(os.path.dirname(os.__file__), "site-packages", "PySide6", "__init__.py")):
        try:
            st = os.stat(p)
            out.append((st.st_ino, st.st_mtime_ns))
        except OSError:
            out.append(None)
    return out


def _retitle(args, comm):
    """Process name and command line of the launcher, so the app looks the same in 작업 관리자, ps, pgrep -f
    and to ananicy as when it was started directly."""
    try:
        with open("/proc/self/comm", "w") as f:
            f.write(comm[:15])
    except OSError:
        pass
    try:
        import ctypes
        with open("/proc/self/stat", "rb") as f:
            fs = f.read().rsplit(b")", 1)[1].split()
        start, end = int(fs[45]), int(fs[46])          # arg_start, arg_end
        room = end - start
        if room > 16:
            data = b"\0".join(a.encode("utf-8", "surrogateescape") for a in args)[:room - 1]
            ctypes.memmove(start, data + b"\0" * (room - len(data)), room)
    except Exception:
        pass


# 주의(성능): 이걸 바꾸면 느려져요 — 앱이 나중에 쓸 라이브러리를 서버가 미리 열어 둬요. 빼면 앱마다 15~25ms 늦어져요.
# Shared libraries the apps load after their start (Qt platform and QML plugins, the KDE platform theme with
# its ~130 KDE Frameworks libraries, Mesa, image formats): loading and relocating them is 15 to 25 ms of
# every start, so the server loads them once and every fork inherits them. The list is not written down
# here: the server looks at what the apps it forked have mapped a few seconds after their start, loads
# what it does not have yet, and keeps the list in ~/.cache for the next session. Loading a library runs
# its constructors only; if that ever leaves a second thread in this process (forking would then be
# unsafe), preloading is switched off for good and the server starts again without it.
_LIBS = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache"), "delayos", "prefork.libs")
_OFF = "# preloading disabled: a library started a thread"
# a start with other values of these than the server has goes the normal way (fontconfig is initialised here)
_ENVKEYS = ("LANG", "LC_ALL", "LC_CTYPE", "FC_LANG", "FONTCONFIG_FILE", "FONTCONFIG_PATH", "FONTCONFIG_SYSROOT")
_fc = None


def _mapped(pid="self"):
    out = set()
    try:
        with open("/proc/%s/maps" % pid) as f:
            for line in f:
                i = line.find("/")
                if i > 0:
                    p = line[i:].rstrip("\n")
                    if ".so" in p and p.startswith("/usr/lib/") and not p.endswith("(deleted)") \
                            and "nvidia" not in p.lower() and "/python3" not in p:
                        out.add(p)
    except OSError:
        pass
    return out


def _threads():
    try:
        with open("/proc/self/status") as f:
            for line in f:
                if line.startswith("Threads:"):
                    return int(line.split()[1])
    except (OSError, ValueError):
        pass
    return 1


def _load(paths):
    import ctypes
    for p in sorted(paths):
        if os.path.exists(p):
            try:
                ctypes.CDLL(p)
            except OSError:
                pass


def _saved_libs():
    """(preloading allowed, libraries learned in earlier sessions)"""
    try:
        with open(_LIBS) as f:
            lines = f.read().split("\n")
    except OSError:
        return True, set()
    if lines and lines[0].startswith("# preloading disabled"):
        return False, set()
    return True, set(p for p in lines if p.startswith("/usr/lib/"))


def _save_libs(paths, off=False):
    try:
        os.makedirs(os.path.dirname(_LIBS), exist_ok=True)
        with open(_LIBS + ".tmp", "w") as f:
            f.write((_OFF + "\n") if off else "\n".join(sorted(paths)) + "\n")
        os.replace(_LIBS + ".tmp", _LIBS)
    except OSError:
        pass


# 포크는 스레드가 하나일 때만 안전해요. 스레드가 늘어 있으면 서버를 새로 시작해요.
def _single_threaded_or_restart():
    if _threads() > 1:
        _save_libs((), off=True)
        os.execv(sys.executable, [sys.executable] + sys.argv)


def _become(script, cwd, argv, env, fds):
    """In the fork: turn into the launcher that asked. Does not return."""
    import signal
    try:
        for i, fd in enumerate(fds):
            os.dup2(fd, i)
        for fd in fds:
            if fd > 2:
                os.close(fd)
        signal.signal(signal.SIGCHLD, signal.SIG_DFL)
        try:
            os.setsid()             # not in the server's session and process group
        except OSError:
            pass
        try:
            os.chdir(cwd)
        except OSError:
            pass
        os.environ.clear()
        for kv in env:
            k, sep, v = kv.partition("=")
            if sep and k:
                os.environ[k] = v
        _retitle(["/usr/bin/python3", script] + argv[1:], os.path.basename(script))
        if _fc is not None:
            try:
                _fc.FcInitBringUptoDate()       # fonts installed since the server read the font list
            except Exception:
                pass
        sys.argv = [script] + argv[1:]
        sys._delay_forked = True
        with open(script, "rb") as f:
            code = compile(f.read(), script, "exec")
    except BaseException:
        os._exit(127)
    exec(code, {"__name__": "__main__", "__file__": script})
    sys.exit(0)


def serve():
    global _fc
    path = _path()
    if not path:
        return 1
    import gc
    import signal
    import socket
    import time
    import ctypes
    if os.environ.get("DELAY_ARENAS") != "0":
        try:                                    # two malloc arenas instead of one per thread, up to 8 x cores:
            ctypes.CDLL(None).mallopt(-8, 2)    # M_ARENA_MAX; every app started from here inherits it
        except Exception:
            pass
    # 주의(성능): 이걸 바꾸면 느려져요 — 여기서 불러 둔 모듈은 포크한 앱이 다시 불러오지 않아요. 빼면 앱 시작이 그만큼 늦어져요.
    import json  # noqa: F401
    # Standard modules the apps import on their window's thread before the first frame: the thread pool of
    # syskit's bridge (its first sys.call is made from Component.onCompleted; concurrent.futures alone is
    # 5 to 10 ms of imports), subprocess and the helpers the backends use. Pure Python, no threads started.
    import concurrent.futures.thread, subprocess, re, glob, shutil  # noqa: F401,E401
    # module level of 파일 탐색기 (main.py, fileops.py) and 설정's sb modules: datetime, pwd, urllib.parse
    import datetime, pwd, urllib.parse  # noqa: F401,E401
    # the point of this process: what every DelayOS app imports before its window
    from PySide6 import QtCore, QtGui, QtQml, QtQuick  # noqa: F401
    _retitle([sys.executable, os.path.abspath(__file__), "--serve"], "delay-prefork")     # ps without the padding
    preload, libs = _saved_libs()
    if preload:
        _load(libs - _mapped())
        try:
            # the font list (fontconfig reads its caches for every font directory): 10 ms of every start
            _fc = ctypes.CDLL("libfontconfig.so.1")
            _fc.FcInit()
        except (OSError, AttributeError):
            _fc = None
        # (Not done here: warming up QML with a throw-away QCoreApplication + engine. It saves another
        # 10 ms per start, but objects of the second application object then disagree about which thread
        # is the main one, and the syskit apps abort in QQmlEngine. Measured and dropped.)
        _single_threaded_or_restart()
    stamp = _stamp()
    try:
        os.unlink(path)
    except OSError:
        pass
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(path)
    os.chmod(path, 0o600)
    srv.listen(8)
    signal.signal(signal.SIGCHLD, signal.SIG_IGN)       # the apps are not ours to wait for
    # 주의(성능): 이걸 바꾸면 느려져요 — gc.freeze가 없으면 포크한 앱이 메모리 페이지를 더 많이 복사해요.
    gc.collect()
    gc.freeze()                                         # fewer pages copied in the forks
    learned = set()              # launcher scripts whose libraries have been looked at in this session
    watch = None                 # (pid, script, time to look at it)
    while True:
        try:
            srv.settimeout(max(0.05, watch[2] - time.monotonic()) if watch else None)
            conn, _ = srv.accept()
        except TimeoutError:
            # an app we forked has been up for a few seconds: load what it loaded and we do not have
            pid, script, _due = watch
            watch = None
            theirs = _mapped(pid)
            if not theirs:
                continue                    # it is gone already: look at the next start of this app
            learned.add(script)
            new = theirs - _mapped()
            if new:
                _load(new)
                _single_threaded_or_restart()
                libs |= new
                _save_libs(libs)
                gc.freeze()
            continue
        except InterruptedError:
            continue
        fds = []
        try:
            conn.settimeout(1.0)
            head, fds, _flags, _addr = socket.recv_fds(conn, 4, 3)
            if len(head) != 4 or len(fds) != 3:
                raise ValueError
            n = int.from_bytes(head, "little")
            if n > 4 << 20:
                raise ValueError
            buf = b""
            while len(buf) < n:
                chunk = conn.recv(n - len(buf))
                if not chunk:
                    raise ValueError
                buf += chunk
            parts = buf.decode("utf-8", "surrogateescape").split("\0")
            script, cwd, cg, argc = parts[0], parts[1], parts[2], int(parts[3])
            argv, env = parts[4:4 + argc], parts[4 + argc:]
            if not script.startswith("/usr/bin/delay-") or "/" in script[9:] or not argv:
                raise ValueError
            if _stamp() != stamp:
                # Qt, PySide6 or Python was updated: code loaded here no longer matches the files an app
                # would load next. Leave; the launcher starts the app itself and a new server.
                conn.sendall(b"old")
                conn.close()
                srv.close()
                try:
                    os.unlink(path)
                except OSError:
                    pass
                return 0
            envd = dict(kv.partition("=")[::2] for kv in env)
            if any(envd.get(k) != os.environ.get(k) for k in _ENVKEYS):
                conn.sendall(b"no")                     # another locale or font set-up than ours
                raise ValueError
            pid = os.fork()
        except (OSError, ValueError, IndexError):
            for fd in fds:
                try:
                    os.close(fd)
                except OSError:
                    pass
            conn.close()
            continue
        if pid == 0:
            srv.close()
            conn.close()
            _become(script, cwd, argv, env, fds)
        if cg.startswith("/") and ".." not in cg:       # into the scope systemd made for this app start
            try:
                with open("/sys/fs/cgroup" + cg + "/cgroup.procs", "w") as f:
                    f.write(str(pid))
            except OSError:
                pass
        try:
            conn.sendall(b"ok")
        except OSError:
            pass
        for fd in fds:
            os.close(fd)
        conn.close()
        if _short_of_memory():
            # memory is short right now: this was the last app started from here; the server goes away and
            # gives its memory back (a later launcher starts the app the normal way and a new server once
            # memory is available again)
            srv.close()
            try:
                os.unlink(path)
            except OSError:
                pass
            return 0
        if preload and watch is None and script not in learned:
            watch = (pid, script, time.monotonic() + 4.0)


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--serve":
        sys.exit(serve())
    sys.exit("usage: prefork.py --serve [padding]")