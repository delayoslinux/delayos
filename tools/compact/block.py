"""Compress independent, bounded XZ chunks for on-demand reads."""

from pathlib import Path
import concurrent.futures as futures
import json
import os
import lzma
import hashlib
import collections

base = Path(os.environ["TRIAL"])
dest = base / "chunks"
dest.mkdir(exist_ok=True)
src = base / "raw"
cache = Path("cache")
cache.mkdir(exist_ok=True)


def compress(arg):
    g, start, n, bcj = arg
    with (src / g).open("rb") as f:
        f.seek(start)
        data = f.read(n)
    key = hashlib.sha256(data).hexdigest() + str(int(bcj)) + ".xz"
    out = cache / key
    if not out.exists():
        filters = [{"id": lzma.FILTER_X86}] if bcj else []
        filters.append(
            dict(
                id=lzma.FILTER_LZMA2,
                preset=8 | lzma.PRESET_EXTREME,
                dict_size=max(1 << 20, 1 << (len(data) - 1).bit_length()),
            )
        )
        blob = lzma.compress(data, check=lzma.CHECK_CRC32, filters=filters)
        tmp = out.with_suffix(".partial" + str(start) + g)
        tmp.write_bytes(blob)
        tmp.replace(out)
    return (g, start, len(data), key, out.stat().st_size)


groups = json.load((src / "index").open())["groups"]
jobs = []
sizes = json.loads(os.getenv("SIZES", "{}"))
for g in groups:
    s = (src / g).stat().st_size
    block = (
        sizes.get(
            g,
            16
            if g
            in (
                "wine",
                "fw",
                "medium",
                "modules",
                "gecko-mono",
                "kernel",
                "zst",
                "image",
                "rescue",
                "fonts",
            )
            else 4,
        )
        * 1024**2
    )
    jobs.extend(
        (
            g,
            i,
            block,
            g not in ("data", "fw", "fonts", "image", "python", "zst", "meta"),
        )
        for i in range(0, s, block)
    )
print("starting", len(jobs), sizes, flush=True)
with futures.ThreadPoolExecutor(int(os.getenv("JOBS", "16"))) as ex:
    tasks = {ex.submit(compress, j): j for j in jobs}
    done = []
    stats = collections.Counter()
    for t in futures.as_completed(tasks):
        r = t.result()
        done.append(r)
        stats[r[0]] += r[-1]
        if len(done) % 100 == 0:
            print(len(done), sum(stats.values()), flush=True)
print(stats, flush=True)
print("Total", sum(stats.values()), flush=True)
(base / "chunks.json").write_text(json.dumps(sorted(done)))
