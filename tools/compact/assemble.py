#!/usr/bin/env python3
# Build a read-only, indexed volume for the live initramfs. No filesystem extraction at boot.
import os
import json
import struct
import lzma
import shutil
import hashlib
import bisect
import collections
from pathlib import Path

base = Path(os.environ["TRIAL"])
stage = Path(os.environ["STAGE"])
cache = Path("cache")
m = json.loads((base / "raw/index").read_bytes())
m["files"] = [p for p in m["files"] if not p[0].endswith("/.stamp")]
chunks = json.loads((base / "chunks.json").read_bytes())
dest = base / "outer"
dest.mkdir(exist_ok=True)
meta = bytearray()


def u(x):
    meta.extend(struct.pack("<I", x))


def name(s):
    b = s.encode()
    u(len(b))
    meta.extend(b)


# Virtual checksum matches the *inner* filesystem. External media tools use the outer checksum.
sfs = stage / "live-raw.sfs"
with sfs.open("rb") as fd:
    digest = hashlib.file_digest(fd, "sha512").hexdigest()
cs = (digest + "  airootfs.sfs\n").encode()
packed = lzma.compress(cs, check=lzma.CHECK_CRC32)
key = hashlib.sha256(packed).hexdigest() + ".xz"
(cache / key).write_bytes(packed)
chunks.append(("checksum", 0, len(cs), key, len(packed)))
m["files"].append(
    [
        "arch/x86_64/airootfs.sha512",
        hashlib.sha256(cs).hexdigest(),
        len(cs),
        [len(m["block"])],
    ]
)
m["block"].append(["checksum", 0, len(cs), 0, len(cs)])
parts = collections.defaultdict(list)
u(len(chunks))
for i, (g, start, n, key, c) in enumerate(chunks):
    parts[g].append((start, i))
    u(c)
    u(n)
print("chunks", len(chunks), sum(e[-1] for e in chunks))
u(len(m["block"]))
for g, off, n, l, nstored in m["block"]:
    if g == "kernelboot":
        i = 0xFFFFFFFF
    elif g == "initrd":
        i = 0xFFFFFFFE
    else:
        entries = parts[g]
        j = bisect.bisect_right(entries, (off, 1 << 40)) - 1
        assert j >= 0
        begin, i = entries[j]
        off -= begin
        last = chunks[entries[-1][1]]
        assert off + begin + n <= last[1] + last[2]
    u(i)
    u(off)
    u(n)
    u(nstored)
    u(l)
u(len(m["files"]))
checks = []
for relpath, sha, size, vec in m["files"]:
    name(relpath)
    u(len(vec))
    meta.extend(struct.pack("<%dI" % len(vec), *vec))
    checks.append(sha + "  " + relpath)
(base / "SHA256SUMS").write_text("\n".join(checks) + "\n")
head = lzma.compress(meta, preset=7, check=lzma.CHECK_CRC64)
with (dest / "delayos.media").open("wb") as out:
    out.write(struct.pack("<8sII", b"DLYPAK01", len(head), len(meta)))
    out.write(head)
    for g, o, n, key, c in chunks:
        f = cache / key
        assert f.stat().st_size == c
        with f.open("rb") as fi:
            shutil.copyfileobj(fi, out)
    print("index", len(head), "size", out.tell(), flush=True)
