# 하는 일: 파일 탐색기의 파일 작업 모음이에요. 겹치지 않는 이름 짓기, 휴지통 넣기·되돌리기·비우기, 영구 삭제, ZIP 압축·풀기, 폴더 크기 세기.
# 부르는 곳: files/main.py (lazy("fileops") 로 처음 쓸 때 불러요) 와 files/transfer.py (import fileops).
"""File operations for 파일 탐색기: unique names / trash (freedesktop Trash spec) / restore / delete / zip / extract."""
import datetime
import os
import shutil
import stat
import urllib.parse
import zipfile

try:
    from i18n import tr            # apps/common, put on sys.path by main.py
except ImportError:
    def tr(text):
        return text

HOME = os.path.expanduser("~")
TRASH = os.path.join(os.environ.get("XDG_DATA_HOME", os.path.join(HOME, ".local/share")), "Trash")
TRASH_FILES = os.path.join(TRASH, "files")
TRASH_INFO = os.path.join(TRASH, "info")


def unique_name(dirpath, name):
    """'a.txt' -> 'a (2).txt' if taken."""
    if not os.path.lexists(os.path.join(dirpath, name)):
        return name
    base, ext = os.path.splitext(name)
    if base.endswith(".tar"):
        base, ext = base[:-4], ".tar" + ext
    n = 2
    while True:
        cand = "%s (%d)%s" % (base, n, ext)
        if not os.path.lexists(os.path.join(dirpath, cand)):
            return cand
        n += 1


def copy_name(dirpath, name):
    """Duplicate in the same folder: 'a.txt' -> 'a - 복사본.txt', then 'a - 복사본 (2).txt'."""
    base, ext = os.path.splitext(name)
    if base.endswith(".tar"):
        base, ext = base[:-4], ".tar" + ext
    return unique_name(dirpath, tr("%s - 복사본%s") % (base, ext))


# (copy / move with progress, conflicts and undo: transfer.py)


def trash(path):
    """Move to ~/.local/share/Trash. Returns the name inside Trash/files."""
    os.makedirs(TRASH_FILES, exist_ok=True)
    os.makedirs(TRASH_INFO, exist_ok=True)
    name = os.path.basename(path.rstrip("/"))
    tname = name
    n = 2
    while os.path.lexists(os.path.join(TRASH_FILES, tname)) or os.path.exists(os.path.join(TRASH_INFO, tname + ".trashinfo")):
        base, ext = os.path.splitext(name)
        tname = "%s.%d%s" % (base, n, ext)
        n += 1
    # 순서가 중요해요: 정보 파일(.trashinfo)을 먼저 쓰고 그다음 파일을 옮겨요. 옮기기가 실패하면 정보 파일을 다시 지워요
    info = os.path.join(TRASH_INFO, tname + ".trashinfo")
    with open(info, "w", encoding="utf-8") as f:
        f.write("[Trash Info]\nPath=%s\nDeletionDate=%s\n" % (
            urllib.parse.quote(os.path.abspath(path)), datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")))
    try:
        shutil.move(path, os.path.join(TRASH_FILES, tname))
    except OSError:
        os.remove(info)
        raise
    _bump_trash_dirsizes()
    return tname


def _bump_trash_dirsizes():
    try:
        os.remove(os.path.join(TRASH, "directorysizes"))
    except OSError:
        pass


def trash_item(tname):
    """One trashed item ({"tname", "path", "orig", "date"}) or None: what trash_items() lists for it."""
    p = os.path.join(TRASH_FILES, tname)
    if not os.path.lexists(p):
        return None
    orig, date = "", ""
    try:
        with open(os.path.join(TRASH_INFO, tname + ".trashinfo"), encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("Path="):
                    orig = urllib.parse.unquote(line[5:].strip())
                elif line.startswith("DeletionDate="):
                    date = line[13:].strip()
    except OSError:
        return None
    return {"tname": tname, "path": p, "orig": orig, "date": date}


def trash_items():
    out = []
    if not os.path.isdir(TRASH_INFO):
        return out
    for fn in os.listdir(TRASH_INFO):
        if not fn.endswith(".trashinfo"):
            continue
        t = trash_item(fn[:-10])
        if t is not None:
            out.append(t)
    return out


def restore(tname):
    p = os.path.join(TRASH_FILES, tname)
    info = os.path.join(TRASH_INFO, tname + ".trashinfo")
    orig = None
    with open(info, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("Path="):
                orig = urllib.parse.unquote(line[5:].strip())
    if not orig:
        raise OSError(tr("원래 위치를 알 수 없어요"))
    d = os.path.dirname(orig)
    os.makedirs(d, exist_ok=True)
    dst = os.path.join(d, unique_name(d, os.path.basename(orig)))
    shutil.move(p, dst)
    os.remove(info)
    _bump_trash_dirsizes()
    return dst


def delete_forever(path):
    if os.path.isdir(path) and not os.path.islink(path):
        def onerr(func, p, exc):
            try:
                os.chmod(p, stat.S_IWUSR | stat.S_IRUSR | stat.S_IXUSR)
                func(p)
            except OSError:
                pass
        shutil.rmtree(path, onerror=onerr)
    else:
        os.remove(path)
    if path.startswith(TRASH_FILES + os.sep):
        info = os.path.join(TRASH_INFO, os.path.basename(path) + ".trashinfo")
        try:
            os.remove(info)
        except OSError:
            pass


def empty_trash():
    for it in trash_items():
        try:
            delete_forever(it["path"])
        except OSError:
            pass
    for d in (TRASH_FILES, TRASH_INFO):
        if os.path.isdir(d):
            for fn in os.listdir(d):
                p = os.path.join(d, fn)
                try:
                    delete_forever(p)
                except OSError:
                    pass
    _bump_trash_dirsizes()


def zip_paths(paths, dstdir):
    if len(paths) == 1:
        base = os.path.splitext(os.path.basename(paths[0].rstrip("/")))[0] if not os.path.isdir(paths[0]) else os.path.basename(paths[0].rstrip("/"))
    else:
        base = tr("압축")
    name = unique_name(dstdir, base + ".zip")
    out = os.path.join(dstdir, name)
    try:
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
            for p in paths:
                root = os.path.dirname(os.path.abspath(p))
                if os.path.isdir(p) and not os.path.islink(p):
                    for dp, dns, fns in os.walk(p):
                        rel = os.path.relpath(dp, root)
                        z.write(dp, rel)
                        for fn in fns:
                            fp = os.path.join(dp, fn)
                            z.write(fp, os.path.relpath(fp, root))
                else:
                    z.write(p, os.path.basename(p))
    except BaseException:           # an unreadable file or a full disk: no half-written .zip is left behind
        try:
            os.remove(out)
        except OSError:
            pass
        raise
    return out


def extract_here(path):
    dstdir = os.path.dirname(path)
    base = os.path.splitext(os.path.basename(path))[0]
    if base.endswith(".tar"):
        base = base[:-4]
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
            tops = {n.split("/")[0] for n in names if n}
            if len(tops) == 1 and any("/" in n for n in names):
                target = dstdir
                top = tops.pop()
                if os.path.exists(os.path.join(dstdir, top)):
                    target = os.path.join(dstdir, unique_name(dstdir, base))
                    os.makedirs(target)
            else:
                target = os.path.join(dstdir, unique_name(dstdir, base))
                os.makedirs(target)
            for m in z.infolist():
                # 안전장치: 압축 파일 안의 ".." 나 절대 경로는 건너뛰어요 (고른 폴더 밖에 풀리지 않게)
                fn = os.path.normpath(m.filename)
                if fn.startswith("..") or os.path.isabs(fn):
                    continue
                z.extract(m, target)
        return target
    import tarfile
    if tarfile.is_tarfile(path):
        target = os.path.join(dstdir, unique_name(dstdir, base))
        os.makedirs(target)
        # 안전장치: filter="data"는 "..", 절대 경로, 밖을 가리키는 링크, 장치 파일을 거부해요 (고른 폴더 밖에 풀리지 않게)
        try:
            with tarfile.open(path) as t:
                t.extractall(target, filter="data")
        except BaseException:
            shutil.rmtree(target, ignore_errors=True)
            raise
        return target
    low = path.lower()
    for ext, mod in ((".gz", "gzip"), (".bz2", "bz2"), (".xz", "lzma")):
        if low.endswith(ext):           # one compressed file, not a tar: file.txt.gz -> file.txt
            import importlib
            opener = importlib.import_module(mod).open
            out = os.path.join(dstdir, unique_name(dstdir, os.path.basename(path)[:-len(ext)]))
            try:
                with opener(path, "rb") as src, open(out, "xb") as dst:
                    shutil.copyfileobj(src, dst, 1 << 20)
            except BaseException:
                try:
                    os.remove(out)
                except OSError:
                    pass
                raise
            return out
    # .7z and the rest: bsdtar (libarchive, always installed with pacman). Without -P it refuses "..", absolute
    # paths and extraction through symlinks.
    import subprocess
    target = os.path.join(dstdir, unique_name(dstdir, base))
    os.makedirs(target)
    r = subprocess.run(["bsdtar", "-xf", path, "-C", target], capture_output=True, text=True)
    if r.returncode != 0:
        shutil.rmtree(target, ignore_errors=True)
        raise OSError(r.returncode, (r.stderr.strip().splitlines() or ["bsdtar"])[-1])
    return target


# 주의(성능): 이걸 바꾸면 느려져요 — 파일 20만 개에서 세기를 멈춰요. 한도를 없애면 아주 큰 폴더의 속성 창이 끝없이 계산해요
def dir_size(path, limit=200000):
    total, n = 0, 0
    for dp, dns, fns in os.walk(path):
        for fn in fns:
            try:
                total += os.lstat(os.path.join(dp, fn)).st_size
            except OSError:
                pass
            n += 1
            if n > limit:
                return total, n, True
    return total, n, False
