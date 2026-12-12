#!/usr/bin/env python3
# 하는 일: 다른 언어(ar, de, … zh-TW) 번역 카탈로그를 만들어요. po/ko/*.po (영어 원문 → 한국어)와
#          /usr/share/delayos/i18n/<언어>.json (한국어 → 그 언어, QML 셸의 TrTable.js 와 같은 표)를 이어 붙여요.
#          표에 없는 문장은 빼요 (gettext 가 영어 원문을 보여 줘요 — TR-02 의 en 대체와 같음).
# 부르는 곳: meson.build (S1, 언어마다 custom_target → msgfmt). 사용: tr-catalog.py <lang> <lang.json> <ko.po...> > out.po
import json
import re
import sys

PH = re.compile(r"%(?:\d+|l?[sdu]|\.\d+f|f)")


def unquote(s):
    return json.loads(s) if s.startswith('"') else ""


def read_po(path):
    """(msgid, msgstr, c-format) of every entry; plural forms are not used by the shell."""
    out, cur, key, fmt = [], {}, None, False
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if line.startswith("#,"):
            fmt = "c-format" in line
        elif line.startswith("msgid "):
            if "msgid" in cur:
                out.append((cur["msgid"], cur.get("msgstr", ""), cur.get("fmt", False)))
            cur, key = {"msgid": unquote(line[6:]), "fmt": fmt}, "msgid"
            fmt = False
        elif line.startswith("msgstr "):
            cur["msgstr"], key = unquote(line[7:]), "msgstr"
        elif line.startswith('"') and key:
            cur[key] += unquote(line)
    if "msgid" in cur:
        out.append((cur["msgid"], cur.get("msgstr", ""), cur.get("fmt", False)))
    return [e for e in out if e[0]]


def po_str(s):
    return json.dumps(s, ensure_ascii=False)


def main():
    lang, table = sys.argv[1], json.load(open(sys.argv[2], encoding="utf-8"))
    # Qt-style tables use %1 %2 …; the shell's strings may use printf placeholders: compare with %1.. and put
    # the shell's own placeholders back into the translation
    print('msgid ""\nmsgstr ""\n"Project-Id-Version: delay-shell-native\\n"\n"PO-Revision-Date: 2026-12-12 00:00+0000\\n"\n'
          '"Last-Translator: DelayOS\\n"\n"Language-Team: DelayOS\\n"\n"MIME-Version: 1.0\\n"\n'
          '"Content-Type: text/plain; charset=UTF-8\\n"\n"Content-Transfer-Encoding: 8bit\\n"\n"Language: %s\\n"\n'
          % lang.replace("-", "_"))
    seen = set()
    for po in sys.argv[3:]:
        for mid, ko, fmt in read_po(po):
            if mid in seen or not ko:
                continue
            toks = PH.findall(ko)
            key = ko
            for i, t in enumerate(toks):
                key = key.replace(t, "\x00%d\x00" % (i + 1), 1)
            key = re.sub("\x00(\\d+)\x00", r"%\1", key)
            tr = table.get(key)
            if not tr:
                continue
            for i, t in enumerate(toks):
                tr = tr.replace("%%%d" % (i + 1), t)
            if PH.findall(tr) and sorted(PH.findall(tr)) != sorted(toks):
                continue   # placeholder mismatch: msgfmt --check would fail; keep the English
            seen.add(mid)
            if fmt:
                print("#, c-format")
            print("msgid %s\nmsgstr %s\n" % (po_str(mid), po_str(tr)))


if __name__ == "__main__":
    main()
