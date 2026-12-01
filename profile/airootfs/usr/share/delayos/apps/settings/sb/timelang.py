"""Time & language: timedatectl, localectl (system) + plasma-localerc / kxkbrc (session)."""
import datetime
import os
from syskit import sh, out, kread, kwrite, have

LANGS = [  # (locale, label)
    ("ko_KR.UTF-8", "한국어"), ("en_US.UTF-8", "English (United States)"), ("ja_JP.UTF-8", "日本語"),
    ("zh_CN.UTF-8", "中文(简体)"), ("de_DE.UTF-8", "Deutsch"), ("fr_FR.UTF-8", "Français"), ("es_ES.UTF-8", "Español"),
]
LAYOUTS = [("kr", "한국어"), ("us", "영어(미국)"), ("jp", "일본어"), ("de", "독일어"), ("fr", "프랑스어")]


def _generated():
    """Locales that exist on this system (the installer generates the chosen language and en_US). A language
    whose locale is missing would leave the session with LANG pointing at nothing (messages in English,
    "C" formats), so only these are offered."""
    try:
        names = os.listdir("/usr/lib/locale")
    except OSError:
        names = []
    have_ = {n.split(".")[0] for n in names if "." in n}
    if os.path.exists("/usr/lib/locale/locale-archive"):
        have_ |= {l.split(".")[0] for l in out(["locale", "-a"], 10).splitlines()}
    return have_


def state():
    d = {}
    for l in out(["timedatectl", "show"]).splitlines():
        if "=" in l:
            k, v = l.split("=", 1)
            d[k] = v
    lang = kread("plasma-localerc", "Formats", "LANG", "") or os.environ.get("LANG", "").strip() or "ko_KR.UTF-8"
    layouts = kread("kxkbrc", "Layout", "LayoutList", "kr,us")
    tz = d.get("Timezone", "Asia/Seoul")
    # the time in the system's zone as timedatectl reports it now: this process read its zone once at start
    # (Python caches it), so after a change of 표준 시간대 the clock card stayed in the old zone until restart
    try:
        from zoneinfo import ZoneInfo
        now = datetime.datetime.now(ZoneInfo(tz))
    except Exception:
        now = datetime.datetime.now()
    gen = _generated()
    return {
        "timezone": tz, "ntp": d.get("NTP") == "yes",
        "now": now.strftime("%Y년 %-m월 %-d일 %H:%M"),
        "lang": lang, "langs": [{"id": a, "label": b} for a, b in LANGS if a == lang or not gen or a.split(".")[0] in gen],
        "layouts": [x for x in layouts.split(",") if x],
        "layoutChoices": [{"id": a, "label": b} for a, b in LAYOUTS],
        "use24h": kread("plasma-localerc", "Formats", "LC_TIME", "ko_KR.UTF-8") != "en_US.UTF-8",
        "ime": "kime" if have("kime") else ("fcitx5" if have("fcitx5") else ""),       # PATH lookups in-process (were shells)
    }


def timezones():
    return out(["timedatectl", "list-timezones"]).splitlines()


def set_timezone(tz):
    rc, _ = sh(["timedatectl", "set-timezone", tz], 60)
    return {"ok": rc == 0}


def set_ntp(on):
    rc, _ = sh(["timedatectl", "set-ntp", "true" if on else "false"], 60)
    return {"ok": rc == 0}


def set_lang(loc):
    # The system first (polkit: org.freedesktop.locale1.set-locale), the session's own files only when that
    # went through: with the password prompt cancelled the session said one language and the system
    # another, and the page still answered "다시 로그인하면 적용됩니다".
    rc, _ = sh(["localectl", "set-locale", "LANG=" + loc], 60)
    if rc != 0:
        return {"ok": False}
    short = loc.split(".")[0]
    kwrite("plasma-localerc", "Formats", "LANG", loc)
    kwrite("plasma-localerc", "Translations", "LANGUAGE", short + (":en_US" if not short.startswith("en") else ""))
    return {"ok": True, "system": True}


def set_layouts(lst):
    kwrite("kxkbrc", "Layout", "LayoutList", ",".join(lst))
    kwrite("kxkbrc", "Layout", "Use", "true")
    sh(["dbus-send", "--session", "--type=signal", "--reply-timeout=100", "/Layouts", "org.kde.keyboard.reloadConfig"])
    return {"ok": True}
