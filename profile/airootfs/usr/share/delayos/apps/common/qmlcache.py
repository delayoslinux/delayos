# 하는 일: QML 파일을 미리 컴파일한 캐시(.qmlc, .jsc)를 소스 옆에 만들어 둬요. root로 실행돼요.
# 부르는 곳: common/delay-cache-build.
"""Puts Qt's QML cache files (.qmlc / .jsc) next to the DelayOS QML sources. Run as root by delay-cache-build.

    python3 qmlcache.py DIR...

Every .qml file under the directories is loaded as a component (compiled, not instantiated) by a QML
engine whose cache directory is a temporary one. Qt names a cache file after the SHA-1 of the source
path, so each file can then be moved next to its source (Main.qml -> Main.qmlc), where every later
process of any user finds it before it would compile the source and keep the result in its own ~/.cache.

Qt's own writer is used on purpose, not /usr/lib/qt6/qmlcachegen: a file from qmlcachegen carries no
checksum of its source, and Qt then loads it without any check, also after the source has changed
(seen: an edited LazyPopup.qml kept running its old code). The files made here carry the checksums:
one that no longer matches its source or the installed Qt is ignored and the source is compiled.
"""
import hashlib
import os
import shutil
import sys
import tempfile

EXT = (".qml", ".js", ".mjs")


def main(dirs):
    tmp = tempfile.mkdtemp(prefix="delay-qmlcache.")
    os.environ["XDG_CACHE_HOME"] = tmp
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    os.environ.setdefault("QT_QUICK_CONTROLS_STYLE", "Basic")
    os.environ.pop("QML_DISABLE_DISK_CACHE", None)
    moved = 0
    try:
        from PySide6.QtCore import QUrl
        from PySide6.QtGui import QGuiApplication
        from PySide6.QtQml import QQmlEngine, QQmlComponent
        app = QGuiApplication(["delay-qmlcache"])
        engine = QQmlEngine()
        engine.addImportPath("/usr/share/delayos/apps/syskit/qml")
        sources = []
        for d in dirs:
            for root, _dirs, files in os.walk(d):
                for fn in sorted(files):
                    if fn.endswith(EXT):
                        sources.append(os.path.join(root, fn))
        for path in sources:
            if path.endswith(".qml"):
                comp = QQmlComponent(engine, QUrl.fromLocalFile(path))
                comp.status()                 # local files are loaded and compiled at once
                del comp
        del engine
        app.shutdown()
        made = {}
        for root, _dirs, files in os.walk(tmp):
            for fn in files:
                made[fn] = os.path.join(root, fn)
        for path in sources:                  # .js files are compiled when a .qml file imports them
            # Qt는 캐시 파일 이름을 소스 경로의 SHA-1로 지어요. 그 이름으로 방금 만든 캐시를 찾아요.
            name = hashlib.sha1(path.encode()).hexdigest() + os.path.splitext(path)[1] + "c"
            if name in made:
                try:
                    shutil.move(made[name], path + "c")
                    os.chmod(path + "c", 0o644)
                    moved += 1
                except OSError:
                    pass
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return moved


if __name__ == "__main__":
    print(main(sys.argv[1:]))