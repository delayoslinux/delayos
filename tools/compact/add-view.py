from pathlib import Path
import subprocess as sp
import os
import lzma

src = Path(os.environ["STAGE"])
base = (src / "boot/initramfs-linux-delayos.img").read_bytes()
out = Path("ready")
out.mkdir(exist_ok=True)
d = base[base.index(b"\xfd7zXZ\x00") :]
raw = lzma.decompress(d)
hook = sp.check_output(["bsdtar", "-xOf", "-", "hooks/archiso"], input=raw).decode()
point = '    _mnt_fs "${fs_img}" "/run/archiso/airootfs"'
assert hook.count(point) == 1
hook = hook.replace(point, Path("src/hook-insert.sh").read_text() + "\n" + point)
sp.run(["bash", "-n"], input=hook.encode(), check=True)
b = bytearray()
ino = 300000


def add(name, data, mode):
    global ino
    ino += 1
    name = name.encode() + b"\0"
    hdr = (ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name), 0)
    b.extend(b"070701" + b"".join(f"{v:08x}".encode() for v in hdr) + name)
    b.extend(b"\0" * (-len(b) % 4))
    b.extend(data)
    b.extend(b"\0" * (-len(b) % 4))


add("hooks/archiso", hook.encode(), 0o100755)
# Keep the seed's early microcode and offsets intact. Standard VGA needs
# native modesetting before Plymouth writes the first firmware frame.
display = sp.check_output(["bsdtar", "-xOf", "-", "hooks/plymouth"], input=raw).decode()
drivers = list(
    (src / "tree/usr/lib/modules").glob("*/kernel/drivers/gpu/drm/tiny/bochs.ko.zst")
)
if len(drivers) == 1 and b"/bochs.ko" not in raw:
    point = "run_hook() {"
    assert display.count(point) == 1
    display = display.replace(
        point, point + "\n" + Path("src/early-display.sh").read_text()
    )
    sp.run(["bash", "-n"], input=display.encode(), check=True)
    add("hooks/plymouth", display.encode(), 0o100755)
    add(
        "usr/lib/delay-bochs.ko",
        sp.check_output(["zstd", "-qdc", drivers[0]]),
        0o100644,
    )
add("usr/bin/delay-media", Path("delay-media").read_bytes(), 0o100755)
for name in (
    "libfuse3.so.4",
    "libstdc++.so.6",
    "liburing.so.2",
    "libnuma.so.1",
    "libm.so.6",
):
    if ("usr/lib/" + name + "\0").encode() not in raw:
        add("usr/lib/" + name, (src / "tree/usr/lib" / name).read_bytes(), 0o100755)
add("TRAILER!!!", b"", 0)
b.extend(b"\0" * (-len(b) % 512))
extra = lzma.compress(
    b,
    check=lzma.CHECK_CRC32,
    filters=[{"id": lzma.FILTER_X86}, {"id": lzma.FILTER_LZMA2, "preset": 6}],
)
assert len(base) % 4 == 0
(out / "initramfs-linux-delayos.img").write_bytes(base + extra)
print("original", len(base), "extra", len(extra), "total", len(base) + len(extra))
