# 하는 일: 표준 시간대, 자동 시간 맞춤, 표시 언어, 자판 배열을 읽고 바꿔요.
# 부르는 곳: settings/qml/pages/Time.qml이 win.call("sb.timelang.…")로 불러요.
"""Time & language: timedatectl (system), delay-setlang through delay-sys-helper set-lang (language), kxkbrc (session)."""
import datetime
import os
from syskit import sh, out, kread, kwrite, have
from i18n import tr

LANG_TABLE = "/usr/share/delayos/languages.conf"   # every language Plasma is translated into (delay-setlang)
LAYOUTS = [("kr", tr("한국어")), ("us", tr("영어(미국)")), ("jp", tr("일본어")), ("de", tr("독일어")), ("fr", tr("프랑스어"))]


def _table():
    """Lines of languages.conf: locale|layouts|variants|input method|name. delay-setlang generates a locale
    that is missing, installs the input method and fetches the translations, so every line is offered."""
    res = []
    try:
        with open(LANG_TABLE, encoding="utf-8") as f:
            for line in f:
                p = line.rstrip("\n").split("|")
                if not line.startswith("#") and len(p) >= 5 and p[0]:
                    res.append(p)
    except OSError:
        res = [["en_US.UTF-8", "us", "", "-", "English (United States)"], ["ko_KR.UTF-8", "kr", "kr104", "hangul", "한국어"]]
    return res


def _norm(loc):
    """ja_JP.utf8 -> ja_JP.UTF-8 (sr_RS.UTF-8@latin stays)."""
    return loc.replace(".utf8", ".UTF-8").replace(".utf-8", ".UTF-8")


def _sys_lang():
    """LANG of /etc/locale.conf: the language delay-setlang set up (Plasma's formats may differ)."""
    try:
        with open("/etc/locale.conf", encoding="utf-8") as f:
            for line in f:
                if line.startswith("LANG="):
                    return line.split("=", 1)[1].strip().strip('"')
    except OSError:
        pass
    return ""


def state():
    d = {}
    for l in out(["timedatectl", "show"]).splitlines():
        if "=" in l:
            k, v = l.split("=", 1)
            d[k] = v
    fmt = kread("plasma-localerc", "Formats", "LANG", "") or os.environ.get("LANG", "").strip() or "en_US.UTF-8"
    lang = _norm(_sys_lang() or fmt)          # the display language: the one delay-setlang set up
    layouts = kread("kxkbrc", "Layout", "LayoutList", "us")
    tz = d.get("Timezone", "UTC")
    # 시간대를 바꾼 직후에도 새 시간대의 시각이 보이도록, 시간대를 직접 넘겨서 지금 시각을 만들어요.
    # the time in the system's zone as timedatectl reports it now: this process read its zone once at start
    # (Python caches it), so after a change of 표준 시간대 the clock card stayed in the old zone until restart
    try:
        from zoneinfo import ZoneInfo
        now = datetime.datetime.now(ZoneInfo(tz))
    except Exception:
        now = datetime.datetime.now()
    table = _table()              # languages.conf, read once for both lists
    langs = [{"id": p[0], "label": p[4]} for p in table]
    if lang and lang not in [l["id"] for l in langs]:
        langs.insert(0, {"id": lang, "label": lang})
    cur = [x for x in layouts.split(",") if x]
    # the layouts of the current language and the ones in use can be switched on and off as well
    choices = list(LAYOUTS)
    for p in table:
        if p[0] == lang:
            cur_l = [x for x in p[1].split(",") if x]
            break
    else:
        cur_l = []
    for x in cur_l + cur:
        if x not in [a for a, _ in choices]:
            choices.append((x, x))
    return {
        "timezone": tz, "ntp": d.get("NTP") == "yes",
        "now": now.strftime(tr("%Y년 %-m월 %-d일 %H:%M")),
        "lang": lang, "langs": langs,
        "layouts": cur,
        "layoutChoices": [{"id": a, "label": b} for a, b in choices],
        "use24h": kread("plasma-localerc", "Formats", "LC_TIME", fmt) != "en_US.UTF-8",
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
    # Everything through delay-setlang (pkexec delay-sys-helper set-lang): /etc/locale.conf, the locale generated,
    # Plasma's language chain (system and this user), the keyboard layouts and fcitx5 input method of the
    # language, and in the background its input method package and translation files (delay-langpack, with a
    # notification). The session's files are written by it as well (the helper passes the caller's home), so a
    # cancelled password prompt changes nothing.
    rc, _ = sh(["pkexec", "/usr/lib/delayos/delay-sys-helper", "set-lang", loc], 300)
    if rc != 0:
        return {"ok": False}
    sh(["dbus-send", "--session", "--type=signal", "--reply-timeout=100", "/Layouts", "org.kde.keyboard.reloadConfig"])
    return {"ok": True, "system": True}


def set_layouts(lst):
    kwrite("kxkbrc", "Layout", "LayoutList", ",".join(lst))
    kwrite("kxkbrc", "Layout", "Use", "true")
    sh(["dbus-send", "--session", "--type=signal", "--reply-timeout=100", "/Layouts", "org.kde.keyboard.reloadConfig"])
    return {"ok": True}
