# 하는 일: 지역 형식을 항목별로 정해요. 기본 지역(LANG)과 숫자, 시간, 통화, 측정 단위, 용지 크기를 따로 고르고
#   보기(1,234.56, 날짜, 금액)를 만들어요. ~/.config/plasma-localerc [Formats]에 KDE 지역 설정 창과 같게 써요.
# 부르는 곳: settings/qml/pages/RegionFormats.qml이 win.call("sb.regionfmt.…")로 불러요.
"""Per-category region formats (KDE's kcm_regionandlang window had this): plasma-localerc [Formats] LANG and
LC_NUMERIC / LC_TIME / LC_MONETARY / LC_MEASUREMENT / LC_PAPER. A category without a key follows LANG (that is
how the KDE window writes it); startplasma exports the keys at the next login."""
import os

from syskit import sh, kread, kwrite
from i18n import tr
from .timelang import _generated, _norm, _sys_cats, _sys_lang, _table

CATS = ("LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER")
FILE = "plasma-localerc"

# Korean names of languages and countries (no babel here); anything else shows its code
_LANGS = {
    "af": "아프리칸스어", "am": "암하라어", "ar": "아랍어", "as": "아삼어", "az": "아제르바이잔어", "be": "벨라루스어",
    "bg": "불가리아어", "bn": "벵골어", "bs": "보스니아어", "ca": "카탈로니아어", "cs": "체코어", "cy": "웨일스어",
    "da": "덴마크어", "de": "독일어", "el": "그리스어", "en": "영어", "eo": "에스페란토어", "es": "스페인어",
    "et": "에스토니아어", "eu": "바스크어", "fa": "페르시아어", "fi": "핀란드어", "fil": "필리핀어", "fr": "프랑스어",
    "ga": "아일랜드어", "gl": "갈리시아어", "gu": "구자라트어", "he": "히브리어", "hi": "힌디어", "hr": "크로아티아어",
    "hu": "헝가리어", "hy": "아르메니아어", "id": "인도네시아어", "is": "아이슬란드어", "it": "이탈리아어",
    "ja": "일본어", "ka": "조지아어", "kk": "카자흐어", "km": "크메르어", "kn": "칸나다어", "ko": "한국어",
    "ky": "키르기스어", "lo": "라오어", "lt": "리투아니아어", "lv": "라트비아어", "mk": "마케도니아어",
    "ml": "말라얄람어", "mn": "몽골어", "mr": "마라티어", "ms": "말레이어", "my": "미얀마어", "nb": "노르웨이어(보크몰)",
    "ne": "네팔어", "nl": "네덜란드어", "nn": "노르웨이어(뉘노르스크)", "pa": "펀자브어", "pl": "폴란드어",
    "pt": "포르투갈어", "ro": "루마니아어", "ru": "러시아어", "sa": "산스크리트어", "si": "싱할라어", "sk": "슬로바키아어",
    "sl": "슬로베니아어", "sq": "알바니아어", "sr": "세르비아어", "sv": "스웨덴어", "sw": "스와힐리어",
    "ta": "타밀어", "te": "텔루구어", "tg": "타지크어", "th": "태국어", "tok": "토키포나", "tr": "터키어", "uk": "우크라이나어",
    "ur": "우르두어", "uz": "우즈베크어", "vi": "베트남어", "zh": "중국어", "C": "기본(C)",
}
_COUNTRIES = {
    "AE": "아랍에미리트", "AR": "아르헨티나", "AT": "오스트리아", "AU": "오스트레일리아", "BE": "벨기에", "BG": "불가리아",
    "BR": "브라질", "BY": "벨라루스", "CA": "캐나다", "CH": "스위스", "CL": "칠레", "CN": "중국", "CO": "콜롬비아",
    "CZ": "체코", "DE": "독일", "DK": "덴마크", "EE": "에스토니아", "EG": "이집트", "ES": "스페인", "FI": "핀란드",
    "FR": "프랑스", "GB": "영국", "GR": "그리스", "HK": "홍콩", "HR": "크로아티아", "HU": "헝가리",
    "ID": "인도네시아", "IE": "아일랜드", "IL": "이스라엘", "IN": "인도", "IR": "이란", "IS": "아이슬란드",
    "IT": "이탈리아", "JP": "일본", "KR": "대한민국", "KZ": "카자흐스탄", "LT": "리투아니아", "LU": "룩셈부르크",
    "LV": "라트비아", "MX": "멕시코", "MY": "말레이시아", "NG": "나이지리아", "NL": "네덜란드", "NO": "노르웨이",
    "NZ": "뉴질랜드", "PE": "페루", "PH": "필리핀", "PK": "파키스탄", "PL": "폴란드", "PT": "포르투갈",
    "RO": "루마니아", "RS": "세르비아", "RU": "러시아", "SA": "사우디아라비아", "SE": "스웨덴", "SG": "싱가포르",
    "SI": "슬로베니아", "SK": "슬로바키아", "TH": "태국", "TR": "튀르키예", "TW": "대만", "UA": "우크라이나",
    "US": "미국", "VE": "베네수엘라", "VN": "베트남", "ZA": "남아프리카 공화국",
}


def _label(loc, conf):
    """ko_KR.UTF-8 -> 한국어 (대한민국); a code without a name falls back to languages.conf, then the code."""
    code = loc.split(".")[0]
    mod = loc.split("@", 1)[1] if "@" in loc else ""
    ll, _, cc = code.partition("_")
    if ll in _LANGS:
        s = tr(_LANGS[ll])
        if cc:
            s += " (%s)" % (tr(_COUNTRIES[cc]) if cc in _COUNTRIES else cc)
    elif conf.get(loc):
        s = conf[loc]
    else:
        s = code
    return s + (" @" + mod if mod else "")


def _money(d, neg=False):
    """1234.56 in the LC_MONETARY of `locale -k` (d): symbol place, grouping, decimals."""
    def num(key, default):
        try:
            return int(d.get(key, default))
        except ValueError:
            return default
    frac = num("frac_digits", 2)
    frac = frac if 0 <= frac <= 4 else 2
    v = "%.*f" % (frac, 1234.56)
    ip, _, fp = v.partition(".")
    g = d.get("mon_grouping", "3").split(";")[0]
    sep = d.get("mon_thousands_sep", "")
    if g.isdigit() and 0 < int(g) < len(ip) and sep:
        ip = ip[:-int(g)] + sep + ip[-int(g):]
    amt = ip + ((d.get("mon_decimal_point", ".") or ".") + fp if fp else "")
    sym = d.get("currency_symbol", "")
    space = " " if num("p_sep_by_space", 0) == 1 else ""
    return (sym + space + amt) if num("p_cs_precedes", 1) == 1 else (amt + space + sym)


def _samples(cur):
    """Samples for the chosen locales, one shell: number (printf %'), date and time (date %x %X), money,
    measurement and paper (locale -k)."""
    env = {"LC_ALL": "", "LANG": "C", "LC_CTYPE": "C.UTF-8"}
    for k in CATS:
        env[k] = cur[k]
    script = ('locale -k LC_MONETARY LC_MEASUREMENT LC_PAPER; '
              'echo "number=$(LC_ALL="$LC_NUMERIC" /usr/bin/printf "%\'.2f" 1234.56)"; '
              'echo "date=$(date "+%x %X")"')
    rc, o = sh(["sh", "-c", script], 5, env)
    d = {}
    for line in o.splitlines():
        k, _, v = line.partition("=")
        d.setdefault(k, v.strip().strip('"'))
    try:
        h, w = int(d.get("height", 0)), int(d.get("width", 0))
    except ValueError:
        h = w = 0
    paper = "A4" if (w, h) == (210, 297) else "Letter" if (w, h) == (216, 279) else ("%d×%d mm" % (w, h) if w else "")
    meas = d.get("measurement", "")
    return {
        "LC_NUMERIC": d.get("number", ""),
        "LC_TIME": d.get("date", ""),
        "LC_MONETARY": _money(d) if "currency_symbol" in d else "",
        "LC_MEASUREMENT": tr("미터법 (cm, kg)") if meas == "1" else tr("미국식 (인치, 파운드)") if meas == "2" else "",
        "LC_PAPER": paper,
    }


def state():
    """list: generated UTF-8 locales with Korean names; lang: [Formats] LANG (or the system language);
    cats: per category the saved locale ("" = follows lang); samples of what is in effect for each."""
    conf = {p[0]: p[4] for p in _table()}
    locs = _generated()
    lang = _norm(kread(FILE, "Formats", "LANG", "") or _sys_lang() or os.environ.get("LANG", "") or "en_US.UTF-8")
    # a category plasma-localerc does not set is what /etc/locale.conf's LC_* line says (the installer's region)
    sysc = _sys_cats()
    cats = {k: _norm(kread(FILE, "Formats", k, "")) or sysc.get(k, "") for k in CATS}
    cats = {k: ("" if v == lang else v) for k, v in cats.items()}
    for l in [lang] + list(cats.values()):
        if l and l not in locs:
            locs.append(l)                     # saved but not generated (any more): still shown as the choice
    lst = sorted(({"id": l, "label": _label(l, conf)} for l in locs), key=lambda x: x["label"])
    eff = {k: cats[k] or lang for k in CATS}
    return {"list": lst, "lang": lang, "cats": cats, "samples": _samples(eff)}


def set_lang(loc):
    """기본 지역 (LANG). The categories set one by one stay as they are (as in KDE's window)."""
    loc = _norm(str(loc))
    if loc not in _generated():
        return {"ok": False}
    return {"ok": kwrite(FILE, "Formats", "LANG", loc)}


def set_cat(cat, loc):
    """One category: a generated locale, or "" to follow the region (the key is removed)."""
    loc = _norm(str(loc))
    if cat not in CATS:
        return {"ok": False}
    if not loc:
        had = kread(FILE, "Formats", "LANG", "")
        lang = _norm(had or _sys_lang() or os.environ.get("LANG", "") or "en_US.UTF-8")
        if _sys_cats().get(cat, lang) != lang:
            # /etc/locale.conf sets this category to another locale: removing the key would leave that one
            if not had:
                kwrite(FILE, "Formats", "LANG", lang)
            return {"ok": kwrite(FILE, "Formats", cat, lang)}
        rc, _ = sh(["kwriteconfig6", "--file", FILE, "--group", "Formats", "--key", cat, "--delete"])
        return {"ok": rc == 0}
    if loc not in _generated():
        return {"ok": False}
    if not kread(FILE, "Formats", "LANG", ""):
        # LANG is what the categories fall back to: written too, as the KDE window does
        kwrite(FILE, "Formats", "LANG", _norm(_sys_lang() or os.environ.get("LANG", "") or "en_US.UTF-8"))
    return {"ok": kwrite(FILE, "Formats", cat, loc)}
