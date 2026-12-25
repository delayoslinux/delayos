#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run under Xvfb. Only a mock Windows handler ever sees --play."""
from pathlib import Path
import os
import shutil
import subprocess as sp
import tempfile
import time

base = Path(__file__).resolve().parents[1]
handler = base / "tests/check-host.exe"
assert "ShellExecute" not in sp.check_output(
    ["x86_64-w64-mingw32-objdump", "-p", handler], text=True)
assert os.environ.get("GDK_BACKEND") == "x11"


def x(*cmd):
    return sp.check_output(["xdotool", *map(str, cmd)], text=True, timeout=5).strip()


def wait_until(fn):
    stop = time.monotonic() + 8
    while time.monotonic() < stop:
        try:
            if val := fn():
                return val
        except (FileNotFoundError, sp.CalledProcessError):
            pass
        time.sleep(.06)
    raise AssertionError("Timeout while waiting for test state")


with tempfile.TemporaryDirectory(prefix="DelayOS test ", dir=base) as folder:
    dest = Path(folder)
    app = dest / "delay-valorant"
    windows = dest / "riot-host.exe"
    events = dest / "riot-host.exe.events"
    shutil.copyfile(handler, windows)
    windows.chmod(0o755)
    shutil.copyfile(base / "delay-valorant", app)
    app.chmod(0o755)
    shutil.copytree(base / "assets", dest / "assets")

    def history():
        return events.read_text().splitlines() if events.exists() else []

    def show(language, method):
        events.unlink(missing_ok=True)
        proc = sp.Popen([app, language])
        try:
            wid = wait_until(lambda: x("search", "--onlyvisible", "--name", "DelayOS.*VALORANT"))
            if method != "retry":
                wait_until(lambda: history() == ["check"])
            time.sleep(.36)
            geo = dict(line.split("=") for line in x("getwindowgeometry", "--shell", wid).splitlines())
            left, top, width, height = [int(geo[k]) for k in ("X", "Y", "WIDTH", "HEIGHT")]
            assert 495 < width < 640 and 240 < height < 360, geo
            x("windowfocus", wid)
            shot = os.environ.get("DELAYOS_CAPTURE")
            if shot:
                from PIL import ImageGrab
                ImageGrab.grab((left, top, left + width, top + height)).save(
                    str(Path(shot) / (language[2:] + "-" + method + ".png")))
            if method == "retry":
                assert history() == []
                shutil.copyfile(handler, windows)
                windows.chmod(0o755)
                x("mousemove", "--window", wid, 105, height - 88, "click", "1")
                wait_until(lambda: history() == ["check"])
                time.sleep(.2)
                x("key", "Escape")
            elif method == "escape":
                x("key", "Escape")
            elif method == "enter":
                x("key", "Return")
            else:
                x("mousemove", "--window", wid, 105, height - 88, "click", "1")
            assert proc.wait(timeout=4) == 0
            assert history() == (["check", "play"] if method in ("click", "enter") else ["check"])
            print(language, method, history())
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=2)

    for arg, code in (("--check", 0), ("--invalid", 64), ("--play", 0)):
        assert sp.run([app, arg], timeout=6, capture_output=True).returncode == code
    assert history() == ["check", "play"]
    assert sp.run([app, "--check"], capture_output=True, timeout=6,
                  env={k: v for k, v in os.environ.items() if k != "WSL_INTEROP"}).returncode == 25
    assert history() == ["check", "play"]
    show("--ko", "click")
    show("--en", "enter")
    show("--ko", "escape")
    windows.unlink()
    show("--ko", "retry")
    print("Desktop and direct-entry tests passed.")
