"""Round-trip and reject damaged media, using the native reader without FUSE."""

import lzma
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def fixture(path, payload, *, bad_offset=False):
    """Write one file split over two XZ blocks and a slice of each boot file."""

    def words(*values):
        return struct.pack(f"<{len(values)}I", *values)

    blocks = [lzma.compress(payload[:8]), lzma.compress(payload[8:])]
    header = words(2, len(blocks[0]), 8, len(blocks[1]), len(payload) - 8, 3)
    header += words(0, int(bad_offset) * 8, len(payload), len(payload), 0)
    header += words(0xFFFFFFFF, 1, 2, 2, 0)
    header += words(0xFFFFFFFE, 0, 1, 1, 0)
    header += words(2)
    for name in (path, b"delayos/pkgs/install.list"):
        header += words(len(name)) + name + words(3, 0, 1, 2)
    index = lzma.compress(header)
    return b"DLYPAK01" + words(len(index), len(header)) + index + b"".join(blocks)


def test(reader, temp):
    vol = temp / "volume"
    boot = temp / "kernel"
    rd = temp / "ramdisk"
    boot.write_bytes(b"abcd")
    rd.write_bytes(b"KLMN")
    path = b"arch/x86_64/airootfs.sfs"
    payload = b"delayos-block"
    blob = fixture(path, payload)

    def invoke(*args, ok):
        p = subprocess.run(
            [reader, vol, boot, rd, *args], capture_output=True, timeout=15
        )
        if p.returncode != (0 if ok else 1):
            raise RuntimeError((args, p.returncode, p.stderr))
        return p.stdout

    vol.write_bytes(blob)
    expected = payload + b"bcK"
    listing = invoke("--list", ok=True).splitlines()
    if len(listing) != 2 or listing[0] != str(len(expected)).encode() + b" " + path:
        raise ValueError("invalid catalog")
    if invoke("--cat", "/" + path.decode(), ok=True) != expected:
        raise ValueError("bad cross-block read")
    invoke("--cat", "/missing", ok=False)
    for damaged in (
        blob[1:],
        blob[:-4],
        blob[:-1] + bytes([blob[-1] ^ 1]),
        fixture(b"delayos/../bad", payload),
        fixture(path, payload, bad_offset=True),
    ):
        vol.write_bytes(damaged)
        invoke("--cat", "/" + path.decode(), ok=False)
    print("Catalog, cross-block reads, boot references and six negative cases passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]).resolve(strict=True), Path(tmp))
