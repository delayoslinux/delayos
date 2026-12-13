# 하는 일: Android(Waydroid)를 필요할 때만 켜고, 앱 실행·설치·제거를 하고, 마지막 창이 닫히면 꺼요.
# 부르는 곳: /usr/bin/delay-android-app (androidctl.main), 그리고 같은 폴더의 androidback.py가 import해요.
"""On-demand Android (Waydroid) for DelayOS: nothing runs until an Android app is opened.

Used by /usr/bin/delay-android-app (desktop entries, .apk double-click, F-Droid) and by androidback.py (the
"Android 앱" window). Standard library only: no Qt, no D-Bus bindings.

Life cycle (docs/ko/android-linux-apps.md)
  idle        no container, no session, no process: 0 MB. The Android apps keep their desktop entries
              (~/.local/share/applications/waydroid.<package>.desktop, written by Waydroid and then
              rewritten by sync_entries()), so the Start menu shows them while Android is off.
  launch      systemctl start waydroid-container (polkit rule: active local users may), waydroid session
              start, wait for boot, waydroid app launch <package>. Every app gets its own window
              (persist.waydroid.multi_windows), its title and icon come from Android, the task manager
              matches the window (app id waydroid.<package>) to the desktop entry.
  supervise   a short-lived process, one at a time (flock): every 2 s it asks KWin how many Android windows
              are open. When the last one has been closed for GRACE seconds it stops session and container.
              It exits with them, so there is no resident daemon.
"""
import fcntl
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import time

if "/usr/share/delayos/apps/common" not in sys.path:
    sys.path.append("/usr/share/delayos/apps/common")
from i18n import tr     # noqa: E402

HOME = os.path.expanduser("~")
RUN = os.environ.get("XDG_RUNTIME_DIR") or "/tmp"
APPS = os.path.join(HOME, ".local/share/applications")
WDATA = os.path.join(HOME, ".local/share/waydroid/data")
ICONS = os.path.join(WDATA, "icons")
CONF = os.path.join(HOME, ".config/delayos/android.json")
CACHE = os.path.join(HOME, ".cache/delayos/android")
IMAGES = "/var/lib/waydroid/images"
SERVICE = "waydroid-container.service"
CLI = "delay-android-app"
GRACE = 12          # seconds the last window may be gone before Android stops (reopening another app is quick)
FIRST_WINDOW = 150  # seconds a launch waits for its first window before Android is given up on
AFTER_JOB = 20      # seconds Android stays up after an install or removal when no window is open


def _locale():
    """Android's language = the session's (ko_KR.UTF-8 -> ko-KR); English when the session has none Android reads."""
    for k in ("LC_ALL", "LC_MESSAGES", "LANG"):
        v = (os.environ.get(k) or "").split(".")[0].split("@")[0]
        if re.fullmatch(r"[a-z]{2,3}_[A-Z]{2}", v):
            return v.replace("_", "-")
    return "en-US"


LOCALE = _locale()
PROPS = (("persist.waydroid.multi_windows", "true"), ("persist.waydroid.cursor_on_subsurface", "true"),
         ("persist.waydroid.width_padding", "0"), ("persist.sys.locale", LOCALE))
FDROID_APK = "https://f-droid.org/F-Droid.apk"
FDROID_API = "https://f-droid.org/api/v1/packages/"
FDROID_REPO = "https://f-droid.org/repo/"
FDROID_PKG = "org.fdroid.fdroid"
FDROID_KEY = "37D2C98789D8311948394E3E41E7044E1DBA2E89"     # F-Droid release key (signs F-Droid.apk.asc)
# that key, shipped with DelayOS (keys.openpgp.org, fingerprint checked when it was added): no key server at install time
FDROID_KEYFILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fdroid-release-key.asc")


def say(pct, text):
    """Progress line understood by the Android window and the Store (@@ percent text)."""
    print("@@ %d %s" % (pct, text), flush=True)


def run(cmd, timeout=30, **kw):
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout, **kw)
        return p.returncode, p.stdout
    except Exception as e:      # missing binary, timeout
        return 127, str(e)


def notify(title, body="", icon="delayos-android"):
    try:
        subprocess.Popen(["notify-send", "-a", tr("Android 앱"), "-i", icon, title, body], stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True)
    except OSError:
        pass


def config():
    try:
        with open(CONF, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {}


def set_config(key, value):
    c = config()
    c[key] = value
    os.makedirs(os.path.dirname(CONF), exist_ok=True)
    with open(CONF, "w", encoding="utf-8") as f:
        json.dump(c, f, ensure_ascii=False, indent=1)


# ---- state (no waydroid process: it is a 1 s Python program) -------------------------------------------
def installed():
    return shutil.which("waydroid") is not None


def initialized():
    return all(os.path.exists(os.path.join(IMAGES, n)) for n in ("system.img", "vendor.img"))


def container_active():
    return run(["systemctl", "is-active", "--quiet", SERVICE], 5)[0] == 0


def session_pid():
    """Pid of the `waydroid session start` process of this user, 0 when there is none (looked up in /proc, no
    process spawned)."""
    me = os.getuid()
    for d in glob.glob("/proc/[0-9]*"):
        try:
            if os.stat(d).st_uid != me:
                continue
            with open(d + "/cmdline", "rb") as f:
                a = f.read().split(b"\0")
        except OSError:
            continue
        if len(a) > 3 and a[0].endswith((b"python3", b"python")) and a[1].endswith(b"waydroid") and a[2:4] == [b"session", b"start"]:
            return int(d[6:])
    return 0


def session_running():
    return session_pid() != 0


def _is_session(pid):
    """Is pid (still) the `waydroid session start` process? One file read instead of session_pid()'s /proc walk."""
    try:
        with open("/proc/%d/cmdline" % pid, "rb") as f:
            a = f.read().split(b"\0")
    except OSError:
        return False
    return len(a) > 3 and a[1].endswith(b"waydroid") and a[2:4] == [b"session", b"start"]


# 주의(성능): 이걸 바꾸면 느려져요 — 이 표시 파일이 없으면 앱을 열 때마다 1초쯤 걸리는 'waydroid prop get'을 다시 해요
# "Android of this session is booted and has the DelayOS properties": the session's pid, written by ensure_up.
# A launch while Android runs then skips the boot and property checks (each one a `waydroid prop get`, a Python
# program of about a second) and the fixed 2 s wait: the app starts at once.
READY = os.path.join(RUN, "delay-android-ready")


def _ready_pid():
    try:
        with open(READY) as f:
            return int(f.read().strip() or 0)
    except (OSError, ValueError):
        return 0


def state():
    inst = installed()
    return {"installed": inst, "initialized": initialized(), "container": container_active() if inst else False,
            "session": session_running()}


# ---- windows ----------------------------------------------------------------------------------------------
def windows():
    """Number of open Android windows (their Wayland app id is waydroid.<package>), asked from KWin's window
    runner; None when KWin cannot be asked (then nothing is ever stopped)."""
    rc, o = run(["busctl", "--user", "call", "org.kde.KWin", "/WindowsRunner", "org.kde.krunner1", "Match", "s", "waydroid."], 5)
    m = re.match(r"a\(sssida\{sv\}\)\s+(\d+)", o) if rc == 0 else None
    return int(m.group(1)) if m else None


# ---- bring Android up ------------------------------------------------------------------------------------
def _lock(name, block=True):
    f = open(os.path.join(RUN, name), "w")
    try:
        fcntl.flock(f, fcntl.LOCK_EX | (0 if block else fcntl.LOCK_NB))
    except OSError:
        f.close()
        return None
    return f


def _wd(*args, timeout=30):
    return run(["waydroid"] + list(args), timeout)


def _booted():
    rc, o = _wd("prop", "get", "sys.boot_completed", timeout=15)
    return rc == 0 and o.strip().endswith("1")


def _props_done():
    """The last property of PROPS is set (Android keeps them in its own data, which the user cannot read: ask it)."""
    k, v = PROPS[-1]
    rc, o = _wd("prop", "get", k, timeout=15)
    return rc == 0 and o.strip().endswith(v)


def start_container():
    if container_active():
        return True
    if run(["systemctl", "start", SERVICE], 60)[0] != 0:
        run(["pkexec", "systemctl", "start", SERVICE], 120)       # no polkit rule: ask once
    for _ in range(20):
        if container_active():
            return True
        time.sleep(0.5)
    return False


def start_session(timeout=170, _retry=2):
    """Start the session when needed and wait until Android has booted. A session we start writes "Android with
    user 0 is ready" into its log when the user is unlocked: that is watched (a file read every 0.25 s) instead
    of asking Android with `waydroid prop get` every 1.5 s after a fixed 2 s wait."""
    logpath = os.path.join(CACHE, "session.log")
    mark, proc = None, None
    if not session_running():
        try:
            os.makedirs(CACHE, exist_ok=True)
            log = open(logpath, "ab")
        except OSError:                 # home folder full or read-only: Android still starts, without the log
            log = open(os.devnull, "ab")
        else:
            mark = log.tell()
        try:
            proc = subprocess.Popen(["waydroid", "session", "start"], stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                                    start_new_session=True)
        except OSError:
            return False
        finally:
            log.close()
    end = time.time() + timeout
    # 주의(성능): 이걸 바꾸면 느려져요 — 로그 파일을 보는 대신 Android에 직접 물으면 한 번에 1초쯤 걸려요
    ask = time.time() + (5 if mark is not None else 0)     # the slow question: only as a fallback
    while time.time() < end:
        # The session we started has ended already (the container did not come up, /var or the home folder is
        # full, the image is broken): that is the answer. Waiting on took the whole 170 s, with the job lock
        # held and nothing on the screen.
        if proc is not None and proc.poll() is not None:
            if _retry and mark is not None and _tracking(logpath, mark):
                # "Already tracking a session": the container still holds a session that is gone (just stopped by
                # stop_session() for the first-start properties, or killed). Every app start failed with
                # "Android를 시작하지 못했습니다" until the next reboot. Once more after a moment, then with the
                # container started again (the polkit rule allows stop and start).
                if _retry == 1:
                    run(["systemctl", "stop", SERVICE], 60)
                    if not start_container():
                        return False
                else:
                    time.sleep(1.5)
                return start_session(timeout, _retry - 1)
            return False
        if mark is not None:
            try:
                with open(logpath, "rb") as f:
                    f.seek(mark)
                    if b" is ready" in f.read():
                        return session_running()
            except OSError:
                pass
        if time.time() >= ask:
            if session_running() and _booted():
                return True
            ask = time.time() + 2
        time.sleep(0.25)
    return False


def _tracking(logpath, mark):
    try:
        with open(logpath, "rb") as f:
            f.seek(mark)
            return b"Already tracking a session" in f.read()
    except OSError:
        return False


def stop_session():
    _wd("session", "stop", timeout=40)
    for _ in range(20):
        if not session_running():
            break
        time.sleep(0.5)


def ensure_up(progress=True):
    """Container + session + a booted Android with the DelayOS properties. Serialized: two launches at the
    same moment share one start."""
    if not installed() or not initialized():
        return False
    lk = _lock("delay-android-up.lock")
    try:
        pid = session_pid()
        if pid and _ready_pid() == pid and container_active():
            sync_entries()                  # Android of this session is up and set up already
            return True
        if progress:
            say(5, tr("Android를 시작하는 중…"))
        if not start_container():
            return False
        if not start_session():
            return False
        if not _props_done():
            # first start only: window mode and language are read when the session starts
            if progress:
                say(40, tr("Android를 설정하는 중…"))
            for k, v in PROPS:
                _wd("prop", "set", k, v, timeout=20)
            time.sleep(1)
            stop_session()
            if not start_session():
                return False
        try:
            with open(READY, "w") as f:
                f.write(str(session_pid()))
        except OSError:
            pass
        sync_entries()
        return True
    finally:
        if lk:
            lk.close()


def stop_android():
    sync_entries()
    try:
        os.unlink(READY)
    except OSError:
        pass
    stop_session()
    if container_active() and run(["systemctl", "stop", SERVICE], 60)[0] != 0:
        run(["pkexec", "systemctl", "stop", SERVICE], 120)


def supervise():
    """Stop Android when its last window is closed. One instance only; leaves with Android."""
    lk = _lock("delay-android-super.lock", block=False)
    if lk is None:
        return
    print(time.strftime("%H:%M:%S"), "supervisor started", flush=True)
    seen, gone, bad, stop, job = False, None, 0, False, None
    last_until, low, spid = None, NO_WINDOW, 0
    while True:
        time.sleep(2)
        job = _lock("delay-android-job.lock", block=False)     # a start, install or removal is running: not idle
        if job is None:
            gone = None
            continue
        # 주의(성능): 이걸 바꾸면 느려져요 — 2초마다 /proc 전체를 훑지 않고 파일 하나만 읽어요
        # every 2 s: the session's pid is checked (one file); the walk through /proc only when it has changed
        if not (spid and _is_session(spid)):
            spid = session_pid()
        if not spid:                        # stopped by hand, or crashed: take the container down with it
            stop = True
            break
        if config().get("keepRunning"):
            job.close()
            seen, gone = False, None
            expect_window(FIRST_WINDOW)
            continue
        n = windows()
        if n is None:
            job.close()
            bad += 1
            if bad > 3:                     # nobody to ask (no KWin): leave Android alone
                job = None
                break
            continue
        bad = 0
        # A launch waits for one more window than were open when it asked (or than were open at the lowest point
        # since then: the person may close another app meanwhile). Then the wait is over.
        until, base = _until_info()
        if until != last_until:
            last_until, low = until, base
        low = min(low, n)
        if n > 0:
            job.close()
            if until > time.time() and n > low:
                _clear_until()
            seen, gone = True, None
            continue
        now = time.time()
        # An app that was opened after the last window closed counts as expected until its window shows
        # (a cold app start in software rendering can take longer than GRACE).
        if seen:
            gone = gone or now
            if now - gone >= GRACE and now >= _until():
                stop = True
                break
        elif now >= _until():               # started for an install, or the app never showed a window
            stop = True
            break
        job.close()
    print(time.strftime("%H:%M:%S"), "leaving the loop, stop:", stop, flush=True)
    # 작업 잠금을 쥔 채로 꺼요: 끄는 도중에 온 실행 요청은 기다렸다가 Android를 다시 켜요.
    if stop:
        # Still holding the job lock: a launch, install or removal that comes now waits for the stop and then
        # brings Android up again, instead of starting its app in the session that is being taken down (the
        # app vanished, and its own supervisor had exited at once because this one still held the lock).
        stop_android()
        print(time.strftime("%H:%M:%S"), "Android stopped", flush=True)
    lk.close()                              # first the supervisor lock: the waiting launch spawns the next one
    if job:
        job.close()


NO_WINDOW = 1 << 20     # "no window is expected" (install, removal, keep running): only the time counts


def expect_window(seconds, new_window=False):
    """Android may stay up without a window until now + seconds (the largest request wins). new_window: a launch
    waits for a window of its own; the file keeps how many windows were open then, and the wait ends early when
    the supervisor sees more than that."""
    p = os.path.join(RUN, "delay-android-until")
    cur, base = _until_info()
    if cur <= time.time():          # an old wait that is over says nothing about this one
        cur, base = 0, NO_WINDOW
    now_n = windows() if new_window else None
    base = min(base, now_n if now_n is not None else NO_WINDOW)
    with open(p, "w") as f:
        f.write("%f %d" % (max(cur, time.time() + seconds), base))


def _until_info():
    """(time until which Android stays up without a window, window count when a launch asked for it)."""
    try:
        with open(os.path.join(RUN, "delay-android-until")) as f:
            v = f.read().split()
        return float(v[0]), int(v[1]) if len(v) > 1 else NO_WINDOW
    except (OSError, ValueError, IndexError):
        return 0, NO_WINDOW


def _until():
    return _until_info()[0]


def _clear_until():
    try:
        os.unlink(os.path.join(RUN, "delay-android-until"))
    except OSError:
        pass


def spawn_supervisor(seconds=None):
    """seconds=None: a launch, Android waits up to FIRST_WINDOW for the app's window; else a job without a window."""
    expect_window(FIRST_WINDOW if seconds is None else seconds, new_window=seconds is None)
    os.makedirs(CACHE, exist_ok=True)
    log = open(os.path.join(CACHE, "supervisor.log"), "ab")      # a few lines per Android session, errors included
    subprocess.Popen([CLI, "supervise"], stdin=subprocess.DEVNULL, stdout=log, stderr=log, start_new_session=True)


# ---- desktop entries -------------------------------------------------------------------------------------
def _read_entry(path):
    groups, cur = [], None
    with open(path, encoding="utf-8") as f:
        for line in f.read().splitlines():
            m = re.match(r"\[(.+)\]\s*$", line)
            if m:
                cur = [m.group(1), []]
                groups.append(cur)
            elif cur is not None and line.strip() and not line.startswith("#"):
                cur[1].append(line)
    return groups


def _get(lines, key):
    for l in lines:
        if l.startswith(key + "="):
            return l.split("=", 1)[1]
    return None


def _setkv(lines, key, value):
    out, done = [], False
    for l in lines:
        if l.startswith(key + "="):
            if not done:
                out.append("%s=%s" % (key, value))
            done = True
        else:
            out.append(l)
    if not done:
        out.append("%s=%s" % (key, value))
    return out


def sync_entries():
    """Waydroid writes ~/.local/share/applications/waydroid.<package>.desktop (name and icon from Android) with
    `waydroid app launch` as the command, which would not start the container. Make every entry start through
    delay-android-app, name the window class, and add the "제거" action. Written only when something changed."""
    for path in glob.glob(os.path.join(APPS, "waydroid.*.desktop")):
        pkg = os.path.basename(path)[len("waydroid."):-len(".desktop")]
        if not pkg or pkg == "Waydroid":
            continue
        try:
            groups = _read_entry(path)
        except OSError:
            continue
        main = next((g for g in groups if g[0] == "Desktop Entry"), None)
        if main is None:
            continue
        ml = main[1]
        system = (_get(ml, "NoDisplay") or "").lower() == "true"
        ml = _setkv(ml, "Exec", "%s launch %s" % (CLI, pkg))
        ml = _setkv(ml, "StartupWMClass", "waydroid." + pkg)
        ml = _setkv(ml, "GenericName[ko]", "Android 앱")
        ml = _setkv(ml, "GenericName", "Android app")
        ml = _setkv(ml, "X-DelayOS-Android", "true")
        acts = ["app-settings"] + ([] if system else ["uninstall"])
        ml = _setkv(ml, "Actions", ";".join(acts) + ";")
        out = ["[Desktop Entry]"] + ml
        out += ["", "[Desktop Action app-settings]", "Name=App settings", "Name[ko]=앱 설정", "Icon=preferences-system",
                "Exec=%s intent android.settings.APPLICATION_DETAILS_SETTINGS package:%s" % (CLI, pkg)]
        if not system:
            out += ["", "[Desktop Action uninstall]", "Name=Uninstall", "Name[ko]=제거", "Icon=edit-delete",
                    "Exec=%s remove %s" % (CLI, pkg)]
        text = "\n".join(out) + "\n"
        try:
            with open(path, encoding="utf-8") as f:
                if f.read() == text:
                    continue
        except OSError:
            pass
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write(text)
        os.replace(tmp, path)


def apps():
    """Installed Android apps from their desktop entries (Android does not have to run)."""
    res = []
    for path in sorted(glob.glob(os.path.join(APPS, "waydroid.*.desktop"))):
        pkg = os.path.basename(path)[len("waydroid."):-len(".desktop")]
        try:
            main = next(g for g in _read_entry(path) if g[0] == "Desktop Entry")[1]
        except (OSError, StopIteration):
            continue
        res.append({"pkg": pkg, "name": _get(main, "Name") or pkg, "system": (_get(main, "NoDisplay") or "").lower() == "true",
                    "icon": _get(main, "Icon") or "android"})
    res.sort(key=lambda a: (a["system"], a["name"].lower()))
    return res


def entry_names():
    return {os.path.basename(p) for p in glob.glob(os.path.join(APPS, "waydroid.*.desktop"))}


# ---- commands ---------------------------------------------------------------------------------------------
def not_ready(quiet=False):
    if not quiet:
        notify(tr("Android 앱을 쓰려면 먼저 설정이 필요합니다"), tr("Android 앱 창에서 'Android 설정'을 눌러 주세요(약 1 GB, 한 번만)."))
        subprocess.Popen(["delay-android-apps"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    return 3


def launch(pkg):
    if not (installed() and initialized()):
        return not_ready()
    job = _lock("delay-android-job.lock")
    try:
        up = ensure_up(progress=False)
        if not up:
            notify(tr("Android를 시작하지 못했습니다"), tr("다시 시도해 주세요. 계속되면 Android 앱 창에서 상태를 확인하세요."))
            return 1
        spawn_supervisor()
        _wd("app", "launch", pkg, timeout=60)
    finally:
        job.close()
    gamecontrols_auto(pkg)
    return 0


# 설정 > 키 매핑의 "게임을 열면 켜기": 배치가 있는 게임을 열면 게임 컨트롤이 같이 켜져요.
def gamecontrols_auto(pkg):
    """Start the game controls overlay with a game that has a layout (user or shipped), when 게임 컨트롤 and
    게임을 열면 켜기 are on (~/.config/delayos/gamecontrols.json, written by Settings > 키 매핑)."""
    try:
        with open(os.path.expanduser("~/.config/delayos/gamecontrols.json"), encoding="utf-8") as f:
            s = json.load(f)
    except (OSError, ValueError):
        s = {}
    if s.get("enabled", True) is False or s.get("autoOn", True) is False or "/" in pkg:
        return
    if not any(os.path.isfile(p) for p in (os.path.expanduser("~/.config/delayos/gamecontrols/%s.json" % pkg),
                                          "/usr/share/delayos/gamecontrols/%s.json" % pkg)):
        return
    try:
        subprocess.Popen(["delay-gamecontrols", pkg], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True)
    except OSError:
        pass


def intent(action, uri):
    # under the job lock like launch(): the supervisor holds it while it stops Android, and an intent ("앱 설정")
    # or the full screen sent into the session that is going down showed nothing and left no supervisor
    job = _lock("delay-android-job.lock")
    try:
        if not ensure_up(progress=False):
            return 1
        spawn_supervisor()
        _wd("app", "intent", action, uri, timeout=60)
    finally:
        job.close()
    return 0


def install_files(files, quiet=False):
    """Install .apk files (double-click, F-Droid, Android 앱 window). Prints @@ progress lines."""
    if not (installed() and initialized()):
        return not_ready(quiet)
    job = _lock("delay-android-job.lock")
    rc = 0
    try:
        if not quiet:
            notify(tr("Android 앱 설치 중"), os.path.basename(files[0]) + (tr(" 외 %d개") % (len(files) - 1) if len(files) > 1 else ""))
        say(3, tr("Android를 시작하는 중…"))
        if not ensure_up():
            say(100, tr("Android를 시작하지 못했습니다"))
            return 1
        spawn_supervisor(AFTER_JOB)
        for i, f in enumerate(files):
            f = os.path.abspath(f)
            if not f.lower().endswith(".apk") or not os.path.isfile(f):
                say(100, tr("Android 앱(.apk) 파일이 아닙니다: ") + os.path.basename(f))
                rc = 2
                continue
            before = entry_names()
            say(60 + 35 * i // len(files), tr("%s 설치하는 중…") % os.path.basename(f))
            r, o = _wd("app", "install", f, timeout=300)
            bad = r != 0 or re.search(r"(?i)failed|error", o or "")
            new = set()
            for _ in range(30 if not bad else 0):      # Waydroid writes the entry when Android reports the package
                new = entry_names() - before
                if new:
                    break
                time.sleep(0.5)
            sync_entries()
            if bad:
                rc = 1
                say(100, tr("설치하지 못했습니다: ") + os.path.basename(f))
                if not quiet:
                    notify(tr("설치하지 못했습니다"), os.path.basename(f))
            else:
                name = next((a["name"] for a in apps() if "waydroid.%s.desktop" % a["pkg"] in new), os.path.basename(f))
                say(100, tr("%s 설치를 마쳤습니다") % name)
                if not quiet:
                    notify(tr("%s 설치를 마쳤습니다") % name, tr("시작 메뉴에서 열 수 있습니다."))
    finally:
        expect_window(AFTER_JOB)         # stays up a moment: the app that was just installed may be opened next
        job.close()
    return rc


def remove(pkg):
    """Uninstall an Android app. `waydroid app remove` is tried first; Android refuses it for apps installed
    from a file (error -3), then Android's own confirmation window ("이 앱을 제거하시겠습니까?") is shown and the
    user confirms there (the same window appears for an app that asks to be removed)."""
    if not (installed() and initialized()):
        return not_ready(True)
    job = _lock("delay-android-job.lock")
    gone = lambda: "waydroid.%s.desktop" % pkg not in entry_names()
    try:
        if not ensure_up(progress=False):
            return 1
        spawn_supervisor(AFTER_JOB)
        r, o = _wd("app", "remove", pkg, timeout=120)
        for _ in range(16):
            if gone():
                break
            time.sleep(0.5)
        if not gone():
            _wd("app", "intent", "android.intent.action.UNINSTALL_PACKAGE", "package:" + pkg, timeout=60)
            for _ in range(180):              # up to 3 minutes for the person to press 확인
                if gone():
                    break
                time.sleep(1)
        sync_entries()
        return 0 if gone() else 1
    finally:
        expect_window(AFTER_JOB)         # stays up a moment: the next install or the app that was just installed
        job.close()


def full_ui():
    job = _lock("delay-android-job.lock")
    try:
        if not ensure_up(progress=False):
            return 1
        spawn_supervisor()
    finally:
        job.close()
    return _wd("show-full-ui", timeout=60)[0]


# ---- F-Droid -----------------------------------------------------------------------------------------------
def _download(url, dest, label, lo=5, hi=55):
    # 주의(성능): 이걸 바꾸면 느려져요 — 파일 맨 위에서 import하면 앱을 열 때마다 안 쓰는 네트워크 모듈까지 불러와요
    import urllib.request       # (only F-Droid downloads: every app launch runs this module, it does not need ssl / http)
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    req = urllib.request.Request(url, headers={"User-Agent": "DelayOS"})
    with urllib.request.urlopen(req, timeout=30) as r, open(dest + ".part", "wb") as f:
        total = int(r.headers.get("Content-Length") or 0)
        got, last = 0, 0
        while True:
            b = r.read(1 << 16)
            if not b:
                break
            f.write(b)
            got += len(b)
            if total and time.time() - last > 0.4:
                last = time.time()
                say(lo + (hi - lo) * got // total, tr("%s 내려받는 중… %d%%") % (label, 100 * got // total))
    os.replace(dest + ".part", dest)


def _gpg_ok(apk):
    """Check F-Droid.apk against its detached signature (F-Droid.apk.asc) with the F-Droid release key that
    ships with DelayOS (FDROID_KEYFILE, no key server). Fails closed: True only for a good signature made by
    that key; anything else (no gpg, no .asc, a signature by any other key, an error) is False.
    It used to answer "cannot check" when gpg or the key server could not be reached, and the APK was then
    installed on the strength of HTTPS alone."""
    import tempfile
    sig = apk + ".asc"
    try:
        if os.path.exists(sig):
            os.unlink(sig)
        _download(FDROID_APK + ".asc", sig, tr("F-Droid 서명"), 56, 58)
        with tempfile.TemporaryDirectory(prefix="fdroid-gpg-") as home:     # a fresh keyring: only our key in it
            env = dict(os.environ, GNUPGHOME=home, LC_ALL="C")
            subprocess.run(["gpg", "--batch", "--quiet", "--import", FDROID_KEYFILE], env=env, capture_output=True,
                           timeout=30, check=True)
            p = subprocess.run(["gpg", "--batch", "--status-fd", "1", "--verify", sig, apk], env=env,
                               capture_output=True, text=True, timeout=60)
        # [GNUPG:] VALIDSIG <signing key fpr> <date> ... <primary key fpr>: the last field names the key that owns
        # the signing (sub)key; it must be F-Droid's release key
        valid = [ln.split() for ln in p.stdout.splitlines() if ln.startswith("[GNUPG:] VALIDSIG ")]
        return p.returncode == 0 and bool(valid) and all(v[-1].upper() == FDROID_KEY for v in valid)
    except Exception:
        return False
    finally:
        try:
            os.unlink(sig)
        except OSError:
            pass


def fdroid_install():
    """F-Droid client from f-droid.org (open source store; DelayOS ships no Google apps)."""
    if not (installed() and initialized()):
        return not_ready()
    apk = os.path.join(CACHE, "F-Droid.apk")
    say(2, tr("F-Droid를 내려받는 중…"))
    try:
        _download(FDROID_APK, apk, "F-Droid")
    except Exception as e:
        say(100, tr("내려받지 못했습니다. 인터넷 연결을 확인하세요. (%s)") % e)
        return 1
    if not _gpg_ok(apk):
        os.unlink(apk)
        say(100, tr("F-Droid 파일의 서명을 확인하지 못해 설치하지 않았습니다. 인터넷 연결을 확인하고 다시 시도하세요."))
        return 1
    return install_files([apk], quiet=False)


def fdroid_app(pkg):
    """Install one app of the F-Droid repository by package name (suggested version)."""
    if not re.fullmatch(r"[A-Za-z0-9_.]+", pkg):
        say(100, tr("앱 이름이 올바르지 않습니다"))
        return 2
    import urllib.request
    try:
        with urllib.request.urlopen(FDROID_API + pkg, timeout=20) as r:
            vc = json.load(r)["suggestedVersionCode"]
        apk = os.path.join(CACHE, "%s_%s.apk" % (pkg, vc))
        _download(FDROID_REPO + "%s_%s.apk" % (pkg, vc), apk, pkg)
    except Exception as e:
        say(100, tr("F-Droid에서 내려받지 못했습니다 (%s)") % e)
        return 1
    return install_files([apk], quiet=False)


def main(argv):
    if not argv:
        print("usage: delay-android-app launch PKG | install FILE.apk... | fdroid | fdroid-app PKG | remove PKG | intent ACTION URI |"
              " full-ui | stop | sync | status | supervise")
        return 2
    c, a = argv[0], argv[1:]
    if c == "launch" and a:
        return launch(a[0])
    if c == "install" and a:
        return install_files(a)
    if c == "fdroid":
        return fdroid_install()
    if c == "fdroid-app" and a:
        return fdroid_app(a[0])
    if c == "remove" and a:
        return remove(a[0])
    if c == "intent" and len(a) >= 2:
        return intent(a[0], a[1])
    if c == "full-ui":
        return full_ui()
    if c == "stop":                 # "지금 끄기": after a launch or install that is running, not in the middle of it
        job = _lock("delay-android-job.lock")
        try:
            stop_android()
        finally:
            job.close()
        return 0
    if c == "sync":
        sync_entries()
        return 0
    if c == "status":
        print(json.dumps(dict(state(), windows=windows(), keepRunning=bool(config().get("keepRunning")))))
        return 0
    if c == "supervise":
        supervise()
        return 0
    print("unknown command:", c, file=sys.stderr)
    return 2
