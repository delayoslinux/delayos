#!/usr/bin/env python3
# 하는 일: 번역 도우미예요 (한국어 문장을 qsTr로 감싸기, 뽑기, 빠진 번역 찾기, .ts 파일 만들기).
# 부르는 곳: tools/i18n-qm.sh (빌드 때). 손으로도 실행해요.
"""DelayOS UI translation helper (docs/ko/i18n.md).

  i18n.py wrap    [--func Tr.t] FILE_OR_DIR...   wrap Korean string literals of .qml/.js files in qsTr("...") (in place;
                                   idempotent). --func Tr.t for QML outside the apps (DelayUI/Tr.js: shell, plasmoids,
                                   lock/login screen, installer)
  i18n.py extract FILE_OR_DIR...   print the Korean texts found inside qsTr(...), Tr.t(...), tr(...) as a JSON list
  i18n.py missing TABLE.json FILE_OR_DIR...   texts that are in the sources (also .py: tr("...")) but not in the table
  i18n.py ts      TABLE.json OUT.ts FILE_OR_DIR...   Qt Linguist file for lrelease (tools/i18n-qm.sh -> i18n/en/common.qm)
  i18n.py check   TABLE.json       table sanity: keys with {placeholders}/%1 must keep them in the translation

Only literals that contain Hangul are touched. Literals next to a comparison (===, ==, !=, !==, case) are data keys, not
texts, and are left alone, as are import lines and comments. Korean stays the source language: with the Korean locale
qsTr returns the text unchanged, so wrapping never changes what a Korean user sees.
"""
import json
import os
import re
import sys

HANGUL = re.compile(r"[\uAC00-\uD7A3]")
STR = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def files(paths, exts=(".qml", ".js")):
    for p in paths:
        if os.path.isdir(p):
            for root, _, names in os.walk(p):
                for n in sorted(names):
                    if n.endswith(exts):
                        yield os.path.join(root, n)
        elif p.endswith(exts):
            yield p


def decode(lit):
    try:
        return json.loads('"' + lit + '"')
    except ValueError:
        return lit


def is_data_key(line, start, end):
    before = line[:start].rstrip()
    after = line[end:].lstrip()
    if re.search(r"(===|==|!==|!=|\bcase)$", before) or re.match(r"(===|==|!==|!=)", after):
        return True
    if before.endswith(("qsTr(", "Tr.t(")) or before.endswith("qsTrId(") or before.endswith("console.log(") or before.endswith("console.warn("):
        return True
    return False


def wrap_text(text, func="qsTr"):
    out, n = [], 0
    for line in text.split("\n"):
        s = line.lstrip()
        if s.startswith("//") or s.startswith("import ") or s.startswith("*") or s.startswith("/*") or s.startswith(".import ") or s.startswith(".pragma "):
            out.append(line)
            continue
        cut = line.find("//")                       # a trailing comment is left alone (a "//" inside a string is rare here)
        code, tail = (line, "") if cut < 0 or line[:cut].count('"') % 2 else (line[:cut], line[cut:])
        res, pos = [], 0
        for m in STR.finditer(code):
            if not HANGUL.search(m.group(1)) or is_data_key(code, m.start(), m.end()):
                continue
            res.append(code[pos:m.start()])
            res.append(func + "(" + m.group(0) + ")")
            pos = m.end()
            n += 1
        res.append(code[pos:])
        out.append("".join(res) + tail)
    return "\n".join(out), n


def texts(text, funcs=r"qsTr"):
    pat = r'\b(?:%s)\(\s*"((?:[^"\\\n]|\\.)*)"\s*\)' % funcs
    return [decode(m.group(1)) for m in re.finditer(pat, text) if HANGUL.search(m.group(1))]


ALL_FUNCS = r"qsTr|Tr\.t|tr"      # extract / missing: app QML (qsTr), shell QML (Tr.t), app Python (tr)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cmd = argv[1]
    if cmd == "wrap":
        total, func, paths = 0, "qsTr", argv[2:]
        if paths[:1] == ["--func"]:
            func, paths = paths[1], paths[2:]
        for f in files(paths):
            with open(f, encoding="utf-8", newline="") as fh:
                old = fh.read()
            crlf = "\r\n" in old
            new, n = wrap_text(old.replace("\r\n", "\n"), func)
            if n:
                with open(f, "w", encoding="utf-8", newline="") as fh:
                    fh.write(new.replace("\n", "\r\n") if crlf else new)
                print("%4d  %s" % (n, f))
                total += n
        print("wrapped", total)
        return 0
    if cmd in ("extract", "missing"):
        table = {}
        paths = argv[2:]
        if cmd == "missing":
            with open(argv[2], encoding="utf-8") as fh:
                table = json.load(fh)
            paths = argv[3:]
        found = set()
        for f in files(paths, (".qml", ".js", ".py")):
            with open(f, encoding="utf-8") as fh:
                found.update(texts(fh.read(), ALL_FUNCS))
        res = sorted(t for t in found if t not in table)
        print(json.dumps(res, ensure_ascii=False, indent=1))
        return 0
    if cmd == "ts":
        # ts TABLE.json OUT.ts FILE_OR_DIR...  -> Qt Linguist file (context = file name, as QML's qsTr uses);
        # compile it with:  /usr/lib/qt6/bin/lrelease OUT.ts -qm OUT.qm
        from xml.sax.saxutils import escape
        with open(argv[2], encoding="utf-8") as fh:
            table = json.load(fh)
        tlang = os.path.splitext(os.path.basename(argv[2]))[0].replace("-", "_")       # en.json -> en, pt-BR.json -> pt_BR
        out = ['<?xml version="1.0" encoding="utf-8"?>', "<!DOCTYPE TS>", '<TS version="2.1" language="%s" sourcelanguage="ko_KR">' % escape(tlang)]
        n = 0
        contexts = {}       # files with the same name (Main.qml of several apps) share one context
        for f in files(argv[4:]):
            with open(f, encoding="utf-8") as fh:
                contexts.setdefault(os.path.splitext(os.path.basename(f))[0], set()).update(texts(fh.read()))
        for ctx in sorted(contexts):
            # an empty English text ("개": "" - a Korean counter word English leaves out) cannot be stored in a
            # .qm (Qt treats it as untranslated): a zero-width space stands for it
            msgs = [(t, table[t] or "​") for t in sorted(contexts[ctx]) if t in table]
            if not msgs:
                continue
            out.append("<context><name>%s</name>" % escape(ctx))
            for src, tr in msgs:
                out.append("<message><source>%s</source><translation>%s</translation></message>" % (escape(src), escape(tr)))
                n += 1
            out.append("</context>")
        out.append("</TS>")
        with open(argv[3], "w", encoding="utf-8", newline="\n") as fh:
            fh.write("\n".join(out) + "\n")
        print("wrote", argv[3], n, "messages")
        return 0
    if cmd == "check":
        with open(argv[2], encoding="utf-8") as fh:
            table = json.load(fh)
        bad = 0
        for k, v in table.items():
            for ph in set(re.findall(r"%\d|\{[^}]*\}|\\n", k)):
                if ph not in v:
                    print("placeholder %r lost: %r -> %r" % (ph, k, v))
                    bad += 1
        print("checked", len(table), "entries,", bad, "problems")
        return 1 if bad else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))