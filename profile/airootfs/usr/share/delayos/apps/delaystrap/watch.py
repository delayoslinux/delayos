#!/usr/bin/python3 -I
# 하는 일: Roblox(Sober)가 켜져 있는 동안 Sober 로그를 지켜봐요 — 시작 실패 알림, 최근 게임 기록, 참가/나가기 알림.
# 부르는 곳: /usr/bin/delaystrap 와 launch(launch.c)가 Roblox 를 켜기 직전에 따로 떼어 실행해요(기록·알림 옵션이 켜져 있을 때만).
#   dsback.py 의 history / history_clear / history_remove 가 이 파일의 기록 함수(hist_*)를 써요.
"""DelayStrap log watcher (docs/ko/delaystrap.md).

Started detached by the launcher right before it execs flatpak, so the launch itself never waits for it. One
instance per user (flock in $XDG_RUNTIME_DIR); it ends by itself when Sober is gone.

  - start-up failure: Sober did not come up in 45 s, ended within 8 s, or its log says "FATAL: Crash:",
    SDL_INIT_VIDEO or "already running" -> one Korean desktop notification that says what to do
    (launch.conf notify, on by default).
  - history: "[FLog::Output] ! Joining game '<job>' place <place> at <ip>" then "[FLog::Network] serverId:" = joined,
    "Time to disconnect replication data" = left. Written to ~/.local/state/delayos/delaystrap/history.json,
    most recent first, 30 places at most (launch.conf history, on by default).
  - join / leave notifications (launch.conf notify_join, off by default).
  - the game's name (launch.conf history_names, on by default): two public Roblox endpoints, asked without any
    cookie or login, 4 s timeout, once per place (the name is kept in the history entry).
Nothing here reads Sober's login data, and nothing is sent anywhere except the place id of that name lookup.
"""
import json
import os
import sys
import time

try:                                     # notification texts in the session language (apps/common/i18n.py)
    if "/usr/share/delayos/apps/common" not in sys.path:
        sys.path.append("/usr/share/delayos/apps/common")
    from i18n import tr
except ImportError:
    def tr(text):
        return text

APP = "org.vinegarhq.Sober"
HOME = os.path.expanduser("~")
LOGS = os.path.join(HOME, ".var/app", APP, "data/sober/sober_logs")
CONF = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "delaystrap", "launch.conf")
STATE = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state"), "delayos/delaystrap")
HISTORY = os.path.join(STATE, "history.json")
MAX = 30                # places kept
START_WAIT = 45         # s until "Sober did not start"
QUICK_EXIT = 8          # s: Sober gone this soon after it appeared = it failed to start
GRACE = 4               # s to wait for the next Sober after one ended (a link that restarts Roblox)


# ---- history.json (also used by dsback.py for the window) -------------------------------------------------
def _digits(s):
    s = str(s or "")
    return s if s.isascii() and s.isdigit() and len(s) < 20 else ""


def _clean(s, n=80):
    """A text from the network or a file, safe to show: one line, no control characters, n characters at most."""
    return "".join(c for c in str(s or "") if c.isprintable()).strip()[:n]


def _num(v):
    return int(v) if isinstance(v, (int, float)) and not isinstance(v, bool) and 0 <= v < 2 ** 53 else 0


def hist_load():
    """The stored list, every entry checked: [{place, name, first, last, secs, count, job}]."""
    try:
        with open(HISTORY, encoding="utf-8") as f:
            d = json.load(f)
    except (OSError, ValueError):
        return []
    out, seen = [], set()
    for e in d if isinstance(d, list) else []:
        place = _digits(e.get("place")) if isinstance(e, dict) else ""
        if not place or place in seen:
            continue
        seen.add(place)
        job = str(e.get("job") or "")
        out.append({"place": place, "name": _clean(e.get("name")), "first": _num(e.get("first")),
                    "last": _num(e.get("last")), "secs": _num(e.get("secs")), "count": _num(e.get("count")),
                    "job": job if len(job) <= 64 and job.replace("-", "").isalnum() and job.isascii() else ""})
    return out[:MAX]


def hist_change(fn):
    """One read-modify-write under a file lock (the watcher and the window may both write).
    fn(list) returns the new list, or None to leave the file alone. False when it could not be saved."""
    import fcntl
    try:
        os.makedirs(STATE, exist_ok=True)
        with open(HISTORY + ".lock", "w") as lk:
            fcntl.flock(lk, fcntl.LOCK_EX)
            new = fn(hist_load())
            if new is not None:
                tmp = HISTORY + ".tmp"
                with open(tmp, "w", encoding="utf-8") as f:
                    json.dump(new[:MAX], f, ensure_ascii=False)
                os.replace(tmp, HISTORY)
        return True
    except OSError:
        return False


def _entry(lst, place):
    for e in lst:
        if e["place"] == place:
            return e
    return None


def hist_join(place, job, now):
    """A game was joined: its entry moves to the top, play count + 1."""
    def f(lst):
        e = _entry(lst, place) or {"place": place, "name": "", "first": now, "last": now, "secs": 0, "count": 0, "job": ""}
        rest = [x for x in lst if x["place"] != place]
        e["count"] += 1
        e["last"], e["job"] = now, job
        e["first"] = e["first"] or now
        return [e] + rest
    return hist_change(f)


def hist_time(place, secs, now):
    """Played seconds added to a place (every minute while in the game, and when it is left)."""
    def f(lst):
        e = _entry(lst, place)
        if e is None:                   # removed in the window while playing: stays removed
            return None
        e["secs"] += max(0, int(secs))
        e["last"] = now
        return lst
    return hist_change(f)


def hist_name(place, name):
    def f(lst):
        e = _entry(lst, place)
        if e is None or not name:
            return None
        e["name"] = name
        return lst
    return hist_change(f)


def hist_remove(place):
    place = _digits(place)
    return bool(place) and hist_change(lambda lst: [e for e in lst if e["place"] != place])


def hist_clear():
    return hist_change(lambda lst: [])


# ---- the game's name: public endpoints only, no cookie, no login -------------------------------------------
def lookup_name(place):
    """Name of the game a place belongs to, "" when it cannot be had (no network, private, timeout)."""
    place = _digits(place)
    if not place:
        return ""
    import urllib.request

    def get(url):
        req = urllib.request.Request(url, headers={"User-Agent": "DelayStrap", "Accept": "application/json"})
        with urllib.request.urlopen(req, timeout=4) as r:
            return json.loads(r.read(262144).decode("utf-8", "replace"))
    try:
        u = get("https://apis.roblox.com/universes/v1/places/%s/universe" % place)
        u = u.get("universeId") if isinstance(u, dict) else None
        if not isinstance(u, int) or isinstance(u, bool) or u <= 0:
            return ""
        d = get("https://games.roblox.com/v1/games?universeIds=%d" % u)
        d = d.get("data") if isinstance(d, dict) else None
        if isinstance(d, list) and d and isinstance(d[0], dict) and isinstance(d[0].get("name"), str):
            return _clean(d[0]["name"])
    except Exception:  # noqa  (URLError, timeout, bad JSON, TLS ...): the name is optional
        pass
    return ""


# ---- launch.conf, notifications, processes --------------------------------------------------------------------
def opts():
    o = {"history": "1", "notify_join": "0", "history_names": "1", "notify": "1"}
    try:
        with open(CONF, encoding="utf-8") as f:
            for line in f:
                k, s, v = line.strip().partition("=")
                if s and k in o and v in ("0", "1"):
                    o[k] = v
    except OSError:
        pass
    return o


def notify(text):
    """A desktop notification, the way the window sends its own (notify-send, libnotify)."""
    import subprocess
    try:
        subprocess.run(["notify-send", "-a", "DelayStrap", "-i", "delayos-delaystrap", "DelayStrap", text],
                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
    except (OSError, subprocess.SubprocessError):
        pass


def _markup(s):
    """Plasma shows notification bodies as rich text: a game's name must not be read as markup."""
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def sober_pids():
    """Processes named exactly "sober" (what pkill -x sober in the launcher matches), read from /proc."""
    res = set()
    try:
        names = os.listdir("/proc")
    except OSError:
        return res
    for n in names:
        if n.isascii() and n.isdigit():
            try:
                with open("/proc/%s/comm" % n, "rb") as f:
                    if f.read(16) == b"sober\n":
                        res.add(int(n))
            except OSError:
                pass
    return res


def _age(pid):
    """Seconds since a process started, a large number when it cannot be told."""
    try:
        with open("/proc/%d/stat" % pid, "rb") as f:
            start = int(f.read().rsplit(b")", 1)[1].split()[19])        # field 22, clock ticks since boot
        with open("/proc/uptime", "rb") as f:
            up = float(f.read().split()[0])
        return up - start / os.sysconf("SC_CLK_TCK")
    except (OSError, ValueError, IndexError):
        return 1e9


def single():
    """The one-watcher lock. Another watcher may be about to end (its Sober was just closed for a new link):
    wait up to 8 s for it. None = a watcher with a live Sober is already there."""
    import fcntl
    d = os.environ.get("XDG_RUNTIME_DIR") or STATE
    try:
        os.makedirs(d, exist_ok=True)
        f = open(os.path.join(d, "delaystrap-watch.lock"), "w")
    except OSError:
        return None
    for _ in range(32):
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return f
        except OSError:
            time.sleep(0.25)
    f.close()
    return None


# ---- Sober's log files -----------------------------------------------------------------------------------------
class Tail:
    """New lines of every log file Sober writes from now on (the newest one, and a file that appears later)."""

    def __init__(self, fresh, t0):
        self.off = {}           # (device, inode) -> bytes already read
        self.part = {}          # (device, inode) -> an unfinished last line
        self.live = {}          # path -> key, the files that are looked at every time
        self.dir_m = -1
        newest, newest_m = None, -1
        for p, st in self._scan():
            key = (st.st_dev, st.st_ino)
            # logs of earlier sessions are skipped. Sober may have started a moment before this watcher:
            # with no older Sober around (fresh), a log written in the last seconds is this launch's and is read whole
            self.off[key] = 0 if fresh and st.st_mtime >= t0 - 5 else st.st_size
            if self.off[key] == 0:
                self.live[p] = key
            if st.st_mtime > newest_m:
                newest, newest_m = (p, key), st.st_mtime
        if newest:              # a Sober that was already running keeps writing its newest file
            self.live[newest[0]] = newest[1]

    def _scan(self):
        try:
            self.dir_m = os.stat(LOGS).st_mtime_ns
            names = os.listdir(LOGS)
        except OSError:
            return
        for n in names:
            if n.endswith(".log"):
                p = os.path.join(LOGS, n)
                try:
                    yield p, os.stat(p)
                except OSError:
                    pass

    def lines(self):
        out = []
        # 주의(성능): 이걸 바꾸면 느려져요 — 폴더는 새 파일이 생겼을 때만(폴더 수정 시각이 바뀌면) 다시 훑어요. 평소엔 보던 파일만 stat 해요
        try:
            changed = os.stat(LOGS).st_mtime_ns != self.dir_m
        except OSError:
            return out
        if changed:
            for p, st in self._scan():
                key = (st.st_dev, st.st_ino)
                if key not in self.off:
                    self.off[key] = 0           # a new file: from its first line
                    self.live[p] = key
        done = set()
        for p in list(self.live):
            try:
                st = os.stat(p)
            except OSError:
                del self.live[p]
                continue
            key = (st.st_dev, st.st_ino)        # latest.log may be a link to (or be replaced by) another file
            if key in done:
                continue
            done.add(key)
            self.live[p] = key
            off = self.off.get(key, 0)
            if st.st_size < off:                # written anew in place
                off = 0
                self.part.pop(key, None)
            if st.st_size == off:
                self.off[key] = off
                continue
            try:
                with open(p, "rb") as f:
                    f.seek(off)
                    data = f.read(1 << 20)
            except OSError:
                continue
            self.off[key] = off + len(data)
            data = self.part.pop(key, b"") + data
            rows = data.split(b"\n")
            if rows[-1]:
                self.part[key] = rows[-1][-4096:]
            for r in rows[:-1]:
                out.append(r.decode("utf-8", "replace"))
        return out


def parse_join(line):
    """("job id", "place id") from "... ! Joining game '<job>' place <place> at <ip>", else None."""
    i = line.find("! Joining game '")
    if i < 0:
        return None
    rest = line[i + 16:]
    job, sep, rest = rest.partition("'")
    if not sep or not job or len(job) > 64 or not job.isascii() or not job.replace("-", "").isalnum():
        return None
    w = rest.split()
    if len(w) < 2 or w[0] != "place" or not _digits(w[1]):
        return None
    return job, w[1]


# ---- the watcher ---------------------------------------------------------------------------------------------------
class Watcher:
    def __init__(self, o):
        self.hist = o["history"] == "1"
        self.joins = o["notify_join"] == "1"
        self.names = o["history_names"] == "1"
        self.fails = o["notify"] != "0"
        self.said = set()       # failure notifications already sent (one of each per run)
        self.pending = None     # (job, place, time): "Joining game" seen, not in the game yet
        self.sess = None        # {"job", "place", "t0", "acc"}: in a game
        self.name = {}          # place -> name ("" = asked, not found), for this run
        self.ended = ("", 0)    # (job, time) of the game that ended last

    # -- failures --
    def fail(self, kind):
        if kind in self.said or not self.fails:
            return
        self.said.add(kind)
        notify({
            "crash": tr("Roblox(Sober)가 오류로 꺼졌습니다. DelayStrap › 관리자에서 Sober를 업데이트하거나 복구한 뒤 다시 시도하세요."),
            "video": tr("Roblox 화면을 열지 못했습니다(SDL_INIT_VIDEO). Sober가 이미 실행 중이거나 화면에 연결하지 못했습니다. 열려 있는 Roblox를 닫고 다시 시도하거나, DelayStrap › 설정에서 'XWayland로 실행'을 바꿔 보세요."),
            "running": tr("Sober가 이미 실행 중입니다. 열려 있는 Roblox 창을 쓰거나, DelayStrap › 배포에서 '다른 Roblox 종료'를 켜세요."),
            "quick": tr("Roblox(Sober)가 시작하자마자 꺼졌습니다. DelayStrap › 홈의 문제 진단을 실행해 보세요."),
            "nostart": tr("Roblox(Sober)가 시작되지 않았습니다. DelayStrap › 홈의 문제 진단을 실행해 보세요."),
        }[kind])

    # -- one log line --
    def line(self, s, now, games=True):
        if "FATAL: Crash:" in s:
            self.fail("crash")
        elif "SDL_INIT_VIDEO" in s:
            self.fail("video")
        elif "already running" in s.lower():
            self.fail("running")
        if not games or not (self.hist or self.joins):
            return
        j = parse_join(s)
        if j:
            job, place = j
            if (self.sess and self.sess["job"] == job) or (self.pending and self.pending[0] == job):
                return                          # the same line read twice (two files with the same text)
            if self.ended[0] == job and now - self.ended[1] < 3:
                return                          # the same, read after the game's last line
            self.leave(now, quiet=True)         # a teleport: the earlier game ends here
            self.pending = (job, place, now)
        elif "serverId:" in s and "[FLog::Network]" in s:
            self.joined(now)
        elif "Time to disconnect replication data" in s:
            self.leave(now)

    def joined(self, now):
        if not self.pending:
            return
        job, place, _t = self.pending
        self.pending = None
        self.sess = {"job": job, "place": place, "t0": now, "acc": now}
        if self.hist:
            hist_join(place, job, int(now))
        if self.names or self.joins:
            import threading                    # the lookup may take seconds: the log is read on meanwhile
            threading.Thread(target=self._named, args=(place,), daemon=True).start()

    def _named(self, place):
        name = self.name.get(place)
        if name is None and self.names:
            if self.hist:
                e = _entry(hist_load(), place)
                name = e["name"] if e else ""
            if not name:
                name = lookup_name(place)
                if name and self.hist:
                    hist_name(place, name)
            self.name[place] = name
        if self.joins:
            notify(tr("게임에 참가했습니다: %s") % _markup(name or tr("장소 번호 %s") % place))

    def tick(self, now):
        if self.pending and now - self.pending[2] > 15:     # no serverId line (the log text changed?): count it anyway
            self.joined(now)
        if self.sess and now - self.sess["acc"] >= 60:
            self.account(now)

    def account(self, now):
        s = self.sess
        if self.hist and now > s["acc"]:
            hist_time(s["place"], now - s["acc"], int(now))
        s["acc"] = now

    def leave(self, now, quiet=False):
        self.pending = None
        s = self.sess
        if not s:
            return
        self.account(now)
        self.sess = None
        self.ended = (s["job"], now)
        if self.joins and not quiet:
            name = self.name.get(s["place"]) or tr("장소 번호 %s") % s["place"]
            notify(tr("게임에서 나왔습니다: %s (%d분)") % (_markup(name), max(0, int(now - s["t0"])) // 60))


def main():
    try:
        os.nice(19)             # never in the way of Roblox starting
    except OSError:
        pass
    o = opts()
    if o["history"] != "1" and o["notify_join"] != "1" and o["notify"] == "0":
        return 0
    lock = single()
    if lock is None:
        return 0
    import signal

    def stop(_sig, _frame):
        raise SystemExit(0)
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)

    w = Watcher(o)
    t0 = time.time()
    pids = sober_pids()
    tail = Tail(not pids or all(_age(p) < 5 for p in pids), t0)
    # when the current Sober was first seen (0 = none yet); one that was already running started that much earlier
    seen = time.monotonic() - min(600, max(_age(p) for p in pids)) if pids else 0
    start = time.monotonic()
    gone = 0                                    # when the last Sober was found gone (0 = one is running or none came yet)
    try:
        while True:
            now = time.time()
            mono = time.monotonic()
            for s in tail.lines():
                w.line(s, now, not gone)        # after Sober ended only failures count (a log copied at exit is not a new game)
            w.tick(now)
            pids = {p for p in pids if os.path.exists("/proc/%d" % p)} or sober_pids()
            if pids:
                if not seen or gone:
                    seen, gone = mono, 0
            elif seen and not gone:             # Sober ended
                time.sleep(0.3)                 # its last lines
                for s in tail.lines():
                    w.line(s, now)
                w.leave(now)
                if mono - seen < QUICK_EXIT and not w.said:
                    w.fail("quick")
                gone = mono
            elif gone:
                if mono - gone > GRACE:
                    return 0
            elif mono - start > START_WAIT:
                if not w.said:
                    w.fail("nostart")
                return 0
            # 주의(성능): 이걸 바꾸면 느려져요 — 켜지는 동안(첫 1분)만 0.5초마다, 그 뒤로는 1초마다 봐요. /proc 전체는 Sober 가 안 보일 때만 훑어요
            time.sleep(0.5 if mono - start < 60 or gone else 1.0)
    finally:
        if w.sess:
            w.account(time.time())
        lock.close()


if __name__ == "__main__":
    sys.exit(main())
