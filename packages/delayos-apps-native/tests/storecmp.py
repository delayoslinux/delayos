#!/usr/bin/env python3
# 하는 일: 스토어 C++ 뒷단(delay-store-sbcli)과 파이썬 뒷단(storeback/storegames/linuxapps)의 결과를 같은 PC에서 비교해요.
# 부르는 곳: 개발자 (빌드 VM 또는 테스트 VM). 사용법: storecmp.py <sbcli 경로> <airootfs 루트> [LANG ...]
import json, os, subprocess, sys
cli, root = sys.argv[1], sys.argv[2]
langs = sys.argv[3:] or ["ko_KR.UTF-8", "en_US.UTF-8"]
share = root + "/usr/share/delayos"
CASES = [("storegames", "view", []), ("storegames", "stats", [])] + \
        [("storegames", "search", [q]) for q in ("마인", "minecraft", "valve", "ro blox", "a", "스팀", "zzzz")]

def norm(x):
    return json.loads(json.dumps(x, ensure_ascii=False, sort_keys=True))

def py(lang, mod, fn, args):
    code = ("import sys,json;sys.path[:0]=[%r,%r];import %s as m;" % (share + "/apps/common", share + "/apps/store", mod)
            + "m.DATA=%r;m.DATA_D='/nonexistent';m.ART=%r;" % (share + "/store/games.json", share + "/store/games")
            + "print(json.dumps(m.%s(*json.loads(sys.argv[1])),ensure_ascii=False))" % fn)
    env = dict(os.environ, LANG=lang, LC_ALL=lang, DELAYOS_LANG="", DELAYOS_I18N_DIR=share + "/i18n")
    return json.loads(subprocess.run([sys.executable, "-c", code, json.dumps(args)], env=env, capture_output=True, text=True, check=True).stdout)

def cc(lang, mod, fn, args):
    env = dict(os.environ, LANG=lang, LC_ALL=lang, DELAYOS_LANG="", DELAYOS_I18N_DIR=share + "/i18n",
               DELAY_STORE_GAMES=share + "/store/games.json", DELAY_STORE_GAMES_D="/nonexistent", DELAY_STORE_ART=share + "/store/games")
    r = subprocess.run([cli, mod + "." + fn, json.dumps(args)], env=env, capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 else {"__error": r.stderr}

def diff(a, b, path=""):
    if type(a) != type(b) and not (isinstance(a, (int, float)) and isinstance(b, (int, float))):
        return ["%s: %r vs %r" % (path, a, b)]
    if isinstance(a, dict):
        out = []
        for k in sorted(set(a) | set(b)):
            out += diff(a.get(k, "<missing>"), b.get(k, "<missing>"), path + "." + k) if k in a and k in b else ["%s.%s: only in %s" % (path, k, "py" if k in a else "c++")]
        return out
    if isinstance(a, list):
        if len(a) != len(b):
            return ["%s: len %d vs %d" % (path, len(a), len(b))]
        return [d for i, (x, y) in enumerate(zip(a, b)) for d in diff(x, y, "%s[%d]" % (path, i))]
    return [] if a == b else ["%s: %r vs %r" % (path, a, b)]

bad = 0
for lang in langs:
    for mod, fn, args in CASES:
        d = diff(norm(py(lang, mod, fn, args)), norm(cc(lang, mod, fn, args)))
        print("%-12s %-10s %-14s %s" % (lang, mod + "." + fn, json.dumps(args, ensure_ascii=False)[:14], "OK" if not d else "DIFF %d" % len(d)))
        for x in d[:6]:
            print("    ", x[:200])
        bad += bool(d)
sys.exit(1 if bad else 0)
