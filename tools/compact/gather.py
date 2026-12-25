"""Map raw SquashFS extents, use boot-file slices for duplicate data, and
only transform Zstandard objects whose original bytes can be recovered."""

from pathlib import Path
import os
import json
import io
import tarfile
import concurrent.futures as futures
import collections
import mmap
import re
import struct
from compression import zstd
from hashlib import sha256

base = Path(os.environ["TRIAL"])
base.mkdir(exist_ok=True)
(base / "raw").mkdir(exist_ok=True)


def repack(b, l):
    return zstd.compress(
        b,
        options={
            zstd.CompressionParameter.compression_level: l % 100,
            zstd.CompressionParameter.nb_workers: l // 100,
            zstd.CompressionParameter.checksum_flag: 1,
        },
    )


def inflate(name, b):
    d = zstd.decompress(b)
    for l in [3, 119, 19] if re.search(r"7\.4\.\d+-\d+-delayos", name) else [119, 19, 3]:
        if repack(d, l) == b:
            return d, l
    return b, 0


objects = []
uniq = {}
filelist = []
groups = collections.defaultdict(list)
files = {}
stats = collections.Counter()
pending = collections.deque()
ex = futures.ThreadPoolExecutor(min(10, int(os.environ.get("JOBS", "4"))))
warm = (
    set(json.loads(Path(os.environ["BOOT_FILES"]).read_text()))
    if os.getenv("BOOT_FILES")
    else set()
)


def put(i, kind, name, b, l):
    if l:
        name = name[:-4]
    ext = name.rsplit(".", 1)[-1]
    short = name.rsplit("/", 1)[-1].lower()
    if kind == "meta":
        g = "meta"
    elif ext == "ko":
        g = "modules"
    elif b[:4] == b"\x28\xb5\x2f\xfd" and ext == "zst":
        g = "zst"
    elif "/firmware/" in name:
        g = "fw"
    elif ext in ("ttf", "ttc", "otf", "woff", "woff2"):
        g = "fonts"
    elif kind == "offline":
        g = "wine" if ("wine" in name or "proton" in name) else "medium"
        if g == "wine" and ("gecko" in name or "mono/" in name):
            g = "gecko-mono"
    elif kind == "re":
        g = "rescue"
    elif "vmlinuz" in short or kind == "eac":
        g = "kernel"
    elif b[:4] == b"\x7fELF":
        if "libLLVM" in name:
            g = "llvm"
        elif "libvulkan" in name or "libgallium" in name or "/dri/" in name:
            g = "mesa"
        elif "libQt" in name or "libKF" in name or "/qt6/" in name:
            g = "qt"
        elif "/lib32/" in name:
            g = "lib32"
        elif "/bin/" in name:
            g = "bin"
        else:
            g = "lib"
    elif ext in ("png", "jpg", "jpeg", "gz", "xz", "webp", "svgz"):
        g = "image"
    elif "python3." in name:
        g = "python"
    else:
        g = "data"
    if g not in files:
        files[g] = (base / "raw" / (g + ".raw")).open("wb")
    out = files[g]
    off = out.tell()
    out.write(b)
    groups[g].append(((name not in warm, i), off, len(b), i, l))
    stats[g] += len(b)


def take():
    i, kind, name, job = pending.popleft()
    d, l = job.result()
    levels[digests[i]] = l
    put(i, kind, name, d, l)


src = Path(os.environ["STAGE"])
initrd = (src / "boot/initramfs-linux-delayos.img").read_bytes()
kernel = (src / "boot/vmlinuz-linux-delayos").read_bytes()


def early(data):
    pos = 0
    while data[pos : pos + 6] in {b"070701", b"070702"}:
        n = int(data[pos + 54 : pos + 62], 16)
        s = int(data[pos + 94 : pos + 102], 16)
        name = data[pos + 110 : pos + 109 + s].decode(errors="surrogateescape")
        pos = (pos + 110 + s + 3) & ~3
        if name == "TRAILER!!!":
            break
        if n:
            yield name, pos, n
        pos = (pos + n + 3) & ~3


bootmap = {
    sha256(initrd[o : o + n]).digest(): ("initrd", o, n, 0)
    for _, o, n in early(initrd)
    if n >= 64
}
bootmap[sha256(kernel).digest()] = ("kernelboot", 0, len(kernel), 0)
length = []
digests = []
names = []
cached = Path("levels.json")
levels = json.loads(cached.read_text()) if cached.is_file() else {}
external = 0


def add(kind, name, b):
    global external
    if not b:
        return
    if (
        name.endswith("/vmlinuz")
        and len(b) > 65536
        and len(b) < len(kernel)
        and b[4096:] == kernel[4096 : len(b)]
    ):
        tail = b[4096:]
        bootmap[sha256(tail).digest()] = ("kernelboot", 4096, len(tail), 0)
        add("meta", "head", b[:4096])
        add("meta", "tail", tail)
        return
    if name.endswith(".pkg.tar"):
        cur = 0
        with tarfile.open(fileobj=io.BytesIO(b), mode="r:") as tf:
            for t in tf:
                if not t.isfile() or not t.size or t.sparse:
                    continue
                assert t.offset_data >= cur
                add("meta", "hdr", b[cur : t.offset_data])
                cur = t.offset_data + t.size
                add(
                    "eac" if "eac-pkgs" in name else "offline",
                    t.name,
                    b[t.offset_data : cur],
                )
        add("meta", "tail", b[cur:])
        return
    dig = sha256(b).digest()
    if dig in uniq:
        ids.append(uniq[dig])
        return
    i = len(objects)
    objects.append(None)
    uniq[dig] = i
    ids.append(i)
    length.append(len(b))
    digests.append(dig.hex())
    names.append(name)
    if "/intel-ucode/" in name or "/amd-ucode/" in name:
        pos = initrd.find(b)
        if pos >= 0:
            bootmap[dig] = ("initrd", pos, len(b), 0)
    if dig in bootmap:
        objects[i] = bootmap[dig]
        external += len(b)
        return
    if dig.hex() in levels:
        l = levels[dig.hex()]
        put(i, kind, name, zstd.decompress(b) if l else b, l)
        return
    if name.endswith(".zst") and b[:4] == b"\x28\xb5\x2f\xfd":
        pending.append((i, kind, name, ex.submit(inflate, name, b)))
        if len(pending) >= 64:
            take()
    else:
        put(i, kind, name, b, 0)


rx = re.compile(rb"^(.*?) R \d+ [0-7]+ \d+ \d+ (\d+) (\d+) (\d+)$")
for kind, sfs_path, pf in [
    ("live", src / "live-raw.sfs", src / "live.pf"),
    ("re", src / "re-raw.sfs", src / "re.pf"),
]:
    ids = []
    with open(pf, "rb") as fi, open(sfs_path, "rb") as fr:
        rows = []
        for line in fi:
            if line.startswith(b"# START OF DATA"):
                break
            if m := rx.match(line):
                rows.append(
                    (m[1].decode("utf-8", "surrogateescape"), int(m[2]), int(m[3]))
                )
        assert fi.read(2) == b"#\n"
        head = fi.tell()
        mm = mmap.mmap(fi.fileno(), 0, access=mmap.ACCESS_READ)
        rs = mmap.mmap(fr.fileno(), 0, access=mmap.ACCESS_READ)
        seen = set()
        cur = 96
        tail = struct.unpack_from("<Q", rs, 64)[0]
        add("meta", "head", rs[:96])
        for name, n, off in sorted(rows, key=lambda x: x[2]):
            if n == 0:
                continue
            b = mm[head + off : head + off + n]
            key = sha256(b).digest()
            if key in seen:
                continue
            seen.add(key)
            assert rs[cur : cur + n] == b, (cur, name, n, off)
            cur += n
            add(kind, name, b)
        assert tail == cur, (tail, cur)
        add("meta", "end", rs[cur:])
        filelist.append(
            [
                (
                    "arch/x86_64/airootfs.sfs"
                    if kind == "live"
                    else "delayos/recovery/delayos-re/x86_64/airootfs.sfs"
                ),
                sha256(rs).hexdigest(),
                len(rs),
                ids,
            ]
        )
        mm.close()
        rs.close()
        print("mapped", kind, cur, len(ids), flush=True)
for path in sorted((src / "recovery").rglob("*")):
    if not path.is_file() or path.name in ("airootfs.sfs", ".stamp"):
        continue
    b = path.read_bytes()
    ids = []
    if path.suffix == ".img":
        pos = 0
        for name, off, size in early(b):
            add("meta", "hdr", b[pos:off])
            add("re", name, b[off : off + size])
            pos = off + size
        add("meta", "hdr", b[pos:])
    else:
        add("meta", "small", b)
    filelist.append(
        [
            "delayos/recovery/delayos-re/" + str(path.relative_to(src / "recovery")),
            sha256(b).hexdigest(),
            len(b),
            ids,
        ]
    )
for path in sorted((src / "pkgs").iterdir()):
    if path.name.startswith("delayos-medium.files"):
        continue
    assert path.is_file() and not path.is_symlink()
    ids = []
    b = path.read_bytes()
    add("offline", path.name, b)
    filelist.append(["delayos/pkgs/" + path.name, sha256(b).hexdigest(), len(b), ids])
while pending:
    take()
ex.shutdown()
cached.write_text(json.dumps(levels))
print("external", external, flush=True)
for g, out in files.items():
    out.close()
    raw = Path(out.name)
    print(g, stats[g], flush=True)
    with raw.open("rb") as fi, (base / "raw" / g).open("wb") as dest:
        buf = mmap.mmap(fi.fileno(), 0, access=mmap.ACCESS_READ)
        for key, off, n, i, l in sorted(groups[g]):
            objects[i] = (g, dest.tell(), n, l)
            dest.write(buf[off : off + n])
        buf.close()
    raw.unlink()
assert all(objects)
for entry in filelist:
    assert sum(length[x] for x in entry[-1]) == entry[2]
objects = [list(x) + [n] for x, n in zip(objects, length)]
(base / "names").write_text(json.dumps(names))
(base / "raw/index").write_text(
    json.dumps(
        dict(files=filelist, block=objects, groups=list(groups)), separators=(",", ":")
    )
)
print(
    "complete",
    len(filelist),
    sum(f[2] for f in filelist),
    len(objects),
    sum(stats.values()),
)
