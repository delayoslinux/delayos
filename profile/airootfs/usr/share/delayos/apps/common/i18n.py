"""UI language for the DelayOS apps (docs/ko/i18n.md).

The source texts are Korean. A language other than Korean is a set of compiled Qt tables in
/usr/share/delayos/i18n/<lang>/ (common.qm, <app>.qm). QML marks texts with qsTr("한국어 문구"); a text with no entry stays as
written (Korean), so a missing translation never breaks a screen. The .qm files are generated from JSON tables by
tools/i18n.py (docs/ko/i18n.md).

Language: DELAYOS_LANG, else LANGUAGE / LC_ALL / LC_MESSAGES / LANG (first that is set); "ko*" and "C" keep Korean
only when the locale is Korean, every other locale looks for its own folder and falls back to en/.
"""
import os

from PySide6.QtCore import QTranslator

I18N_DIR = os.environ.get("DELAYOS_I18N_DIR", "/usr/share/delayos/i18n")


def locale_code():
    for k in ("DELAYOS_LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        v = os.environ.get(k, "")
        if v:
            return v.split(":")[0].split(".")[0].split("@")[0]      # "ko_KR.UTF-8" -> "ko_KR"
    return "ko_KR"


def lang_dir(code):
    """The folder with the compiled tables (.qm) for this locale code, or None when the texts stay Korean."""
    if code.lower().startswith("ko"):
        return None
    for name in (code, code.split("_")[0], "en"):
        d = os.path.join(I18N_DIR, name)
        if os.path.isdir(d):
            return d
    return None


def install(app):
    """Install the translators for the current locale (no-op for Korean). Returns the language code.

    The tables are Qt .qm files (made by tools/i18n.py + lrelease), loaded by Qt's own C++ QTranslator: a
    translator written in Python deadlocked (QML's loader thread asks for a translation while the main thread
    holds the GIL), so nothing here may call back into Python.
    """
    code = locale_code()
    d = lang_dir(code)
    if d:
        app._delay_translators = []
        for name in ("common", app.applicationName().lower()):
            path = os.path.join(d, name + ".qm")
            if os.path.exists(path):
                tr = QTranslator(app)
                if tr.load(path):
                    app.installTranslator(tr)
                    app._delay_translators.append(tr)
    return code