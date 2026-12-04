#!/usr/bin/env python3
# tools/qml-check.py [ROOT]: compiles every DelayOS QML file (apps, plasmoids, Qt modules, installer branding)
# with the real Qt of a DelayOS system and prints the files that do not load. Run it inside a DelayOS VM on a
# copy of profile/airootfs (tar it to the VM, unpack to ROOT; default /tmp/qt). Catches what a syntax-only
# qmllint misses and what broke Start and the Store in round 17: illegal method names (escape()),
# fractional font.pixelSize, properties a type does not have. Modules that only exist inside their host
# (Plasma, Calamares, types registered from Python) are reported as skipped with -v, not as errors.
import sys, os, glob
os.environ["QT_QUICK_CONTROLS_STYLE"] = "Basic"
from PySide6.QtCore import QUrl, QCoreApplication
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlEngine, QQmlComponent
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
app = QGuiApplication(sys.argv)
root = next((a for a in sys.argv[1:] if not a.startswith("-")), "/tmp/qt")
eng = QQmlEngine()
eng.addImportPath(root + "/usr/lib/qt6/qml")
for q in sorted(set(os.path.dirname(os.path.dirname(p)) for p in glob.glob(root + "/usr/share/delayos/**/qmldir", recursive=True))):
    eng.addImportPath(q)
os.environ["QT_QUICK_CONTROLS_STYLE"] = "Basic"
files = sorted(glob.glob(root + "/usr/share/delayos/apps/**/*.qml", recursive=True) +
               glob.glob(root + "/usr/share/plasma/plasmoids/**/*.qml", recursive=True) +
               glob.glob(root + "/usr/lib/qt6/qml/**/*.qml", recursive=True) + glob.glob(root + "/etc/calamares/**/*.qml", recursive=True) + glob.glob(root + "/usr/share/calamares/**/*.qml", recursive=True) + glob.glob(root + "/usr/share/sddm/**/*.qml", recursive=True))
skip = ("is not installed", "plugin cannot be loaded", "module \"org.kde", "Cannot assign to non-existent default",
        "is not a type")
bad = 0
for f in files:
    c = QQmlComponent(eng, QUrl.fromLocalFile(f), QQmlComponent.CompilationMode.PreferSynchronous)
    if c.isError():
        errs = [e.toString().replace("file://" + root, "") for e in c.errors()]
        real = [e for e in errs if not any(s in e for s in skip)]
        if not real and "-v" in sys.argv: print("SKIP", f.replace(root, ""), errs[:2])
        if real:
            bad += 1
            print("BAD", f.replace(root, ""))
            for e in real[:4]: print("   ", e)
print("checked", len(files), "bad", bad)
sys.exit(1 if bad else 0)
