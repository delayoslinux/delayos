#!/usr/bin/python3
# 하는 일: 앱이 켜지는 시간, 입력 반응 시간, 가만히 있을 때의 CPU 사용을 재는 측정 도구예요.
# 부르는 곳: tools/vm/meas-idle.sh와 개발자가 직접 실행. 앱 코드에서는 부르지 않고 ISO에도 들어가지 않아요.
"""DelayOS UI benchmark: how long the shell and the apps make the user wait.

Run inside a DelayOS Plasma (Wayland) session, as the logged-in user. Standard library only (the `tm`
test also needs PySide6, which the apps need anyway). Nothing here changes the system.

  uibench.py launch [-n 5] [--cold] -- delay-calc
        Start to first frame: time from exec until the program commits its first buffer to the
        compositor (WAYLAND_DEBUG protocol log; works for any Wayland program, also Konsole).
        --cold drops the page cache before every start (needs root or password-less sudo).
  uibench.py record -o calc.log -- delay-calc
        Run a program with the protocol log written to a file; click and type in it, then close it.
        For plasmashell:  uibench.py record -o shell.log -- plasmashell --replace
  uibench.py latency calc.log [-v]
        Input to frame: for every mouse button and key event in a recorded log, the time until the
        program committed the next new buffer (what the program adds; the compositor then needs up
        to one refresh interval to show it).
  uibench.py idle [-t 30] delay-calc plasmashell kwin_wayland 1234
        CPU %, wake-ups per second, threads, RSS and PSS of processes (by name or pid) over -t seconds.
  uibench.py tm [-n 30]
        작업 관리자 refresh cost: time per /proc sweep and per model update, list sorted by name and by CPU.
  uibench.py cmd [-n 5] -- /usr/local/bin/delay-gamemode toggle
        Wall time of a command (Gaming mode switch, delay-shell, ...).

All times in ms. `launch`, `tm` and `cmd` print median, min and max over the runs.
"""
import os
import re
import signal
import subprocess
import sys
import time

LINE = re.compile(r"^\[\s*([0-9:]+)\.(\d+)\]\s+(?:\{[^}]*\}\s*)?(->)?\s*([a-z_0-9]+)[#@](\d+)\.([a-z_0-9]+)\((.*)\)")
DAY = 86400 * 1000000
HZ = os.sysconf("SC_CLK_TCK")
PAGE = os.sysconf("SC_PAGE_SIZE")


def stats(v):
    v = sorted(v)
    if not v:
        return "no samples"
    med = v[len(v) // 2] if len(v) % 2 else (v[len(v) // 2 - 1] + v[len(v) // 2]) / 2
    p95 = v[min(len(v) - 1, int(len(v) * 0.95))]
    return "median %.2f  min %.2f  p95 %.2f  max %.2f  (n=%d)" % (med, v[0], p95, v[-1], len(v))


def split_cmd(argv):
    if "--" in argv:
        i = argv.index("--")
        return argv[:i], argv[i + 1:]
    return argv, []


def opt(args, name, default, cast=str):
    if name in args:
        i = args.index(name)
        v = cast(args[i + 1])
        del args[i:i + 2]
        return v
    return default


def drop_caches():
    try:
        os.sync()
        with open("/proc/sys/vm/drop_caches", "w") as f:
            f.write("3\n")
        return True
    except OSError:
        return subprocess.call(["sudo", "-n", "sh", "-c", "sync; echo 3 > /proc/sys/vm/drop_caches"],
                               stderr=subprocess.DEVNULL) == 0


def parse(line):
    """(time in µs, modulus of that clock, is_request, interface, object id, message, arguments).
    libwayland prints "[HH:MM:SS.µs]" (UTC time of day; since 1.23) or "[ms.µs]" (wall clock cut to 32 bits)."""
    m = LINE.match(line)
    if not m:
        return None
    a = m.group(1)
    if ":" in a:
        h, mi, s = a.split(":")
        ts, mod = (int(h) * 3600 + int(mi) * 60 + int(s)) * 1000000 + int(m.group(2)), DAY
    else:
        ts, mod = int(a) * 1000 + int(m.group(2)), 1 << 32
    return ts, mod, bool(m.group(3)), m.group(4), m.group(5), m.group(6), m.group(7)


# ---------------------------------------------------------------- launch
def first_frame(cmd, timeout=30.0):
    """ms from just before exec to the first wl_surface.commit that carries a buffer."""
    env = dict(os.environ, WAYLAND_DEBUG="1")
    name = os.path.basename(cmd[0])
    before = set(find_pids(name))      # the app may run in a fork of the pre-started interpreter, not under us
    t0 = time.time()
    p = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, start_new_session=True)
    t0us = int(t0 * 1e6)
    attached = set()
    result = None
    deadline = time.monotonic() + timeout
    try:
        for raw in p.stderr:
            ev = parse(raw.decode("utf-8", "replace"))
            if ev:
                ts, mod, req, iface, oid, msg, args = ev
                if req and iface == "wl_surface":
                    if msg == "attach" and not args.startswith("nil"):
                        attached.add(oid)
                    elif msg == "commit" and oid in attached:
                        arrival = (time.time() - t0) * 1000.0
                        logged = ((ts - t0us) % mod) / 1000.0
                        # 로그의 시계가 우리 시계와 50ms 안에서 맞을 때만 로그 값을 믿어요.
                        # the log's clock is the wall clock modulo something; trust it when it agrees with ours
                        result = logged if 0 <= arrival - logged < 50 else arrival
                        break
            if time.monotonic() > deadline:
                break
    finally:
        time.sleep(0.4)                      # let it finish its start-up before it is closed
        try:
            os.killpg(p.pid, signal.SIGTERM)
        except OSError:
            pass
        try:
            p.stderr.close()
        except OSError:
            pass
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except OSError:
                pass
            p.wait()
        for pid in set(find_pids(name)) - before:
            try:
                os.kill(pid, signal.SIGTERM)
            except OSError:
                pass
    return result


def cmd_launch(argv):
    args, cmd = split_cmd(argv)
    n = opt(args, "-n", 5, int)
    cold = "--cold" in args
    if not cmd:
        sys.exit("usage: uibench.py launch [-n N] [--cold] -- COMMAND ...")
    out = []
    for i in range(n):
        if cold and not drop_caches():
            sys.exit("--cold needs root or password-less sudo")
        r = first_frame(cmd)
        print("  run %d: %s" % (i + 1, "%.1f ms" % r if r is not None else "no frame"), flush=True)
        if r is not None:
            out.append(r)
        time.sleep(0.6)
    print("%s first frame%s: %s" % (" ".join(cmd), " (cold)" if cold else "", stats(out)))


# ---------------------------------------------------------------- record / latency
def cmd_record(argv):
    args, cmd = split_cmd(argv)
    path = opt(args, "-o", "wayland.log")
    if not cmd:
        sys.exit("usage: uibench.py record -o FILE -- COMMAND ...")
    with open(path, "wb") as f:
        rc = subprocess.call(cmd, env=dict(os.environ, WAYLAND_DEBUG="1"), stderr=f)
    print("log written to %s (exit code %d)" % (path, rc))


def cmd_latency(argv):
    if not argv:
        sys.exit("usage: uibench.py latency LOGFILE")
    pending = []                 # (kind, time) of input events still waiting for a frame
    attached = set()
    res = {}
    with open(argv[0], encoding="utf-8", errors="replace") as f:
        for line in f:
            ev = parse(line)
            if not ev:
                continue
            ts, mod, req, iface, oid, msg, args = ev
            if not req:
                a = [x.strip() for x in args.split(",")]
                if iface == "wl_pointer" and msg == "button" and len(a) >= 4:
                    pending.append(("mouse press" if a[3] == "1" else "mouse release", ts))
                elif iface == "wl_keyboard" and msg == "key" and len(a) >= 4:
                    pending.append(("key press" if a[3] == "1" else "key release", ts))
                elif iface == "wl_pointer" and msg in ("enter", "leave"):
                    pending.append(("pointer " + msg, ts))
            elif iface == "wl_surface":
                if msg == "attach" and not args.startswith("nil"):
                    attached.add(oid)
                elif msg == "commit" and oid in attached:
                    attached.discard(oid)
                    for kind, t in pending:
                        d = ((ts - t) % mod) / 1000.0
                        if d < 1000:                      # later than a second: not an answer to this event
                            res.setdefault(kind, []).append(d)
                    pending = []
    if not res:
        print("no input events followed by a frame in this log")
    for kind in sorted(res):
        print("%-14s -> next frame committed: %s" % (kind, stats(res[kind])))
        if "-v" in argv:
            print("               in order: " + " ".join("%.1f" % d for d in res[kind]))


# ---------------------------------------------------------------- idle
def find_pids(what):
    if what.isdigit():
        return [int(what)]
    out = []
    for d in os.listdir("/proc"):
        if not d.isdigit() or int(d) == os.getpid():
            continue
        try:
            with open("/proc/%s/comm" % d) as f:
                comm = f.read().strip()
            with open("/proc/%s/cmdline" % d, "rb") as f:
                cmdline = f.read().replace(b"\0", b" ").decode("utf-8", "replace")
        except OSError:
            continue
        if comm == what[:15] or (" " + cmdline).find("/" + what + " ") >= 0 or cmdline.startswith(what + " "):
            if "uibench" not in cmdline:
                out.append(int(d))
    return out


def proc_sample(pid):
    with open("/proc/%d/stat" % pid, "rb") as f:
        fs = f.read().rsplit(b")", 1)[1].split()
    cpu = (int(fs[11]) + int(fs[12])) / HZ
    threads = int(fs[17])
    wake = 0
    for t in os.listdir("/proc/%d/task" % pid):
        try:
            with open("/proc/%d/task/%s/status" % (pid, t)) as f:
                for line in f:
                    if line.startswith("voluntary_ctxt_switches"):
                        wake += int(line.split()[1])
        except OSError:
            pass
    rss = pss = 0
    try:
        with open("/proc/%d/smaps_rollup" % pid) as f:
            for line in f:
                if line.startswith("Rss:"):
                    rss = int(line.split()[1])
                elif line.startswith("Pss:"):
                    pss = int(line.split()[1])
    except OSError:
        with open("/proc/%d/statm" % pid) as f:
            rss = int(f.read().split()[1]) * PAGE // 1024
    return cpu, wake, threads, rss, pss


def cmd_idle(argv):
    secs = opt(argv, "-t", 30.0, float)
    targets = []
    for w in argv:
        for pid in find_pids(w):
            targets.append((w, pid))
    if not targets:
        sys.exit("no such process")
    a = {}
    for w, pid in targets:
        try:
            a[pid] = proc_sample(pid)
        except OSError:
            pass
    t0 = time.monotonic()
    time.sleep(secs)
    dt = time.monotonic() - t0
    print("%-22s %7s %8s %9s %8s %8s %8s" % ("process", "pid", "CPU %", "wake/s", "threads", "RSS MB", "PSS MB"))
    for w, pid in targets:
        try:
            b = proc_sample(pid)
        except OSError:
            continue
        if pid not in a:
            continue
        print("%-22s %7d %8.3f %9.1f %8d %8.1f %8.1f" % (w[:22], pid, (b[0] - a[pid][0]) / dt * 100.0,
                                                          (b[1] - a[pid][1]) / dt, b[2], b[3] / 1024.0, b[4] / 1024.0))


# ---------------------------------------------------------------- task manager refresh
def cmd_tm(argv):
    n = opt(argv, "-n", 30, int)
    apps = opt(argv, "--apps", "/usr/share/delayos/apps")
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    sys.path[:0] = [os.path.join(apps, "taskmanager"), os.path.join(apps, "common")]
    from PySide6.QtCore import QCoreApplication
    app = QCoreApplication.instance() or QCoreApplication(sys.argv[:1])
    import main as tm
    b = tm.Backend()
    threaded = hasattr(b, "_ingest")
    if threaded:
        while b._busy:                        # the sweep the constructor started
            time.sleep(0.005)
        b._ingest()
    else:
        b.tick()
    b._page = "processes"
    print("processes shown: %d, rows: %d, backend: %s" % (len(b._procs), b.model.rowCount(),
                                                          "worker thread + GUI update" if threaded else "all on the GUI thread"))
    for label, sort in (("sorted by name", None), ("sorted by CPU", "cpu")):
        if sort:
            b.sortBy(sort)
        sweep, gui = [], []
        for _ in range(n):
            time.sleep(0.05)
            t0 = time.perf_counter()
            if threaded:
                procs, totals = b.sampler.sweep()
                perf = b._sample_perf(procs, totals)
                t1 = time.perf_counter()
                b._pending = (procs, totals, perf)
                b._ingest()
                t2 = time.perf_counter()
                sweep.append((t1 - t0) * 1000.0)
                gui.append((t2 - t1) * 1000.0)
            else:
                b.tick()
                gui.append((time.perf_counter() - t0) * 1000.0)
        if threaded:
            print("%-15s worker thread (/proc sweep): %s" % (label, stats(sweep)))
        print("%-15s GUI thread per refresh:      %s" % (label, stats(gui)))
    b.shutdown()
    del app


# ---------------------------------------------------------------- generic command
def cmd_cmd(argv):
    args, cmd = split_cmd(argv)
    n = opt(args, "-n", 5, int)
    if not cmd:
        sys.exit("usage: uibench.py cmd [-n N] -- COMMAND ...")
    out = []
    for _ in range(n):
        t0 = time.perf_counter()
        subprocess.call(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out.append((time.perf_counter() - t0) * 1000.0)
        time.sleep(0.3)
    print("%s: %s" % (" ".join(cmd), stats(out)))


def main():
    cmds = {"launch": cmd_launch, "record": cmd_record, "latency": cmd_latency, "idle": cmd_idle,
            "tm": cmd_tm, "cmd": cmd_cmd}
    if len(sys.argv) < 2 or sys.argv[1] not in cmds:
        sys.exit(__doc__)
    cmds[sys.argv[1]](sys.argv[2:])


if __name__ == "__main__":
    main()
