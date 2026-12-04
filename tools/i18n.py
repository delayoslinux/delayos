#!/usr/bin/env python3
"""DelayOS UI translation helper (docs/ko/i18n.md).

  i18n.py wrap    FILE_OR_DIR...   wrap Korean string literals of .qml/.js files in qsTr("...") (in place; idempotent)
  i18n.py extract FILE_OR_DIR...   print the Korean texts found inside qsTr("...") as a JSON list (sorted, unique)
  i18n.py missing TABLE.json FILE_OR_DIR...   texts that are in the sources but not in the table
  i18n.py ts      TABLE.json OUT.ts FILE_OR_DIR...   Qt Linguist file for lrelease (-> /usr/share/delayos/i18n/<lang>/<app>.qm)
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
    if before.endswith("qsTr(") or before.endswith("qsTrId(") or before.endswith("console.log(") or before.endswith("console.warn("):
        return True
    return False


def wrap_text(text):
    out, n = [], 0
    for line in text.split("\n"):
        s = line.lstrip()
        if s.startswith("//") or s.startswith("import ") or s.startswith("*") or s.startswith("/*"):
            out.append(line)
            continue
        cut = line.find("//")                       # a trailing comment is left alone (a "//" inside a string is rare here)
        code, tail = (line, "") if cut < 0 or line[:cut].count('"') % 2 else (line[:cut], line[cut:])
        res, pos = [], 0
        for m in STR.finditer(code):
            if not HANGUL.search(m.group(1)) or is_data_key(code, m.start(), m.end()):
                continue
            res.append(code[pos:m.start()])
            res.append('qsTr(' + m.group(0) + ')')
            pos = m.end()
            n += 1
        res.append(code[pos:])
        out.append("".join(res) + tail)
    return "\n".join(out), n


def texts(text):
    return [decode(m.group(1)) for m in re.finditer(r'qsTr\(\s*"((?:[^"\\\n]|\\.)*)"\s*\)', text) if HANGUL.search(m.group(1))]


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cmd = argv[1]
    if cmd == "wrap":
        total = 0
        for f in files(argv[2:]):
            with open(f, encoding="utf-8", newline="") as fh:
                old = fh.read()
            crlf = "\r\n" in old
            new, n = wrap_text(old.replace("\r\n", "\n"))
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
        for f in files(paths):
            with open(f, encoding="utf-8") as fh:
                found.update(texts(fh.read()))
        res = sorted(t for t in found if t not in table)
        print(json.dumps(res, ensure_ascii=False, indent=1))
        return 0
    if cmd == "ts":
        # ts TABLE.json OUT.ts FILE_OR_DIR...  -> Qt Linguist file (context = file name, as QML's qsTr uses);
        # compile it with:  /usr/lib/qt6/bin/lrelease OUT.ts -qm OUT.qm
        from xml.sax.saxutils import escape
        with open(argv[2], encoding="utf-8") as fh:
            table = json.load(fh)
        out = ['<?xml version="1.0" encoding="utf-8"?>', "<!DOCTYPE TS>", '<TS version="2.1" language="en_US" sourcelanguage="ko_KR">']
        n = 0
        for f in files(argv[4:]):
            with open(f, encoding="utf-8") as fh:
                found = sorted(set(texts(fh.read())))
            msgs = [(t, table[t]) for t in found if table.get(t)]
            if not msgs:
                continue
            out.append("<context><name>%s</name>" % escape(os.path.splitext(os.path.basename(f))[0]))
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