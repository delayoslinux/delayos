# 하는 일: 표준 시간대, 자동 시간 맞춤, 표시 언어, 자판 배열을 읽고 바꿔요.
# 부르는 곳: settings/qml/pages/Time.qml이 win.call("sb.timelang.…")로 불러요.
"""Time & language: timedatectl (system), delay-setlang through delay-sys-helper set-lang (language), kxkbrc (session)."""
import datetime
import os
from syskit import sh, out, kread, kwrite, have, parallel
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


def _current_layouts():
    """([layouts], [variants]) that can really be typed: the keyboard-<layout>[-<variant>] items of fcitx5's
    group. kxkbrc is not that list: fcitx5 writes its default layout alone into it every time it starts, so a
    list kept there was back to one layout after the next login. Without fcitx5 or its profile: kxkbrc."""
    lay, var = [], []
    if have("fcitx5") and not have("kime"):
        try:
            items = False
            with open(os.path.expanduser("~/.config/fcitx5/profile"), encoding="utf-8") as f:
                for l in f:
                    l = l.strip()
                    if l.startswith("["):
                        items = l.startswith("[Groups/0/Items/")
                    elif items and l.startswith("Name=keyboard-"):
                        n = l[14:].split("-", 1)
                        lay.append(n[0])
                        var.append(n[1] if len(n) > 1 else "")
        except OSError:
            pass
    if not lay:
        lay = [x for x in kread("kxkbrc", "Layout", "LayoutList", "us").split(",") if x]
        var = kread("kxkbrc", "Layout", "VariantList", "").split(",")
    return lay, var


def state():
    d = {}
    for l in out(["timedatectl", "show"]).splitlines():
        if "=" in l:
            k, v = l.split("=", 1)
            d[k] = v
    fmt = kread("plasma-localerc", "Formats", "LANG", "") or os.environ.get("LANG", "").strip() or "en_US.UTF-8"
    lang = _norm(_sys_lang() or fmt)          # the display language: the one delay-setlang set up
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
    cur = _current_layouts()[0]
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
        # 날짜 및 시간 직접 설정: the fields start at the time now
        "date": now.strftime("%Y-%m-%d"), "time": now.strftime("%H:%M"),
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
    rc, _ = sh(["timedatectl", "set-timezone", tz], 600)   # 12-10: 60 s cut off a password prompt still open
    return {"ok": rc == 0}


def set_ntp(on):
    rc, _ = sh(["timedatectl", "set-ntp", "true" if on else "false"], 600)   # 12-10: 60 s cut off a password prompt still open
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
    import re
    lst = [str(x) for x in (lst or [])]
    if not lst or not all(re.match(r"^[A-Za-z0-9_-]+$", x) for x in lst):
        return {"ok": False}
    # VariantList goes by position (kr + kr104 for Korean): keep each layout's own variant, else a removed first
    # layout leaves "us" with the variant "kr104" and the keyboard breaks
    old, oldv = _current_layouts()
    vmap = {}
    for i, x in enumerate(old):
        vmap.setdefault(x, oldv[i] if i < len(oldv) else "")
    kwrite("kxkbrc", "Layout", "LayoutList", ",".join(lst))
    kwrite("kxkbrc", "Layout", "VariantList", ",".join(vmap.get(x, "") for x in lst))
    kwrite("kxkbrc", "Layout", "Use", "true")
    sh(["dbus-send", "--session", "--type=signal", "--reply-timeout=100", "/Layouts", "org.kde.keyboard.reloadConfig"])
    # fcitx5 (KWin's input method) decides the layouts that can be typed: the list goes into its group as well,
    # or the switch did nothing and was back at the next login (2026.12.24 bug check)
    sh(["/usr/lib/delayos/delay-layout-sync", ",".join(lst), ",".join(vmap.get(x, "") for x in lst)], 15)
    return {"ok": True}


# ---- 날짜와 시간 직접 설정 (KDE's date and time window had this) -------------------------------------------
def set_time(date, hm):
    """Set the clock by hand: date "YYYY-MM-DD", time "HH:MM" (24 h). Only while 자동으로 시간 설정 is off:
    timedatectl refuses it while NTP runs. The password prompt comes from polkit (org.freedesktop.timedate1)."""
    import re
    if not re.match(r"^\d{4}-\d{2}-\d{2}$", str(date)) or not re.match(r"^\d{1,2}:\d{2}$", str(hm)):
        return {"ok": False, "msg": "format"}
    try:
        t = datetime.datetime.strptime("%s %s" % (date, hm), "%Y-%m-%d %H:%M")
    except ValueError:
        return {"ok": False, "msg": "format"}
    if not 2000 <= t.year <= 2099:
        return {"ok": False, "msg": "format"}
    rc, _ = sh(["timedatectl", "set-time", t.strftime("%Y-%m-%d %H:%M:00")], 600)   # 12-10: 60 s cut off a password prompt still open
    return {"ok": rc == 0}


# ---- 지역 형식 (KDE's region window had this): plasma-localerc [Formats] ------------------------------------
def _sys_cats():
    """LC_* lines of /etc/locale.conf. The installer writes them when the region differs from the language
    (English with Korean dates), and they are in every session's environment: where plasma-localerc says
    nothing about a category, this is what is in effect. (12-26: the page showed "the same as the display
    language" on such a PC, and choosing a format changed nothing, because only LANG was written.)"""
    res = {}
    try:
        with open("/etc/locale.conf", encoding="utf-8") as f:
            for line in f:
                k, sep, v = line.strip().partition("=")
                v = v.strip('"')
                if sep and k.startswith("LC_") and v:
                    res[k] = _norm(v)
    except OSError:
        pass
    return res


# the categories a format sample shows (regionfmt's CATS)
_FMT_KEYS = ("LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER")
_LC_KEYS = ("LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_MEASUREMENT", "LC_COLLATE", "LC_CTYPE", "LC_PAPER",
            "LC_ADDRESS", "LC_NAME", "LC_TELEPHONE")


def _generated():
    """UTF-8 locales this system has (locale -a): only those can be used without generating one first."""
    res = []
    for l in out(["locale", "-a"]).splitlines():
        l = l.strip()
        if "." in l and l.split(".", 1)[1].lower().replace("-", "").startswith("utf8") and "_" in l:
            n = _norm(l)
            if n not in res:
                res.append(n)
    return res


def _sample(loc):
    """How a date, a number and an amount of money look in loc (strftime / printf of that locale)."""
    # the format in double quotes, so its ' (thousands grouping) needs no shell quoting trick: the old '\'' idiom in a
    # plain Python string reached bash as three quotes and the command always failed (no sample shown)
    rc, o = sh(["bash", "-c", 'printf "%s  ·  %\'.2f  ·  %s" "$(date "+%x %X")" 1234567.89 "$(locale currency_symbol)"'],
               5, {"LC_ALL": loc})
    return o.strip() if rc == 0 else ""


def formats():
    """The format choices: "" (the same as the display language) and every generated UTF-8 locale, each with a
    sample; cur = the locale in effect for the formats ("" when it is the display language): per category
    plasma-localerc [Formats], else the LC_* line of /etc/locale.conf, else LANG."""
    names = {p[0]: p[4] for p in _table()}
    lang = _norm(_sys_lang() or os.environ.get("LANG", "") or "en_US.UTF-8")
    base = _norm(kread("plasma-localerc", "Formats", "LANG", "")) or lang
    sysc = _sys_cats()
    eff = {_norm(kread("plasma-localerc", "Formats", k, "")) or sysc.get(k, "") or base for k in _FMT_KEYS}
    detailed = len(eff) > 1
    cur = base if detailed else eff.pop()
    if cur == lang and not detailed:
        cur = ""
    locs = _generated()
    if cur and cur not in locs:
        locs.insert(0, cur)
    locs.sort(key=lambda x: (names.get(x, x)).lower())
    # 주의(성능): 이걸 바꾸면 느려져요 — 보기 글(날짜, 숫자, 통화)은 로캘마다 셸을 띄우니 동시에 만들어요.
    samples = parallel(*[(lambda l=l: _sample(l)) for l in [lang] + locs])
    lst = [{"id": "", "label": tr("표시 언어와 같게"), "sample": samples[0]}]
    for l, s in zip(locs, samples[1:]):
        lst.append({"id": l, "label": "%s (%s)" % (names[l], l.split(".")[0]) if names.get(l) else l.split(".")[0], "sample": s})
    return {"cur": cur, "detailed": detailed, "list": lst}


def set_formats(loc):
    """One locale for every format (dates, numbers, money, measurement, paper ...), "" = the display language.
    Formats set one by one in KDE's window are replaced. Plasma applies [Formats] at the next login."""
    loc = str(loc)
    if loc and loc not in _generated():
        return {"ok": False}
    if not loc:
        loc = _norm(_sys_lang() or "en_US.UTF-8")
    ok = kwrite("plasma-localerc", "Formats", "LANG", loc)
    sysc = _sys_cats()
    for k in _LC_KEYS:
        if sysc.get(k, loc) != loc:
            kwrite("plasma-localerc", "Formats", k, loc)     # /etc/locale.conf sets this category: said here too
        else:
            sh(["kwriteconfig6", "--file", "plasma-localerc", "--group", "Formats", "--key", k, "--delete"])
    return {"ok": bool(ok)}
