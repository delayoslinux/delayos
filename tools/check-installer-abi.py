#!/usr/bin/env python3
"""Reject a mismatched live installer before final ISO processing. Never run image code."""
import os
from pathlib import Path
import re
import subprocess
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check(root):
    root = root.resolve(strict=True)
    require(root.is_dir() and root != Path("/"), "expected a staged root directory")

    def dynamic(name):
        path = (root / name).resolve(strict=True)
        require(path.is_relative_to(root) and path.is_file(), f"invalid image path {name}")
        data = subprocess.check_output(
            ["readelf", "-W", "-d", str(path)], text=True, timeout=12,
            env={"LC_ALL": "C", "PATH": "/usr/bin:/bin"})
        return re.findall(r"\((NEEDED|SONAME)\)[^\n]*?\[([^]\n]+)\]", data)

    def needed(name, library):
        entries = [v for k, v in dynamic(name)
                   if k == "NEEDED" and v.startswith(library + ".so")]
        require(len(entries) == 1 and re.fullmatch(
            re.escape(library) + r"\.so(?:\.[0-9]+)+", entries[0]),
            f"{name} has unexpected {library} dependencies {entries}")
        return entries[0]

    def verify_provider(soname):
        actual = [v for k, v in dynamic("usr/lib/" + soname) if k == "SONAME"]
        require(actual == [soname], f"{soname} resolves to {actual}")

    calamares = needed("usr/bin/calamares", "libcalamares")
    verify_provider(calamares)
    modules = "usr/lib/calamares/modules/"
    plugins = "usr/lib/qt6/plugins/kpmcore/"
    consumers = [
        "usr/lib/" + calamares,
        modules + "partition/libcalamares_viewmodule_partition.so",
        modules + "fsresizer/libcalamares_job_fsresizer.so",
        "usr/bin/partitionmanager",
        plugins + "pmsfdiskbackendplugin.so",
        plugins + "pmdummybackendplugin.so",
    ]
    required = {path: needed(path, "libkpmcore") for path in consumers}
    require(len(set(required.values())) == 1,
            "mixed kpmcore dependencies\n" + "\n".join(
                f"  {path} needs {lib}" for path, lib in required.items()))
    soname = required[consumers[0]]
    verify_provider(soname)
    print(f"Verified {calamares} and {soname} in the live image ({len(consumers)} consumers)")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: check-installer-abi.py STAGED_ROOT")
    try:
        check(Path(sys.argv[1]))
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(f"Installer ABI check failed: {error}")
