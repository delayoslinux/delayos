#!/usr/bin/env python3
# 하는 일: 스토어 C++ 뒷단(delay-store-sbcli)과 파이썬 뒷단(storeback/storegames)의 결과를 같은 PC에서 비교해요.
#          파이썬과 C++ 은 서로 다른 HOME(캐시 폴더)을 써서, 한쪽이 만든 캐시를 다른 쪽이 그대로 쓰지 않아요.
# 부르는 곳: 개발자 (빌드 VM 또는 테스트 VM). 사용법: storecmp.py <sbcli 경로> <airootfs 루트> [LANG ...]
import json, os, shutil, subprocess, sys, tempfile
cli, root = sys.argv[1], sys.argv[2]
langs = sys.argv[3:] or ["ko_KR.UTF-8", "en_US.UTF-8"]
share = root + "/usr/share/delayos"
tmp = tempfile.mkdtemp(prefix="storecmp")
STUB = r'''
import sys, types
class _Meta(type):
    def __getattr__(c, n):
        if n.startswith("__"): raise AttributeError(n)
        return _D
class _D(metaclass=_Meta):
    def __init__(self, *a, **k): pass
    def __call__(self, *a, **k): return a[0] if len(a) == 1 and callable(a[0]) else self
    def __getattr__(self, n):
        if n.startswith("__"): raise AttributeError(n)
        return _D()
class _Mod(types.ModuleType):
    def __getattr__(self, n):
        if n.startswith("__"): raise AttributeError(n)
        return _D
for _n in ("PySide6", "PySide6.QtCore", "PySide6.QtQml", "PySide6.QtGui", "PySide6.QtWidgets", "PySide6.QtNetwork", "PySide6.QtQuick"):
    sys.modules[_n] = _Mod(_n)
'''
H = {"py": tmp + "/hpy", "cc": tmp + "/hcc"}

GAMES = [("storegames", "view", []), ("storegames", "stats", [])] + \
        [("storegames", "search", [q]) for q in ("마인", "minecraft", "valve", "ro blox", "a", "스팀", "zzzz")]
BACK = [("storeback", "home", []), ("storeback", "recommended", []), ("storeback", "online", []), ("storeback", "edition", []),
        ("storeback", "installed_ids", []), ("storeback", "installed_apps", []), ("storeback", "engine_plan", ["line"]),
        ("storeback", "engine_plan", ["org.mozilla.firefox"])] + \
       [("storeback", "category", [c]) for c in ("popular", "Browsers", "Chat", "Media", "Office", "Creative", "Development", "Hardware", "Utilities", "Gaming", "Education", "Windows", "trending", "Game")] + \
       [("storeback", "search", [q]) for q in ("firefox", "크롬", "gimp", "video editor", "a", "ㅋ", "zzzzqq")] + \
       [("storeback", "details", [i]) for i in ("org.mozilla.firefox", "com.google.Chrome", "steam", "org.gimp.GIMP", "com.valvesoftware.Steam", "line", "nvidia-settings", "nope.nothing")] + \
       [("storeback", "launch_argv", a) for a in (["org.mozilla.firefox", "repo", "firefox"], ["com.valvesoftware.Steam", "flathub", "com.valvesoftware.Steam"], ["htop", "repo", "htop"])]
LX = [("linuxapps", "status", []), ("linuxapps", "usage", [])] + [("linuxapps", "catalog", [d]) for d in ("debian", "ubuntu", "fedora", "arch")]
CASES = GAMES + BACK + LX

def norm(x):
    return json.loads(json.dumps(x, ensure_ascii=False, sort_keys=True))

def env_for(lang, who):
    e = dict(os.environ, LANG=lang, LC_ALL=lang, DELAYOS_LANG="", DELAYOS_I18N_DIR=share + "/i18n", HOME=H[who],
             DELAY_STORE_CATALOG=share + "/store/catalog.json", DELAY_STORE_RECOMMENDED=share + "/store/recommended.json",
             DELAY_STORE_GAMES=share + "/store/games.json", DELAY_STORE_GAMES_D="/nonexistent", DELAY_STORE_ART=share + "/store/games")
    os.makedirs(H[who], exist_ok=True)
    return e

def py(lang, mod, fn, args):
    code = (STUB + "import sys,json;sys.path[:0]=[%r,%r,%r];import %s as m;" % (share + "/apps/common", share + "/apps/syskit", share + "/apps/store", mod)
            + ("m.DATA=%r;m.DATA_D='/nonexistent';m.ART=%r;" % (share + "/store/games.json", share + "/store/games") if mod == "storegames" else "")
            + ("m.build_index();" if mod == "storeback" else "") + "r=m.%s(*json.loads(sys.argv[1]))\nprint(json.dumps(r,ensure_ascii=False))" % fn)
    r = subprocess.run([sys.executable, "-c", code, json.dumps(args)], env=env_for(lang, "py"), capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 and r.stdout.strip() else {"__error": r.stderr[-400:]}

def cc(lang, mod, fn, args):
    r = subprocess.run([cli, mod + "." + fn, json.dumps(args)], env=env_for(lang, "cc"), capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 else {"__error": r.stderr}

def diff(a, b, path=""):
    if type(a) != type(b) and not (isinstance(a, (int, float)) and isinstance(b, (int, float))):
        return ["%s: %r vs %r" % (path, str(a)[:80], str(b)[:80])]
    if isinstance(a, dict):
        out = []
        for k in sorted(set(a) | set(b)):
            if k in a and k in b:
                out += diff(a[k], b[k], path + "." + k)
            else:
                out.append("%s.%s: only in %s" % (path, k, "py" if k in a else "c++"))
        return out
    if isinstance(a, list):
        if len(a) != len(b):
            return ["%s: len %d vs %d (first diff id py=%s c++=%s)" % (path, len(a), len(b), str((a[:1] or [''])[0])[:60], str((b[:1] or [''])[0])[:60])]
        return [d for i, (x, y) in enumerate(zip(a, b)) for d in diff(x, y, "%s[%d]" % (path, i))]
    return [] if a == b else ["%s: %r vs %r" % (path, str(a)[:80], str(b)[:80])]

bad = 0
for lang in langs:
    for h in H.values():          # a fresh cache per language: the first call builds the index, the rest read it
        shutil.rmtree(h, ignore_errors=True)
        # a Linux-apps state with two apps and one container, the same in both homes
        os.makedirs(h + "/.local/share/delayos", exist_ok=True)
        with open(h + "/.local/share/delayos/linuxapps.json", "w") as f:
            json.dump({"debian": {"created": 1, "apps": {"gimp": {"name": "GIMP", "files": ["a.desktop"], "when": 5, "x": 1},
                                                          "geany": {"name": "Geany", "files": [], "when": 6}}}, "fedora": {"apps": {}}}, f)
        os.makedirs(h + "/.local/share/containers/storage/overlay-containers", exist_ok=True)
        with open(h + "/.local/share/containers/storage/overlay-containers/containers.json", "w") as f:
            json.dump([{"names": ["delay-debian"]}], f)
    for mod, fn, args in CASES:
        d = diff(norm(py(lang, mod, fn, args)), norm(cc(lang, mod, fn, args)))
        print("%-12s %-10s %-13s %-30s %s" % (lang, mod + "." + fn, "", json.dumps(args, ensure_ascii=False)[:30], "OK" if not d else "DIFF %d" % len(d)))
        for x in d[:6]:
            print("    ", x[:220])
        bad += bool(d)
shutil.rmtree(tmp, ignore_errors=True)
sys.exit(1 if bad else 0)
