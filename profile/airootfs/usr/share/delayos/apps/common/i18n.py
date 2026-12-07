# 하는 일: 앱 화면의 글자를 한국어 또는 영어로 바꿔 주는 번역 도구예요. tr()과 QML용 번역기를 제공해요.
# 부르는 곳: 대부분의 앱 백엔드(from i18n import tr), delayapp.run과 syskit.run_app(i18n.install).
"""UI language for the DelayOS apps (docs/en/i18n.md).

The source texts are Korean and are shown as written only in a Korean session. Every other language looks texts up
in a chain of tables, most specific first, English last:  pt_BR -> pt-BR / pt_BR -> pt -> en.
  - QML: qsTr("한국어 문구"), compiled Qt tables /usr/share/delayos/i18n/<lang>/common.qm (+ <app>.qm), made from
    /usr/share/delayos/i18n/<lang>.json by tools/i18n-qm.sh. Every table of the chain is installed (English first):
    Qt asks the last installed one first and falls back to the earlier ones.
  - Python: tr("한국어 문구"), the same chain of JSON tables (read at the first text that needs them).
A text with no entry anywhere stays Korean, so a missing translation never breaks a screen.

Language: DELAYOS_LANG, else LANGUAGE / LC_ALL / LC_MESSAGES / LANG (first that is set and not C/POSIX; LANGUAGE may
be a list such as "de:en_US", its first item counts). Nothing set at all (a bare process): English, the default.
"""
import os

I18N_DIR = os.environ.get("DELAYOS_I18N_DIR", "/usr/share/delayos/i18n")


def locale_code():
    for k in ("DELAYOS_LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        v = os.environ.get(k, "").split(":")[0].split(".")[0].split("@")[0]     # "ko_KR.UTF-8" -> "ko_KR"
        if v and v not in ("C", "POSIX"):
            return v.replace("-", "_")
    return "en_US"


def lang_chain(code=None):
    """Table names for a locale code, most specific first, always ending in "en": "pt_BR" -> pt_BR, pt-BR, pt, en.
    Empty for Korean (the source language)."""
    code = code or locale_code()
    ll = code.split("_")[0].lower()
    if ll == "ko":
        return []
    out = []
    if "_" in code:
        out += [code, code.replace("_", "-")]
    out.append(ll)
    if "en" not in out:
        out.append("en")
    return out


CHAIN = lang_chain()
KOREAN = not CHAIN
_tables = None


def _load():
    global _tables
    # 주의(성능): 이걸 바꾸면 느려져요 — json은 번역표를 처음 읽을 때 불러와요.
    import json
    _tables = []
    for name in CHAIN:
        try:
            with open(os.path.join(I18N_DIR, name + ".json"), encoding="utf-8") as f:
                _tables.append((name, json.load(f)))
        except (OSError, ValueError):
            pass
    return _tables


def tr(text):
    """The text in the UI language: Korean source text in, Korean (Korean session) or its entry in the first table
    of the chain that has one out."""
    if KOREAN or not text:
        return text
    for _, t in (_tables if _tables is not None else _load()):
        v = t.get(text)
        if v is not None:
            return v
    return text


def T(ko, en):
    """For texts kept as inline Korean/English pairs (command-line tools): Korean in a Korean session; another
    language's table entry for the Korean text when it has one; English otherwise."""
    if KOREAN:
        return ko
    for name, t in (_tables if _tables is not None else _load()):
        if name == "en":            # the inline English text is the English one
            break
        v = t.get(ko)
        if v is not None:
            return v
    return en


def lang_dir(code):
    """The folder with the compiled tables (.qm) for this locale code, or None when the texts stay Korean
    (kept for older callers; install() uses the whole chain)."""
    for name in lang_chain(code):
        d = os.path.join(I18N_DIR, name)
        if os.path.isdir(d):
            return d
    return None


def install(app):
    """Install the translators for the current locale (no-op for Korean). Returns the language code.

    The tables are Qt .qm files (made by tools/i18n-qm.sh), loaded by Qt's own C++ QTranslator: a translator
    written in Python deadlocked (QML's loader thread asks for a translation while the main thread holds the
    GIL), so nothing here may call back into Python. English is installed first, the language itself last.
    """
    code = locale_code()
    if KOREAN:
        return code
    # QML 번역은 Qt의 QTranslator(.qm 파일)로 해요. 파이썬으로 만든 번역기는 그리기 스레드와 GIL 때문에 멈출 수 있어요.
    from PySide6.QtCore import QTranslator
    app._delay_translators = []
    seen = set()
    for name in reversed(CHAIN):
        d = os.path.join(I18N_DIR, name)
        if name.lower().replace("-", "_") in seen or not os.path.isdir(d):
            continue
        seen.add(name.lower().replace("-", "_"))
        for base in ("common", app.applicationName().lower()):
            path = os.path.join(d, base + ".qm")
            if os.path.exists(path):
                t = QTranslator(app)
                if t.load(path):
                    app.installTranslator(t)
                    app._delay_translators.append(t)
    return code
