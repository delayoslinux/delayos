#!/usr/bin/env python3
"""Exercise the popup client without a desktop.

Run from the repository with the Meson build directory as the argument.
The D-Bus traffic stays on a private session bus.
"""
import concurrent.futures
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[1] / "profile/airootfs/usr"


def run_popup_test(build):
    reference = [sys.executable, "-IS", root / "bin/delay-shell"]
    native = [build / "delay-shell-popup"]
    with tempfile.TemporaryFile() as log:
        monitor = sp.Popen(["dbus-monitor", "--session", "interface='org.delayos.Shell'"],
                           stdout=log)
        try:
            for _ in range(200):
                if b"NameLost" in os.pread(log.fileno(), 2048, 0):
                    break
                time.sleep(.01)
            else:
                raise RuntimeError("session monitor did not start")
            for command in (reference, native):
                for op in ("toggle", "show", "hide", "query"):
                    for name in ("start", "commandbar", "controlcenter", "calendar",
                                 "clipboard", "emoji", "perfmode", "start-allapps",
                                 "winx", "allapps", "all"):
                        query = ["한글 test"] if op == "query" else []
                        sp.run([*command, op, name, *query], check=True, timeout=5)
                sp.run([*command, "toggle", "notifications"], check=True, timeout=5)
                for args in (["show", "bad"], ["query", "start"], ["hide"], ["show", "notifications"]):
                    invalid = sp.run([*command, *args], capture_output=True, timeout=5)
                    assert invalid.returncode == 2

            def send(i):
                client = reference if i % 2 else native
                sp.run([*client, "query", "start", str(i)], check=True, timeout=10)

            with concurrent.futures.ThreadPoolExecutor(12) as threads:
                list(threads.map(send, range(100)))
            for _ in range(200):
                data = os.pread(log.fileno(), 131072, 0)
                if data.count(b"interface=org.delayos.Shell;") == 192 and data.endswith(b'"\n'):
                    break
                time.sleep(.01)
        finally:
            monitor.terminate()
            monitor.wait(timeout=5)
        signals = []
        for line in data.decode().splitlines():
            if "interface=org.delayos.Shell;" in line:
                signals.append([line.split("member=")[-1]])
            elif signals and line.startswith("   string "):
                signals[-1].append(line.strip())
        assert len(signals) == 192
        assert signals[:46] == signals[46:92]
        assert signals[44:46] == [
            ["Query", 'string "controlcenter"', 'string "notifications"'],
            ["Toggle", 'string "controlcenter"']]
        assert sorted(signals[92:]) == sorted(
            [["Query", 'string "start"', f'string "{i}"'] for i in range(100)])


if __name__ == "__main__":
    if len(sys.argv) == 2:
        sp.run(["dbus-run-session", "--", sys.executable, __file__,
                sys.argv[1], "--private"], check=True)
    elif len(sys.argv) == 3 and sys.argv[2] == "--private":
        directory = Path(sys.argv[1]).resolve()
        run_popup_test(directory)
    else:
        sys.exit(f"usage: {sys.argv[0]} MESON_BUILD_DIR")
