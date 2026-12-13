#!/usr/bin/env python3
# 하는 일: 웹사이트 폴더(저장소 밖, 인자로 받음) 각 언어 페이지의 언어 메뉴, hreflang, sitemap을 맞춰요.
# 부르는 곳: 부르는 곳을 찾지 못함 (사이트를 고친 뒤 손으로 실행하는 도구).
"""Keep the language parts of the site folder (outside this repository, given as the argument) in step across every translated page.

Every language has a home page (/<path>/) and an install guide (/<path>/install/); English is at /.
For each page that exists this rewrites, from the table below:
  - <html lang dir>, the hreflang alternates and og:locale in <head>
  - the language menu in the top bar (<details class="langs">) and the language list in the footer
  - data-langhint on English pages (site.js offers the reader's own language, never redirects)
and it rewrites sitemap.xml. Run it after adding or changing a translated page:  python3 tools/site-langs.py <site folder>
"""
import html, os, re, sys

SITE = ""  # set from the command line in main()
ORIGIN = "https://delayos.org"

# code (hreflang / <html lang>), folder, name in its own language, og:locale, the word "Language"
LANGS = [
    ("en", "", "English", "en_US", "Language"),
    ("ko", "ko", "한국어", "ko_KR", "언어"),
    ("ja", "ja", "日本語", "ja_JP", "言語"),
    ("zh-CN", "zh-cn", "简体中文", "zh_CN", "语言"),
    ("zh-TW", "zh-tw", "繁體中文", "zh_TW", "語言"),
    ("de", "de", "Deutsch", "de_DE", "Sprache"),
    ("fr", "fr", "Français", "fr_FR", "Langue"),
    ("es", "es", "Español", "es_ES", "Idioma"),
    ("pt-BR", "pt-br", "Português (Brasil)", "pt_BR", "Idioma"),
    ("it", "it", "Italiano", "it_IT", "Lingua"),
    ("nl", "nl", "Nederlands", "nl_NL", "Taal"),
    ("pl", "pl", "Polski", "pl_PL", "Język"),
    ("ru", "ru", "Русский", "ru_RU", "Язык"),
    ("uk", "uk", "Українська", "uk_UA", "Мова"),
    ("tr", "tr", "Türkçe", "tr_TR", "Dil"),
    ("ar", "ar", "العربية", "ar_AR", "اللغة"),
    ("hi", "hi", "हिन्दी", "hi_IN", "भाषा"),
    ("th", "th", "ไทย", "th_TH", "ภาษา"),
    ("vi", "vi", "Tiếng Việt", "vi_VN", "Ngôn ngữ"),
    ("id", "id", "Bahasa Indonesia", "id_ID", "Bahasa"),
]
RTL = {"ar"}
PAGES = ["", "install/"]          # home, install guide
GLOBE = ('<svg viewBox="0 0 24 24" aria-hidden="true"><circle cx="12" cy="12" r="9"/>'
         '<path d="M3 12h18M12 3c2.5 2.7 3.8 5.7 3.8 9s-1.3 6.3-3.8 9c-2.5-2.7-3.8-5.7-3.8-9S9.5 5.7 12 3z"/></svg>')


def url(folder, page):
    return "/" + (folder + "/" if folder else "") + page


def path_of(folder, page):
    return os.path.join(SITE, folder, page, "index.html")


def available(page):
    return [l for l in LANGS if os.path.exists(path_of(l[1], page))]


def menu(cur, page, langs):
    items = []
    for code, folder, name, _, _ in langs:
        here = ' aria-current="true"' if code == cur[0] else ""
        items.append(f'<li><a href="{url(folder, page)}" lang="{code}" hreflang="{code}" data-setlang="{code}"{here}>{html.escape(name)}</a></li>')
    return (f'<details class="langs"><summary aria-label="{html.escape(cur[4])}">{GLOBE}<span>{html.escape(cur[2])}</span></summary>'
            f'<ul>{"".join(items)}</ul></details>')


def foot(cur, page, langs):
    links = "".join(f'<a href="{url(f, page)}" lang="{c}" hreflang="{c}" data-setlang="{c}"'
                    f'{" aria-current=\"true\"" if c == cur[0] else ""}>{html.escape(n)}</a>' for c, f, n, _, _ in langs)
    return f'<nav class="foot-langs" aria-label="{html.escape(cur[4])}">{links}</nav>'


def fix(lang, page, langs):
    p = path_of(lang[1], page)
    s = open(p, encoding="utf-8").read()
    code = lang[0]
    s = re.sub(r'<html[^>]*>', f'<html lang="{code}"' + (' dir="rtl"' if code in RTL else "") + ">", s, count=1)
    alts = [f'<link rel="alternate" hreflang="{c}" href="{ORIGIN}{url(f, page)}">' for c, f, _, _, _ in langs]
    alts.append(f'<link rel="alternate" hreflang="x-default" href="{ORIGIN}{url("", page)}">')
    s = re.sub(r'(?:<link rel="alternate" hreflang="[^"]+" href="[^"]+">\n)+', "\n".join(alts) + "\n", s, count=1)
    s = re.sub(r'<meta property="og:locale" content="[^"]*">', f'<meta property="og:locale" content="{lang[3]}">', s, count=1)
    # the top bar: the old single link, or a menu written before
    m = menu(lang, page, langs)
    if '<details class="langs">' in s:
        s = re.sub(r'<details class="langs">.*?</details>', lambda _: m, s, count=1, flags=re.S)
    else:
        s = re.sub(r'<a class="lang"[^>]*>[^<]*</a>', lambda _: m, s, count=1)
    # the footer: no language link among the other links, the full list under them
    s = re.sub(r'(<div class="foot-links">.*?)<a href="[^"]*" lang="[^"]*"[^>]*data-setlang="[^"]*"[^>]*>[^<]*</a>(</div>)', r'\1\2', s, count=1, flags=re.S)
    f = foot(lang, page, langs)
    if '<nav class="foot-langs"' in s:
        s = re.sub(r'<nav class="foot-langs".*?</nav>', lambda _: f, s, count=1, flags=re.S)
    else:
        s = s.replace("\n</footer>", '\n  <div class="wrap">' + f + "</div>\n</footer>", 1)
    s = re.sub(r'<body[^>]*>', '<body data-langhint="auto">' if code == "en" else "<body>", s, count=1)
    open(p, "w", encoding="utf-8", newline="\n").write(s)


def sitemap():
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9" xmlns:xhtml="http://www.w3.org/1999/xhtml">']
    for page in PAGES:
        langs = available(page)
        alts = "".join(f'<xhtml:link rel="alternate" hreflang="{c}" href="{ORIGIN}{url(f, page)}"/>' for c, f, _, _, _ in langs)
        for c, f, _, _, _ in langs:
            out.append(f"  <url><loc>{ORIGIN}{url(f, page)}</loc>{alts}</url>")
    out.append("</urlset>")
    open(os.path.join(SITE, "sitemap.xml"), "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")


def main():
    global SITE
    if len(sys.argv) != 2 or not os.path.isfile(os.path.join(sys.argv[1], "index.html")):
        print("usage: site-langs.py <site folder with index.html>", file=sys.stderr)
        return 2
    SITE = sys.argv[1]
    for page in PAGES:
        langs = available(page)
        for l in langs:
            fix(l, page, langs)
    sitemap()
    print("languages:", ", ".join(l[0] for l in available("")))


if __name__ == "__main__":
    sys.exit(main())
