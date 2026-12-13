#!/usr/bin/env python3
# 하는 일: 파일 탐색기 C++ 뒷단(delay-files-core-test)과 파이썬판(main.py Backend, fileops.py, transfer.py)에
#          같은 일을 시켜 결과를 비교해요. 같은 모양의 시험 폴더 두 벌을 만들어 한쪽은 C++, 한쪽은 파이썬으로
#          작업하고 메시지·선택·실행 취소 기록·남은 파일·휴지통을 견줘요. 고친 버그(tar 경로 탈출 등)는 "고친 점"으로 따로 확인해요.
# 부르는 곳: VM 에서 개발자가: python3 files_core_cmp.py /path/to/delay-files-core-test [ko|en]
#          (DelayOS 가 설치된 VM: /usr/share/delayos/apps/files 와 PySide6 가 있어야 해요)
import hashlib
import json
import re
import os
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

STRERRORS = {os.strerror(i) for i in range(1, 134)}
CORE = os.path.abspath(sys.argv[1])
LANG = sys.argv[2] if len(sys.argv) > 2 else "ko"
os.environ["DELAYOS_LANG"] = "ko_KR" if LANG == "ko" else "en_US"
os.environ["LANG"] = "ko_KR.UTF-8" if LANG == "ko" else "en_US.UTF-8"
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
FILES = os.environ.get("FCC_FILES", "/usr/share/delayos/apps/files")
COMMON = os.environ.get("FCC_COMMON", "/usr/share/delayos/apps/common")
ROOT = tempfile.mkdtemp(prefix="fcc-")
FAILS, PASSES, FIXED, KNOWN = [], [0], [], []


def check(name, a, b, note=""):
    if a == b:
        PASSES[0] += 1
    else:
        if isinstance(a, list) and isinstance(b, list) and len(json.dumps(a)) > 1200:      # long lists: show what differs
            ja, jb = [json.dumps(x, ensure_ascii=False) for x in a], [json.dumps(x, ensure_ascii=False) for x in b]
            a = ["only c++:"] + [x for x in ja if x not in jb][:20]
            b = ["only py:"] + [x for x in jb if x not in ja][:20]
        FAILS.append((name, a, b, note))


def core(*args, stdin=None, env=None):
    e = dict(os.environ)
    e.update(env or {})
    r = subprocess.run([CORE, *args], input=stdin, capture_output=True, text=True, env=e, timeout=300)
    if r.returncode:
        raise RuntimeError("core %s rc=%d: %s" % (args, r.returncode, r.stderr))
    return [json.loads(x) for x in r.stdout.splitlines() if x.strip()]


# ---------------------------------------------------------------- fixture
def build(root):
    os.makedirs(root)
    w = lambda p, data=b"x": open(os.path.join(root, p), "wb").write(data)
    for d in ("src", "src/sub", "src/sub/deep", "dst", "dst/sub", "other", "사진", "empty"):
        os.makedirs(os.path.join(root, d))
    w("src/a.txt", b"alpha\n")
    w("src/b.tar.gz", b"\x1f\x8b" + b"0" * 100)
    w("src/.hidden", b"h")
    w("src/sub/c.bin", os.urandom(1 << 20) if False else bytes(range(256)) * 4096)
    w("src/sub/deep/d.md", "한글 내용\r\nline2\n".encode())
    w("src/zero", b"")
    w("src/sub/same.txt", b"src version")
    w("dst/sub/same.txt", b"dst version")
    w("dst/a.txt", b"old alpha")
    w("사진/그림 1.txt", b"pic")
    w("other/x.txt", b"x")
    os.symlink("a.txt", os.path.join(root, "src/link-a"))
    os.symlink("sub", os.path.join(root, "src/link-sub"))
    os.symlink("nowhere", os.path.join(root, "src/broken"))
    os.mkfifo(os.path.join(root, "src/fifo"))
    for p in ("src/a.txt", "src/sub/c.bin", "dst/a.txt"):
        os.utime(os.path.join(root, p), (1700000000, 1700000000))
    os.makedirs(os.path.join(root, "data"))


def tree(root, skip=()):
    out = []
    for dp, dns, fns in os.walk(root):
        dns.sort()
        for n in sorted(dns + fns):
            p = os.path.join(dp, n)
            rel = os.path.relpath(p, root)
            if any(rel == s or rel.startswith(s + "/") for s in skip):
                continue
            st = os.lstat(p)
            if stat.S_ISLNK(st.st_mode):
                out.append((rel, "link", os.readlink(p)))
            elif stat.S_ISDIR(st.st_mode):
                out.append((rel, "dir", oct(st.st_mode & 0o777)))
            elif stat.S_ISFIFO(st.st_mode):
                out.append((rel, "fifo"))
            elif rel.endswith(".zip") and "other/" in rel:     # made by the operation under test: two zip writers never agree byte for byte
                out.append((rel, "zip", len(zipfile.ZipFile(p).namelist()), sorted(zipfile.ZipFile(p).namelist())))
            else:
                out.append((rel, "file", st.st_size, hashlib.md5(open(p, "rb").read()).hexdigest(), (1700000000 if int(st.st_mtime) == 1700000000 else "now") if "data/" not in rel else 0))
    return out


def trash_state(root):
    info = os.path.join(root, "data/Trash/info")
    out = []
    if os.path.isdir(info):
        for n in sorted(os.listdir(info)):
            t = open(os.path.join(info, n), encoding="utf-8").read().splitlines()
            out.append((n, t[0], t[1].replace(root, "{R}"), t[2][:13] + "…" if len(t) > 2 else ""))
    return out


# ---------------------------------------------------------------- the Python side (main.py Backend, offscreen)
def py_backend():
    sys.path.insert(0, FILES)
    sys.path.insert(0, COMMON)
    from PySide6.QtGui import QGuiApplication
    app = QGuiApplication.instance() or QGuiApplication(["fcc"])
    import main as M
    b = M.Backend()
    return app, M, b


def py_ops(app, M, script, root):
    """The same script language as `delay-files-core-test ops`, on a fresh Backend (its own undo stack)."""
    b = M.Backend()
    out = []
    ev = {}
    b.toast.connect(lambda kind, title, body: ev.update(kind=kind, title=title, body=body))
    b.error.connect(lambda e: ev.update(error=e))
    b.opDone.connect(lambda s: ev.update(select=s))
    answer = [("overwrite", False)]
    asked = []

    def on_conflict(info):
        asked.append({"name": info["name"], "where": info["where"], "isDir": info["isDir"], "more": info["more"]})
        b.resolveConflict(*answer[0])
    b.conflict.connect(on_conflict)

    def wait():
        t = time.time()
        while "op" in b._busy_kinds and time.time() - t < 120:
            app.processEvents()
            time.sleep(0.005)
        for _ in range(5):
            app.processEvents()

    for line in script.strip().splitlines():
        f = line.split("\t")
        c, a = f[0], f[1:]
        ev.clear()
        asked.clear()
        if c == "rename":
            p = b.rename(a[0], a[1])
            out.append({"path": p, "error": ev.get("error", "")})
            continue
        if c == "new":
            p = b.newItem(a[0], a[1])
            out.append({"path": p, "error": ev.get("error", "")})
            continue
        job = None
        if c == "trash":
            b.trash(a)
        elif c == "delete":
            b.deleteForever(a)
        elif c == "restore":
            b.restore(a)
        elif c == "empty":
            b.emptyTrash()
        elif c == "zip":
            b.compress(a[1:], a[0])
        elif c == "extract":
            b.extract(a[0])
        elif c == "undo":
            b.undo()
        elif c in ("copy", "move"):
            ans = a[1].split(":")
            answer[0] = (ans[0], len(ans) > 1)
            before = len(b._undo)
            b.transfer(a[2:], a[0], c == "copy")
            job = b._job
        wait()
        r = {"select": ev.get("select", ""), "error": ev.get("error", ""),
             "message": ev.get("body", "") if ev.get("kind") == "pill" else "",
             "cardTitle": ev.get("title", "") if ev.get("kind") == "card" else "",
             "cardText": ev.get("body", "") if ev.get("kind") == "card" else ""}
        if c in ("copy", "move"):
            done = b._undo[-1][1] if len(b._undo) > before else []
            r["done"] = [list(d) for d in done]
            r["asked"] = list(asked)
            r["skipped"] = job.skipped if job else 0
        out.append(r)
    return out


def norm(x, root):
    if isinstance(x, str):
        return x.replace(root, "{R}")
    if isinstance(x, list):
        return [norm(i, root) for i in x]
    if isinstance(x, dict):
        return {k: norm(v, root) for k, v in x.items()}
    return x


# ---------------------------------------------------------------- tests
def test_names():
    d = os.path.join(ROOT, "names")
    os.makedirs(d)
    for n in ("a.txt", "a (2).txt", "b.tar.gz", "c", ".bashrc", "d.e.f", "a - 복사본.txt", "f.tar"):
        open(os.path.join(d, n), "w").close()
    sys.path.insert(0, FILES)
    import fileops
    for n in ("a.txt", "b.tar.gz", "c", ".bashrc", "d.e.f", "new", "f.tar", "a"):
        check("unique_name " + n, core("unique_name", d, n)[0], fileops.unique_name(d, n))
        check("copy_name " + n, core("copy_name", d, n)[0], fileops.copy_name(d, n))


def test_human(M):
    for n in (0, 1, 999, 1000, 1023, 1024, 1536, 99999, 102400, 1048575, 1048576, 10 ** 9, 123456789012, 10 ** 13, 10 ** 15, 2 ** 50 * 3):
        check("human_size %d" % n, core("human_size", str(n))[0], M.human_size(n))
    now = time.time()
    for ts in (now, now - 3600, now - 86400, now - 86400 * 2, now - 86400 * 40, 1700000000, 946684800.5, now - 86400 * 400):
        check("human_time %d" % ts, core("human_time", repr(ts))[0], M.human_time(ts))
        check("human_time long %d" % ts, core("human_time", repr(ts), "long")[0], M.human_time(ts, True))


def test_dirsize():
    import fileops
    for p, lim in (("/usr/share/delayos", 200000), ("/usr/share/icons", 5000), ("/usr/lib/python3*", 200000)):
        import glob
        p = (glob.glob(p) or [p])[0]
        t, n, more = fileops.dir_size(p, lim)
        c = core("dir_size", p, str(lim))[0]
        check("dir_size " + p, c[:3], [t, n, more])


def test_info(M, b):
    paths = [FILES + "/main.py", FILES + "/qml", FILES + "/qml/folder.svg", "/etc/os-release", "/usr/bin/ls", "/etc",
             "/usr/share/pixmaps", "/usr/share/delayos/i18n/en.json", os.path.expanduser("~"), "/proc/version", "/nonexistent"]
    for p in paths:
        py = b.info(p)
        c = core("info", p)[0]
        if py:
            py = dict(py)
            # 고친 점: "만든 날짜" (created) is the real birth time (statx), Python showed ctime
            py.pop("created", None)
            c.pop("created", None)
        check("info " + p, c, py)


def test_volume(M, b):
    for p in ("/", os.path.expanduser("~"), "/tmp", "/boot", "/usr", "/run/media/x", "/nonexistent"):
        py = b.volumeInfo(p)
        check("volume " + p, core("volume", p)[0], py or {})
    hd = b.drive()
    check("home_drive", core("home_drive")[0], hd)
    for p in ("/", "/tmp", "/home", "/run/media"):
        check("is_drive " + p, core("is_drive", p)[0], b.isDrive(p))


def test_drives(M, b):
    m = open("/proc/mounts").read()
    py = b._read_drives(m)
    c = core("drives")[0]
    check("drives", c, py)


def test_mime(M):
    from PySide6.QtCore import QMimeDatabase
    db = QMimeDatabase()
    files = []
    for d in ("/usr/share/delayos", "/usr/bin", "/etc", "/usr/share/pixmaps", "/usr/share/applications", "/usr/share/mime/packages",
              "/usr/share/backgrounds", "/usr/share/wallpapers"):
        for dp, dns, fns in os.walk(d):
            for fn in fns[:40]:
                files.append(os.path.join(dp, fn))
            if len(files) > 1500:
                break
    files = files[:1500]
    bad = 0
    for p in files:
        if not os.path.isfile(p):
            continue
        a = core("mime_file", p)[0]
        q = db.mimeTypeForFile(p).name()
        if a != q and p.lower().endswith((".pem", ".der")) and a.startswith("application/pk") and q.startswith("application/pk"):
            KNOWN.append((p, a, q))     # ten types share these extensions at equal weight; Qt picks by an internal hash order
            continue
        if a != q:
            bad += 1
            if bad <= 15:
                FAILS.append(("mime_file " + p, a, q, ""))
        else:
            PASSES[0] += 1
        n = os.path.basename(p)
        a = core("mime_name", n)[0]
        q = db.mimeTypeForFile(n, QMimeDatabase.MatchMode.MatchExtension).name()
        check("mime_name " + n, a, q)
    for t in ("text/x-python", "application/json", "image/png", "application/x-shellscript", "text/plain", "application/zip",
              "inode/directory", "application/x-desktop", "image/svg+xml"):
        mt = db.mimeTypeForName(t)
        check("parents " + t, core("parents", t)[0], mt.parentMimeTypes())
        check("comment " + t, core("comment", t)[0], mt.comment())
        check("kind/icon " + t, (core("kind", "x." + (mt.suffixes() or ["zz"])[0])[0], core("icon", "x." + (mt.suffixes() or ["zz"])[0])[0]),
              (M.kind_of("x." + (mt.suffixes() or ["zz"])[0], False), M.icon_of("x." + (mt.suffixes() or ["zz"])[0], False)))


def test_open_with(M, b):
    b._build_db()
    for p in (FILES + "/main.py", "/etc/os-release", "/usr/share/pixmaps/archlinux-logo.png", FILES + "/qml/folder.svg",
              "/usr/share/applications/org.delayos.Files.desktop", "/usr/bin/ls"):
        if os.path.exists(p):
            check("open_with " + p, core("open_with", p)[0], b.openWith(p))


def test_ops(app, M):
    rc, rp = os.path.join(ROOT, "c"), os.path.join(ROOT, "p")
    build(rc)
    build(rp)
    script = """
trash\t{R}/src/zero\t{R}/other/x.txt
trash\t{R}/src/a.txt
undo
copy\t{R}/dst\toverwrite\t{R}/src/a.txt
undo
copy\t{R}/dst\tkeep\t{R}/src/a.txt
copy\t{R}/dst\tskip:all\t{R}/src/a.txt\t{R}/src/sub
copy\t{R}/dst\toverwrite:all\t{R}/src/sub
copy\t{R}/src\toverwrite\t{R}/src/a.txt
copy\t{R}/src/sub\toverwrite\t{R}/src
move\t{R}/src/sub\toverwrite\t{R}/src
move\t{R}/other\toverwrite\t{R}/src/link-a\t{R}/src/broken\t{R}/src/.hidden
undo
move\t{R}/other\tcancel\t{R}/dst/a.txt\t{R}/src/a.txt
copy\t{R}/other\toverwrite\t{R}/src/fifo\t{R}/src/link-sub
new\t{R}/empty\tfolder
new\t{R}/empty\tfolder
new\t{R}/empty\tfile
rename\t{R}/empty/새 폴더\t새 폴더 (2)
rename\t{R}/empty/새 폴더\t바뀐 이름
rename\t{R}/empty/바뀐 이름\ta/b
undo
undo
zip\t{R}/other\t{R}/src/sub
zip\t{R}/other\t{R}/src/a.txt\t{R}/사진
extract\t{R}/other/sub.zip
extract\t{R}/other/압축.zip
undo
trash\t{R}/사진
restore\t{R}/data/Trash/files/사진
trash\t{R}/dst/a.txt
trash\t{R}/src/a.txt
delete\t{R}/data/Trash/files/a.2.txt
empty
undo
"""
    env = {"XDG_DATA_HOME": rc + "/data"}
    c = core("ops", stdin=script.replace("{R}", rc), env=env)
    os.environ["XDG_DATA_HOME"] = rp + "/data"
    import fileops
    fileops.TRASH = os.path.join(rp, "data/Trash")
    fileops.TRASH_FILES = os.path.join(fileops.TRASH, "files")
    fileops.TRASH_INFO = os.path.join(fileops.TRASH, "info")
    p = py_ops(app, M, script.replace("{R}", rp), rp)
    lines = [l for l in script.strip().splitlines()]
    for i, (a, b2) in enumerate(zip(c, p)):
        a, b2 = norm(a, rc), norm(b2, rp)
        for k in ("moved", "cancelled", "total", "byBytes", "exact"):
            a.pop(k, None)
        # Python showed the C library text (English strerror); the C++ side shows a Korean message instead (S2 contract)
        pe = b2.get("error", "")
        if pe and a.get("error") and re.sub(r"^“[^”]*”: ", "", pe) in STRERRORS:
            a["error"] = b2["error"] = "<os error>"
        check("ops %d: %s" % (i + 1, lines[i].replace("\t", " ")), a, b2)
    check("ops count", len(c), len(p))
    check("ops tree", tree(rc, skip=("data",)), tree(rp, skip=("data",)))
    check("ops trash", trash_state(rc), trash_state(rp))
    check("ops trash files", tree(rc + "/data"), tree(rp + "/data"))


def arc_tree(root, times):
    out = []
    for dp, dns, fns in os.walk(root):
        dns.sort()
        for n in sorted(dns + fns):
            p = os.path.join(dp, n)
            st = os.lstat(p)
            e = [os.path.relpath(p, root), oct(st.st_mode)]
            if stat.S_ISLNK(st.st_mode):
                e.append(os.readlink(p))
            elif stat.S_ISREG(st.st_mode):
                e += [hashlib.md5(open(p, "rb").read()).hexdigest(), int(st.st_mtime) if times else 0]
            out.append(e)
    return out


def test_archives():
    """Twin folders: the C++ `ops extract` and Python fileops.extract_here (9b8a6e3) on the same archives."""
    import io, gzip, bz2, lzma
    sys.path.insert(0, FILES)
    import fileops

    def tar(path, members, comp=""):
        with tarfile.open(path, "w" + (":" + comp if comp else "")) as t:
            for m in members:
                ti = tarfile.TarInfo(m[0])
                kind = m[1]
                ti.mtime = 1700000000
                if kind == "file":
                    ti.size, ti.mode = len(m[2]), m[3] if len(m) > 3 else 0o644
                    t.addfile(ti, io.BytesIO(m[2]))
                    continue
                if kind == "dir":
                    ti.type, ti.mode = tarfile.DIRTYPE, m[2] if len(m) > 2 else 0o755
                elif kind == "sym":
                    ti.type, ti.linkname = tarfile.SYMTYPE, m[2]
                elif kind == "hard":
                    ti.type, ti.linkname = tarfile.LNKTYPE, m[2]
                elif kind == "chr":
                    ti.type, ti.devmajor, ti.devminor = tarfile.CHRTYPE, 1, 3
                elif kind == "fifo":
                    ti.type = tarfile.FIFOTYPE
                t.addfile(ti)

    def zipf(path, members):
        with zipfile.ZipFile(path, "w") as z:
            for n, data in members:
                z.writestr(n, data)

    def single(path, data):
        op = {".gz": gzip.open, ".bz2": bz2.open, ".xz": lzma.open}[os.path.splitext(path)[1]]
        with op(path, "wb") as f:
            f.write(data)

    safe = [("pkg/", "dir"), ("pkg/a.txt", "file", b"alpha", 0o664), ("pkg/run.sh", "file", b"#!/bin/sh\n", 0o4775),
            ("pkg/noexec", "file", b"n", 0o677), ("/abs/x.txt", "file", b"abs"), ("pkg/rel", "sym", "a.txt"),
            ("pkg/hard", "hard", "pkg/a.txt"), ("pkg/sub/deep.txt", "file", "깊은 곳".encode())]
    cases = [
        ("safe.tar", lambda p: tar(p, safe), True),
        ("safe.tar.gz", lambda p: tar(p, safe, "gz"), True),
        ("safe.tar.xz", lambda p: tar(p, safe, "xz"), True),
        ("dotdot.tar", lambda p: tar(p, [("ok/in.txt", "file", b"in"), ("../outside.txt", "file", b"OUT")]), True),
        ("abslink.tar", lambda p: tar(p, [("ok/in.txt", "file", b"in"), ("ok/etc", "sym", "/etc")]), True),
        ("outlink.tar", lambda p: tar(p, [("ok/esc", "sym", "../../../etc"), ("ok/esc/passwd", "file", b"!")]), True),
        ("hardout.tar", lambda p: tar(p, [("ok/h", "hard", "../../etc/passwd")]), True),
        ("device.tar", lambda p: tar(p, [("ok/in.txt", "file", b"in"), ("ok/null", "chr")]), True),
        ("fifo.tar", lambda p: tar(p, [("ok/f", "fifo")]), True),
        ("note.txt.gz", lambda p: single(p, b"hello gz"), False),
        ("note.txt.bz2", lambda p: single(p, b"hello bz2"), False),
        ("note.txt.xz", lambda p: single(p, b"hello xz"), False),
        ("data.tar.gz.gz", lambda p: single(p, b"not a tar"), False),
        ("top.zip", lambda p: zipf(p, [("top/a.txt", "a"), ("top/../../zip-out.txt", "bad"), ("top/b/c.txt", "c")]), False),
        ("flat.zip", lambda p: zipf(p, [("a.txt", "a"), ("/abs.txt", "x"), ("..evil.txt", "e"), ("d/e.txt", "e")]), False),
        ("bad.zip", lambda p: open(p, "wb").write(b"PK\x05\x06" + b"\0" * 18), False),
        ("junk.7z", lambda p: open(p, "wb").write(b"not an archive at all"), False),
    ]
    for name, make, times in cases:
        for side in ("c", "p"):
            d = os.path.join(ROOT, "arc-" + side, name.replace(".", "_"), "here")
            os.makedirs(d)
            make(os.path.join(d, name))
        dc = os.path.join(ROOT, "arc-c", name.replace(".", "_"))
        dp = os.path.join(ROOT, "arc-p", name.replace(".", "_"))
        r = core("ops", stdin="extract\t%s\n" % os.path.join(dc, "here", name))[0]
        try:
            sel, err = fileops.extract_here(os.path.join(dp, "here", name)), ""
        except Exception as e:
            sel, err = "", str(e) or type(e).__name__
        check("extract %s select" % name, norm(r["select"], dc), norm(sel, dp))
        check("extract %s error" % name, bool(r["error"]), bool(err), "c++=%s py=%s" % (r["error"], err))
        check("extract %s tree" % name, arc_tree(dc, times), arc_tree(dp, times))
        if r["error"]:
            FIXED.append(("extract %s message" % name, r["error"]))
    check("extract: nothing outside", [p for p in ("/tmp/outside.txt", os.path.join(ROOT, "outside.txt"),
                                                   os.path.join(ROOT, "zip-out.txt")) if os.path.exists(p)], [])
    check("extractable", [core("extractable", n)[0] for n in ("a.ZIP", "a.tar.zst", "b.7z", "c.txt", "d.tgz")], [True, True, True, False, True])


def test_thumbs(M):
    from PySide6.QtGui import QImage
    from PySide6.QtCore import QUrl
    os.environ["XDG_CACHE_HOME"] = os.path.join(ROOT, "cache")
    os.makedirs(os.environ["XDG_CACHE_HOME"])
    pics = []
    for dp, dns, fns in os.walk("/usr/share"):
        for fn in fns:
            if fn.lower().endswith((".png", ".jpg", ".jpeg", ".webp", ".gif", ".svg", ".bmp", ".ico")):
                pics.append(os.path.join(dp, fn))
        if len(pics) > 400:
            break
    picked = {}
    for p in pics:
        picked.setdefault(os.path.splitext(p)[1].lower(), [])
        if len(picked[os.path.splitext(p)[1].lower()]) < 6:
            picked[os.path.splitext(p)[1].lower()].append(p)
    for ext, lst in picked.items():
        for p in lst:
            for big in (False, True):
                uri = QUrl.fromLocalFile(p).toString(QUrl.ComponentFormattingOption.FullyEncoded)
                name = os.path.join(os.environ["XDG_CACHE_HOME"], "thumbnails", "large" if big else "normal",
                                    hashlib.md5(uri.encode()).hexdigest() + ".png")
                check("thumb name " + p, core("thumb_name", p, "big" if big else "")[0], name)
                out = core("thumb", p, "big" if big else "", env={"XDG_CACHE_HOME": os.environ["XDG_CACHE_HOME"],
                                                                   "DELAY_FILES_THUMBQ": os.path.join(os.path.dirname(CORE), "delay-files-thumbq")})[0]
                from PySide6.QtGui import QImageReader
                r = QImageReader(p)
                r.setAutoTransform(True)
                s = r.size()
                px = 256 if big else 128
                if s.isValid() and (s.width() > px or s.height() > px):
                    s.scale(px, px, M.Qt.AspectRatioMode.KeepAspectRatio)
                img = QImage(out) if out else QImage()
                if not s.isValid():
                    check("thumb fails like Qt " + p, out, "")
                    continue
                exp = (s.width(), s.height()) if out != p else None
                got = (img.width(), img.height()) if out != p else None
                check("thumb size %s %s" % ("big" if big else "normal", p), got, exp)
                if out == name:
                    check("thumb mtime " + p, img.text("Thumb::MTime"), str(int(os.stat(p).st_mtime)))
                    check("thumb uri " + p, img.text("Thumb::URI"), uri)
                    check("thumb mode " + p, oct(os.stat(name).st_mode & 0o777), "0o600")


def main():
    app, M, b = py_backend()
    for t in (test_names, lambda: test_human(M), test_dirsize, lambda: test_info(M, b), lambda: test_volume(M, b),
              lambda: test_drives(M, b), lambda: test_mime(M), lambda: test_open_with(M, b), lambda: test_ops(app, M),
              test_archives, lambda: test_thumbs(M)):
        try:
            t()
        except Exception as e:
            import traceback
            FAILS.append(("EXCEPTION " + getattr(t, "__name__", "?"), traceback.format_exc(), "", ""))
    print("lang %s  pass %d  fail %d" % (LANG, PASSES[0], len(FAILS)))
    for n, a, b2, note in FAILS:
        print("FAIL", n, note)
        print("   c++:", json.dumps(a, ensure_ascii=False)[:1500])
        print("   py :", json.dumps(b2, ensure_ascii=False)[:1500])
    for n, r in FIXED:
        print("FIXED", n, json.dumps(r, ensure_ascii=False))
    for k in KNOWN:
        print("KNOWN-DIFF", k)
    shutil.rmtree(ROOT, ignore_errors=True)
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
