# 하는 일: 로블록스 런처(DelayStrap) 창의 뒷일을 해요 — Sober 설정 파일, 실행 옵션, 바로 가기, 모드, 진단.
# 부르는 곳: /usr/bin/delay-strap(창이 뜨기 전에 ui_get·_deploy_dir·tier), qml 쪽의 app.call("dsback.함수이름"),
#   /usr/bin/delaystrap 와 launch(launch.c)가 `dsback.py first-run` 으로 한 번 실행.
#   최근 게임 기록(history*)은 watch.py(로그 감시)가 쓴 파일을 읽어요.
"""DelayStrap back end (org.delayos.delaystrap): Sober status, Sober's config.json, DelayStrap launch options.

Sober (Flathub org.vinegarhq.Sober, VinegarHQ) runs the Roblox Android client on Linux. It is proprietary
freeware: DelayOS never ships or repackages it, the user installs it from Flathub on demand (docs/ko/delaystrap.md).

Sober's own settings: ~/.var/app/org.vinegarhq.Sober/config/sober/config.json (keys documented at
https://vinegarhq.org/Sober/Configuration/). Rules for touching it:
  - every write keeps the keys we do not know, makes a backup first (config.json.delayos-bak, the first
    original is never overwritten: config.json.delayos-orig) and replaces the file atomically;
  - a file that is not valid JSON is never written to (the user gets told, nothing is lost);
  - the low-latency preset is applied once, on the first run, and only to keys that are missing or
    still at Sober's documented default (= the user has not chosen anything there).
Fast Flags: Sober passes them to Roblox, which ignores every flag that is not on Roblox's allowlist
(September 2025). The editor therefore offers the allowlisted flags; other names are kept but marked.

DelayOS launch options (read by /usr/bin/delaystrap on every start): ~/.config/delaystrap/launch.conf, key=value.
"""
# 주의(성능): 이걸 바꾸면 느려져요 — 이 파일은 창이 뜨기 전에 불러와요. 무거운 import(subprocess, re, urllib)는 함수 안에 두세요
import json
import os
import shutil
import sys
import threading
import time

try:                                     # UI texts in the session language (apps/common/i18n.py)
    if "/usr/share/delayos/apps/common" not in sys.path:
        sys.path.append("/usr/share/delayos/apps/common")
    from i18n import tr
except ImportError:
    def tr(text):
        return text

_LOCK = threading.Lock()     # QML calls run in a thread pool: one read-modify-write of config.json at a time
_OLOCK = threading.Lock()    # the same for launch.conf and ui.json

APP = "org.vinegarhq.Sober"
HOME = os.path.expanduser("~")
VAR = os.path.join(HOME, ".var/app", APP)
CFG = os.path.join(VAR, "config/sober/config.json")
LOGS = os.path.join(VAR, "data/sober/sober_logs")
CONF_DIR = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "delaystrap")
OPTS = os.path.join(CONF_DIR, "launch.conf")
STAMP = os.path.join(CONF_DIR, "preset.done")      # written once the first-run preset was applied
DATA = os.environ.get("XDG_DATA_HOME") or os.path.join(HOME, ".local/share")
DEPLOY = ("/var/lib/flatpak/app/" + APP, os.path.join(DATA, "flatpak/app", APP))

# Sober's documented keys and defaults (vinegarhq.org/Sober/Configuration, read 2026-11-30)
SOBER_DEFAULTS = {
    "allow_gamepad_permission": False, "close_on_leave": False, "discord_rpc_enabled": False,
    "discord_rpc_show_join_button": False, "enable_gamemode": True, "enable_hidpi": False,
    "enable_mobile_home_screen": False, "graphics_optimization_mode": "balanced",
    "server_location_indicator_enabled": False, "touch_mode": "off", "use_console_experience": False,
    "use_libsecret": False, "use_opengl": False,
}
BOOL_KEYS = [k for k, v in SOBER_DEFAULTS.items() if isinstance(v, bool)]
CHOICES = {"graphics_optimization_mode": ["performance", "balanced", "quality"], "touch_mode": ["off", "on", "fake-off"]}

# Roblox's FFlag allowlist (devforum.roblox.com/t/3966569, 2025-09-29) minus the three that do nothing in Sober
# (Alt+Enter full screen, DPI scale, Direct3D 11). name -> (type, min, max, Korean description)
FFLAGS = {
    "DFIntCSGLevelOfDetailSwitchingDistance": ("int", 0, 1000, tr("CSG 모델 LOD 전환 거리(스터드)")),
    "DFIntCSGLevelOfDetailSwitchingDistanceL12": ("int", 0, 1000, tr("CSG LOD 거리, 그래픽 1→2단계")),
    "DFIntCSGLevelOfDetailSwitchingDistanceL23": ("int", 0, 1000, tr("CSG LOD 거리, 그래픽 2→3단계")),
    "DFIntCSGLevelOfDetailSwitchingDistanceL34": ("int", 0, 1000, tr("CSG LOD 거리, 그래픽 3→4단계")),
    "DFFlagTextureQualityOverrideEnabled": ("bool", 0, 1, tr("텍스처 품질 강제 사용")),
    "DFIntTextureQualityOverride": ("int", 0, 3, tr("텍스처 품질 0~3 (위 항목이 켜져 있어야 함)")),
    "FIntDebugForceMSAASamples": ("int", 1, 4, tr("MSAA 샘플 수 1, 2, 4 (1 = 안티앨리어싱 끔)")),
    "FFlagDebugSkyGray": ("bool", 0, 1, tr("하늘을 회색으로(별 없음)")),
    "DFFlagDebugPauseVoxelizer": ("bool", 0, 1, tr("복셀 조명 끔")),
    "DFIntDebugFRMQualityLevelOverride": ("int", 0, 21, tr("그래픽 품질 단계 강제 0~21 (시야 거리 포함)")),
    "FIntFRMMaxGrassDistance": ("int", 0, 1000, tr("풀 최대 거리(스터드)")),
    "FIntFRMMinGrassDistance": ("int", 0, 1000, tr("풀 최소 거리(스터드)")),
    "FFlagDebugGraphicsPreferVulkan": ("bool", 0, 1, tr("Vulkan 우선")),
    "FFlagDebugGraphicsPreferOpenGL": ("bool", 0, 1, tr("OpenGL 우선")),
    "FIntGrassMovementReducedMotionFactor": ("int", 0, 100, tr("풀 흔들림 줄이기")),
}

# Presets: Sober keys + Fast Flags (None = remove the flag) + DelayOS launch options
PRESETS = {
    "latency": {"sober": {"use_opengl": False, "enable_gamemode": True, "graphics_optimization_mode": "performance"},
                "fflags": {"FIntDebugForceMSAASamples": 1, "FIntFRMMaxGrassDistance": 0, "FIntFRMMinGrassDistance": 0},
                "opts": {"vsync": "0"}},
    "balanced": {"sober": {"use_opengl": False, "enable_gamemode": True, "graphics_optimization_mode": "balanced"},
                 "fflags": {"FIntDebugForceMSAASamples": None, "FIntFRMMaxGrassDistance": None, "FIntFRMMinGrassDistance": None},
                 "opts": {"vsync": "0"}},
    # weak PCs (<= 4 GB RAM, 2 cores, old iGPU or llvmpipe): lowest Roblox quality, no grass, short LOD,
    # small textures; launch.conf mem = half the RAM so Roblox cannot push the desktop into swap
    "potato": {"sober": {"use_opengl": False, "enable_gamemode": True, "graphics_optimization_mode": "performance"},
               "fflags": {"FIntDebugForceMSAASamples": 1, "FIntFRMMaxGrassDistance": 0, "FIntFRMMinGrassDistance": 0,
                          "DFIntDebugFRMQualityLevelOverride": 1, "DFFlagTextureQualityOverrideEnabled": True,
                          "DFIntTextureQualityOverride": 0, "DFIntCSGLevelOfDetailSwitchingDistance": 0,
                          "DFFlagDebugPauseVoxelizer": True},
               "opts": {"vsync": "0"}},
    "quality": {"sober": {"use_opengl": False, "enable_gamemode": True, "graphics_optimization_mode": "quality"},
                "fflags": {"FIntDebugForceMSAASamples": 4, "FIntFRMMaxGrassDistance": None, "FIntFRMMinGrassDistance": None},
                "opts": {"vsync": "1"}},
}
# launch.conf keys (read by delaystrap on every start; values are [A-Za-z0-9,_-] only):
#   vsync gamescope   0|1        cpus  "" or a CPU list (taskset -c), mem "" or GB (systemd scope MemoryMax)
#   kill 0|1 (end a running Sober first)   nvframes 1|2|3|app (NVIDIA queued frames)   nvthreaded ""|0|1
#   close 0|1 (close the window after 플레이)   notify 0|1   preset latency|balanced|quality
#   history 0|1 (recent games, watch.py)   notify_join 0|1 (join / leave notifications)   history_names 0|1
#   (the game's name from Roblox's public web API)   mangohud 0|1 (MANGOHUD=1 in the sandbox, needs the Flatpak
#   MangoHud extension)   xwayland 0|1 (flatpak run --nosocket=wayland --socket=x11)
OPT_DEFAULTS = {"vsync": "0", "gamescope": "0", "close": "1", "preset": "latency", "cpus": "", "mem": "",
                "kill": "0", "nvframes": "1", "nvthreaded": "", "notify": "1",
                "history": "1", "notify_join": "0", "history_names": "1", "mangohud": "0", "xwayland": "0"}
SWITCH_OPTS = ("history", "notify_join", "history_names", "mangohud", "xwayland")      # 0|1 and nothing else
# what DelayStrap itself keeps (not settings): the Fast Flags it wrote, the recent games (watch.py)
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state"), "delayos/delaystrap")
MANIFEST = os.path.join(STATE_DIR, "flags-manifest.json")



def tier():
    """DelayOS hardware tier (docs/ko/hw-tier.md): /run/delay/hwtier holds potato|low|mid|high; missing = high."""
    try:
        with open("/run/delay/hwtier") as f:
            t = f.read().split()[0]
            if t in ("high", "mid", "low", "potato"):
                return t
    except (OSError, IndexError):
        pass
    return "high"


def hwenv():
    """/run/delay/hwtier.env (KEY=value: TIER RAM_MB CPUS CORES GPU_KIND VULKAN RENDER ...), {} when missing."""
    d = {}
    try:
        with open("/run/delay/hwtier.env") as f:
            for line in f:
                k, s, v = line.strip().partition("=")
                if s and k.isupper():
                    d[k] = v.strip().strip("\"'")
    except OSError:
        pass
    return d

# ---- Sober installed? -----------------------------------------------------------------------------
def _deploy_dir():
    for d in DEPLOY:
        if os.path.exists(os.path.join(d, "current/active")):
            return d
    return ""


def _version(d):
    """Sober's version from the AppStream file of the active deployment (no flatpak process)."""
    act = os.path.join(d, "current/active")
    for sub in ("files/share/metainfo", "files/share/appdata", "export/share/metainfo"):
        p = os.path.join(act, sub, APP + ".metainfo.xml")
        try:
            with open(p, encoding="utf-8") as f:
                txt = f.read()
            i = txt.find("<release ")
            if i >= 0:
                j = txt.find('version="', i)
                if j >= 0:
                    return txt[j + 9:txt.find('"', j + 9)]
        except OSError:
            continue
    return ""


def status():
    d = _deploy_dir()
    cfg, err = _read_cfg()
    opts = read_opts()
    return {"installed": bool(d), "system": d.startswith("/var/"), "version": _version(d) if d else "",
            "cfgExists": os.path.exists(CFG), "cfgError": err, "cfg": _cfg_view(cfg), "opts": opts,
            "fflags": _fflag_view(cfg), "known": [{"name": k, "type": v[0], "min": v[1], "max": v[2], "desc": v[3]}
                                                for k, v in FFLAGS.items()],
            "logs": os.path.isdir(LOGS), "cfgPath": CFG, "presetApplied": os.path.exists(STAMP),
            "hasBackup": os.path.exists(CFG + ".delayos-bak"), "mangohud": mangohud_info(d)}


# ---- config.json ----------------------------------------------------------------------------------
def _parse_cfg(text):
    """Sober writes JSON with whole-line // comments (a "STOP" header). Returns (header lines, dict).
    Only lines whose first non-blank characters are // are comments; nothing inside the JSON is touched."""
    head, body = [], []
    for line in text.splitlines():
        if line.lstrip().startswith("//"):
            if not body:
                head.append(line)
            continue
        body.append(line)
    return head, json.loads("\n".join(body))


def _read_cfg():
    """(dict, "") or ({}, reason). Missing file = {} without error."""
    try:
        with open(CFG, encoding="utf-8") as f:
            _head, data = _parse_cfg(f.read())
    except FileNotFoundError:
        return {}, ""
    except (OSError, ValueError) as e:
        return {}, tr("Sober 설정 파일을 읽을 수 없습니다(%s). 파일은 그대로 두었습니다.") % type(e).__name__
    if not isinstance(data, dict):
        return {}, tr("Sober 설정 파일 형식이 예상과 다릅니다. 파일은 그대로 두었습니다.")
    return data, ""



def _cfg_view(cfg):
    v = dict(SOBER_DEFAULTS)
    for k in SOBER_DEFAULTS:
        if k in cfg and type(cfg[k]) is type(SOBER_DEFAULTS[k]):
            v[k] = cfg[k]
    return v


def _fflag_view(cfg):
    ff = cfg.get("fflags")
    if not isinstance(ff, dict):
        return []
    man = _manifest(ff)
    return [{"name": k, "value": ff[k] if isinstance(ff[k], (bool, int, float, str)) else json.dumps(ff[k]),
             "known": k in FFLAGS, "managed": k in man} for k in sorted(ff)]


# ---- Fast Flag manifest: which flags in config.json are DelayStrap's --------------------------------------
# config.json's "fflags" may also hold flags the user typed into the file by hand. DelayStrap removes a flag by
# itself (a preset, "자동" on the FastFlag page, 모두 삭제) only when it wrote that flag; the names are kept here.
def _manifest(ff):
    """Names DelayStrap wrote. No manifest yet (a DelayStrap from before it existed): every flag that is in
    the file now counts as ours, because until then nothing else told them apart."""
    try:
        with open(MANIFEST, encoding="utf-8") as f:
            d = json.load(f)
        names = d.get("flags") if isinstance(d, dict) else None
        if isinstance(names, list):
            return {n for n in names if isinstance(n, str)}
    except (OSError, ValueError):
        pass
    return set(ff)


def _save_manifest(names):
    try:
        os.makedirs(STATE_DIR, exist_ok=True)
        tmp = MANIFEST + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({"flags": sorted(names)}, f, ensure_ascii=False)
        os.replace(tmp, MANIFEST)
    except OSError:
        pass                        # config.json was written; the next write stores the names again


def _modify_flags(fn):
    """One write of config.json that changes Fast Flags. fn(flags dict, manifest set, whole config) changes all
    three in place; the manifest is saved with the names that are still in the file."""
    box = {}

    def f(cfg):
        ff = cfg.get("fflags")
        if not isinstance(ff, dict):
            ff = cfg["fflags"] = {}
        man = _manifest(ff)
        fn(ff, man, cfg)
        box["man"] = man & set(ff)
    with _LOCK:
        r = _modify_locked(f)
        if r["ok"]:
            _save_manifest(box["man"])
    return r


def _flag_name_ok(n):
    return isinstance(n, str) and bool(n) and len(n) <= 120 and n.isascii() and n.replace("_", "").isalnum()


def _write_cfg(data):
    os.makedirs(os.path.dirname(CFG), exist_ok=True)
    head = []
    try:                                                  # keep Sober's own // header as it is
        with open(CFG, encoding="utf-8") as f:
            for line in f:
                if not line.lstrip().startswith("//"):
                    break
                head.append(line.rstrip("\n"))
    except OSError:
        pass
    # 순서가 중요해요: 원본·백업을 먼저 남기고, 임시 파일에 다 쓴 뒤 한 번에 바꿔치기(os.replace)해요
    if os.path.exists(CFG):
        orig = CFG + ".delayos-orig"
        if not os.path.exists(orig):                      # the user's very first file, kept forever
            shutil.copy2(CFG, orig)
        shutil.copy2(CFG, CFG + ".delayos-bak")           # the state before this write
    tmp = CFG + ".delayos-tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        if head:
            f.write("\n".join(head) + "\n")
        json.dump(data, f, indent=4, ensure_ascii=False, sort_keys=True)
        f.write("\n")
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, CFG)


def _modify(fn):
    with _LOCK:
        return _modify_locked(fn)


def _modify_locked(fn):
    cfg, err = _read_cfg()
    if err:
        return {"ok": False, "error": err}
    if not cfg:                     # no file yet: start from Sober's documented defaults (a complete config)
        cfg = dict(SOBER_DEFAULTS)
        cfg["fflags"] = {}
    fn(cfg)
    try:
        _write_cfg(cfg)
    except OSError as e:
        return {"ok": False, "error": tr("저장하지 못했습니다: %s") % e}
    return {"ok": True}


def set_key(key, value):
    if key not in SOBER_DEFAULTS:
        return {"ok": False, "error": "unknown key"}
    want = type(SOBER_DEFAULTS[key])
    if want is bool:
        value = bool(value)
    elif key in CHOICES and value not in CHOICES[key]:
        return {"ok": False, "error": "bad value"}

    def f(cfg):
        cfg[key] = value
    return _modify(f)


def _coerce_flag(name, value):
    spec = FFLAGS.get(name)
    if spec is None:                # not on the allowlist: keep what the user typed (Roblox ignores it)
        if isinstance(value, str):
            s = value.strip()
            if s.lower() in ("true", "false"):
                return s.lower() == "true"
            try:
                return int(s)
            except ValueError:
                return s
        return value
    if spec[0] == "bool":
        return value if isinstance(value, bool) else str(value).strip().lower() in ("1", "true", "on")
    n = int(float(value))
    return max(spec[1], min(spec[2], n))


def set_fflag(name, value):
    name = str(name).strip()
    if not _flag_name_ok(name):
        return {"ok": False, "error": tr("이름이 올바르지 않습니다")}
    try:
        v = _coerce_flag(name, value)
    except (TypeError, ValueError, OverflowError):
        return {"ok": False, "error": tr("값이 올바르지 않습니다")}

    def f(ff, man, _cfg):
        ff[name] = v
        man.add(name)               # also a flag the user had typed in by hand: changed here, it is ours from now on
    r = _modify_flags(f)
    r["known"] = name in FFLAGS
    return r


def set_fflags(changes):
    """Several flags in one write: {name: value or None (= remove)}. A flag the user put into config.json
    by hand is not removed; the reply lists those names in "kept"."""
    vals = {}
    for n, v in (changes or {}).items():
        if v is not None:               # same name rule as set_fflag for new values (removing any name is fine)
            if not _flag_name_ok(n):
                return {"ok": False, "error": tr("이름이 올바르지 않습니다")}
            try:
                vals[n] = _coerce_flag(n, v)
            except (TypeError, ValueError, OverflowError):
                return {"ok": False, "error": n}
    kept = []

    def f(ff, man, _cfg):
        for n, v in (changes or {}).items():
            if v is None:
                if n in ff and n not in man:
                    kept.append(n)
                else:
                    ff.pop(n, None)
            else:
                ff[n] = vals[n]
                man.add(n)
    r = _modify_flags(f)
    r["kept"] = kept if r["ok"] else []
    return r


def del_fflag(name, force=False):
    """Remove one flag. A flag DelayStrap did not write is only removed with force (the page asks first)."""
    if not force:                   # looked at before anything is written: a refused delete must not make a backup
        cfg, err = _read_cfg()
        ff = cfg.get("fflags")
        if not err and isinstance(ff, dict) and name in ff and name not in _manifest(ff):
            return {"ok": False, "manual": True, "error": tr("config.json에 직접 넣은 플래그입니다")}

    def f(ff, _man, _cfg):
        ff.pop(name, None)
    return _modify_flags(f)


def export_fflags(path):
    """Every flag of config.json as one JSON object {name: value} (the form other Roblox launchers read)."""
    cfg, err = _read_cfg()
    if err:
        return {"ok": False, "error": err}
    ff = cfg.get("fflags")
    ff = ff if isinstance(ff, dict) else {}
    try:
        with open(str(path), "w", encoding="utf-8") as f:
            json.dump(ff, f, ensure_ascii=False, indent=4, sort_keys=True)
            f.write("\n")
    except OSError as e:
        return {"ok": False, "error": str(e)}
    return {"ok": True, "count": len(ff)}


def import_fflags(path):
    """Flags from a JSON file: {name: value} or {"fflags": {name: value}}. Each one is checked like a flag typed
    into the editor (name rule, allowlisted flags clamped to their range); what does not pass is left out and
    counted. Flags that are already set and not in the file stay."""
    try:
        if os.path.getsize(str(path)) > 1 << 20:
            return {"ok": False, "error": tr("파일이 너무 큽니다")}
        with open(str(path), encoding="utf-8-sig") as f:
            doc = json.load(f)
    except (OSError, ValueError) as e:
        return {"ok": False, "error": tr("FastFlag JSON 파일을 읽을 수 없습니다(%s)") % type(e).__name__}
    if isinstance(doc, dict) and isinstance(doc.get("fflags"), dict):
        doc = doc["fflags"]
    if not isinstance(doc, dict):
        return {"ok": False, "error": tr("FastFlag JSON 파일이 아닙니다")}
    vals, skipped = {}, 0
    for n, v in doc.items():
        if len(vals) >= 500:
            skipped += 1
            continue
        if isinstance(n, str):
            n = n.strip()
        ok = _flag_name_ok(n) and isinstance(v, (bool, int, float, str)) and not (isinstance(v, str) and len(v) > 200)
        if ok and isinstance(v, float) and (v != v or abs(v) == float("inf")):      # NaN, Infinity: not JSON
            ok = False
        if ok:
            try:
                vals[n] = _coerce_flag(n, v)
            except (TypeError, ValueError, OverflowError):
                ok = False
        if not ok:
            skipped += 1
    if not vals:
        return {"ok": False, "error": tr("가져올 수 있는 플래그가 없습니다")}

    def f(ff, man, _cfg):
        ff.update(vals)
        man.update(vals)
    r = _modify_flags(f)
    if r["ok"]:
        r.update({"count": len(vals), "skipped": skipped, "ignored": len([n for n in vals if n not in FFLAGS])})
    return r


def apply_preset(name, only_unset=False):
    """Apply a preset. only_unset: the first-run rule (keys missing or at Sober's default, flags missing)."""
    p = PRESETS.get(name)
    if not p:
        return {"ok": False, "error": "unknown preset"}

    def f(ff, man, cfg):
        for k, v in p["sober"].items():
            if not only_unset or cfg.get(k, SOBER_DEFAULTS[k]) == SOBER_DEFAULTS[k]:
                cfg[k] = v
        hw = hwenv()                # no Vulkan or software rendering: Sober's OpenGL renderer
        if hw.get("VULKAN") == "0" or hw.get("RENDER") == "software":
            if not only_unset or cfg.get("use_opengl", False) is False:
                cfg["use_opengl"] = True
        for k, v in p["fflags"].items():
            if only_unset and k in ff:
                continue
            if v is None:
                if k in man:        # a flag the user typed into config.json by hand stays
                    ff.pop(k, None)
            else:
                ff[k] = v
                man.add(k)
        if not only_unset:          # switching away from 포테이토: its extra flags go too
            for k in PRESETS["potato"]["fflags"]:
                if k not in p["fflags"] and k in man:
                    ff.pop(k, None)
    r = _modify_flags(f)
    if r["ok"]:
        o = read_opts()
        for k, v in p["opts"].items():
            if not only_unset or not os.path.exists(OPTS):
                o[k] = v
        if name == "potato" and not o.get("mem"):        # half the RAM (hwtier.env RAM_MB), at least 2 GB
            o["mem"] = _potato_mem()
        elif name != "potato" and not only_unset and o.get("preset") == "potato" and o.get("mem") == _potato_mem():
            o["mem"] = ""           # leaving 포테이토: its memory cap goes with it (a value the user typed stays)
        o["preset"] = name
        write_opts(o)
    return r


def _potato_mem():
    """launch.conf mem of the 포테이토 preset: half the RAM in GB (hwtier.env RAM_MB), at least 2."""
    mb = hwenv().get("RAM_MB", "")
    mb = int(mb) if mb.isdigit() else os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") // 2 ** 20
    return str(max(2, mb // 2048))


def first_run():
    """Once per user (delaystrap calls this when the stamp is missing): low-latency preset on unset keys."""
    if os.path.exists(STAMP):
        return {"ok": True, "skipped": True}
    if not os.path.exists(CFG):     # Sober has not written its own file yet: wait for it (next start)
        return {"ok": True, "later": True}
    cfg, err = _read_cfg()
    if not os.path.exists(MANIFEST):    # DelayStrap never wrote a flag here: what Sober's file holds now is the user's own
        _save_manifest(set())
    # low-latency preset; on weak PCs (tier low or potato) the 포테이토 preset
    r = {"ok": False, "error": err} if err else apply_preset("potato" if tier() in ("low", "potato") else "latency", only_unset=True)
    # 주의(성능): 이걸 바꾸면 느려져요 — 이 도장(preset.done)이 없으면 Roblox 를 켤 때마다 파이썬이 한 번 더 떠요
    os.makedirs(CONF_DIR, exist_ok=True)
    with open(STAMP, "w") as f:                 # also on error: never touch a broken file again by ourselves
        f.write("%d %s\n" % (time.time(), "ok" if r.get("ok") else "skipped"))
    return r


def reset_config():
    """Sober's own defaults: the current file goes to config.json.delayos-bak, Sober writes a fresh one."""
    try:
        if os.path.exists(CFG):
            shutil.copy2(CFG, CFG + ".delayos-bak")
            if not os.path.exists(CFG + ".delayos-orig"):
                shutil.copy2(CFG, CFG + ".delayos-orig")
            os.remove(CFG)
        _save_manifest(set())       # no flags left; whatever is typed into Sober's new file later is the user's
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


def restore_backup():
    b = CFG + ".delayos-bak"
    if not os.path.exists(b):
        return {"ok": False, "error": tr("백업이 없습니다")}
    try:
        with open(b, encoding="utf-8") as f:
            _head, old = _parse_cfg(f.read())   # Sober's file starts with // comment lines: plain json.load refused every backup
        tmp = CFG + ".delayos-tmp"
        shutil.copy2(b, tmp)
        os.replace(tmp, CFG)
        # the backup is the file as it was before a DelayStrap write: a flag deleted in DelayStrap and brought back
        # here must stay removable, so the flags of the restored file count as DelayStrap's
        ff = old.get("fflags") if isinstance(old, dict) else None
        if isinstance(ff, dict):
            _save_manifest(set(ff))
        return {"ok": True}
    except (OSError, ValueError) as e:
        return {"ok": False, "error": str(e)}


# ---- DelayOS launch options -----------------------------------------------------------------------
def read_opts():
    o = dict(OPT_DEFAULTS)
    try:
        with open(OPTS, encoding="utf-8") as f:
            for line in f:
                k, s, v = line.strip().partition("=")
                if s and k in OPT_DEFAULTS:
                    o[k] = v
    except OSError:
        pass
    return o


def write_opts(o):
    os.makedirs(CONF_DIR, exist_ok=True)
    tmp = OPTS + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        # 주의(성능): launch.c 는 이 파일의 처음 2047바이트만 읽어요. 머리말을 길게 늘이지 마세요
        f.write("# DelayOS 로블록스 실행 옵션 (delaystrap). vsync=0|1 gamescope=0|1 close=0|1 preset=latency|balanced|quality\n")
        for k in OPT_DEFAULTS:
            v = str(o.get(k, OPT_DEFAULTS[k]))
            f.write("%s=%s\n" % (k, "".join(c for c in v if c.isascii() and (c.isalnum() or c in "-_,"))))
    os.replace(tmp, OPTS)
    return {"ok": True}


def _opt_ok(key, value):
    """mem: whole GB, at least 1 (0 was written as it was: a 0 GB cap); cpus: "0-7,9" naming cores this PC has.
    The page checks the same with a message; this keeps a wrong value out of launch.conf from any caller."""
    v = str(value)
    if key in SWITCH_OPTS:      # switches: 0 or 1; MangoHud only where the sandbox can load it
        return v == "0" or (v == "1" and (key != "mangohud" or mangohud_info()["available"]))
    if v == "":
        return True
    if not v.isascii():         # ("²".isdigit() is True, int("²") fails)
        return False
    if key == "mem":
        return v.isdigit() and int(v) >= 1
    if key == "cpus":
        n = os.cpu_count() or 1
        for part in v.split(","):
            a, _, b = part.partition("-")
            if not a.isdigit() or (b and not b.isdigit()):
                return False
            if int(b or a) < int(a) or int(b or a) >= n:
                return False
    return True


def set_opt(key, value):
    if key not in OPT_DEFAULTS or not _opt_ok(key, value):
        return {"ok": False}
    with _OLOCK:
        o = read_opts()
        o[key] = str(value)
        return write_opts(o)


# ---- launcher UI preferences (wizard done, appearance) --------------------------------------------
UI = os.path.join(CONF_DIR, "ui.json")
UI_DEFAULTS = {"setupDone": False, "snow": False, "glow": False, "smooth": False, "bg": "", "bgOpacity": 1.0,
               "bgDim": 0.0, "bgEverywhere": False, "theme": "system", "zoom": 100}


def ui_get():
    u = dict(UI_DEFAULTS)
    try:
        with open(UI, encoding="utf-8") as f:
            d = json.load(f)
        if isinstance(d, dict):
            u.update({k: d[k] for k in UI_DEFAULTS if k in d and type(d[k]) in (type(UI_DEFAULTS[k]), int, float)})
    except (OSError, ValueError):
        pass
    return u


def ui_set(key, value):
    if key not in UI_DEFAULTS:
        return {"ok": False}
    with _OLOCK:
        return _ui_set(key, value)


def _ui_set(key, value):
    u = ui_get()
    u[key] = value
    os.makedirs(CONF_DIR, exist_ok=True)
    tmp = UI + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(u, f, ensure_ascii=False)
    os.replace(tmp, UI)
    return {"ok": True}


# ---- shortcuts (desktop, start menu, extra launchers) --------------------------------------------
APPS_DIR = os.path.join(DATA, "applications")
SYS_DESKTOP = "/usr/share/applications/org.delayos.delaystrap.desktop"
SHORTCUTS = {   # id -> (default name, default icon, Exec)
    "main": (tr("로블록스"), "delayos-delaystrap", "/usr/bin/delaystrap"),
    "play": (tr("Roblox 실행"), "delayos-delaystrap", "/usr/share/delayos/apps/delaystrap/launch --play"),
    "settings": (tr("로블록스 설정"), "delayos-settings", "/usr/bin/delaystrap --settings"),
}


def _desktop_dir():
    try:                                    # xdg-user-dirs (Korean systems: ~/바탕화면)
        with open(os.path.join(HOME, ".config/user-dirs.dirs"), encoding="utf-8") as f:
            for line in f:
                if line.startswith("XDG_DESKTOP_DIR="):
                    return os.path.expandvars(line.split("=", 1)[1].strip().strip('"').replace("$HOME", HOME))
    except OSError:
        pass
    return os.path.join(HOME, "Desktop")


def _entry(sid, name, icon):
    exe = SHORTCUTS[sid][2]
    return ("[Desktop Entry]\nType=Application\nName=%s\nIcon=%s\nExec=%s\nCategories=Game;\n"
            "X-DelayOS-Roblox=%s\n" % (name.replace("\n", " "), icon.replace("\n", ""), exe, sid))


def _read_entry(path):
    d = {}
    try:
        with open(path, encoding="utf-8") as f:
            for line in f:
                k, s, v = line.rstrip("\n").partition("=")
                if s and k not in d:
                    d[k] = v
    except OSError:
        return None
    return d


def shortcuts():
    dd = _desktop_dir()
    res = {"desktopDir": dd}
    for sid, (name, icon, _exe) in SHORTCUTS.items():
        e = _read_entry(os.path.join(dd, "delaystrap-%s.desktop" % sid))
        res[sid] = {"desktop": e is not None, "name": (e or {}).get("Name", name), "icon": (e or {}).get("Icon", icon)}
    loc = _read_entry(os.path.join(APPS_DIR, "org.delayos.delaystrap.desktop"))
    res["startMenu"] = not (loc and loc.get("NoDisplay", "").lower() == "true")
    return res


def set_desktop(sid, on, name="", icon=""):
    if sid not in SHORTCUTS:
        return {"ok": False}
    dd = _desktop_dir()
    p = os.path.join(dd, "delaystrap-%s.desktop" % sid)
    try:
        if not on:
            if os.path.exists(p):
                os.remove(p)
            return {"ok": True}
        os.makedirs(dd, exist_ok=True)
        with open(p, "w", encoding="utf-8") as f:
            f.write(_entry(sid, name.strip() or SHORTCUTS[sid][0], icon.strip() or SHORTCUTS[sid][1]))
        os.chmod(p, 0o755)                  # Plasma asks before it starts a desktop file that is not executable
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


def set_start_menu(on):
    """Off = a user copy of the system entry with NoDisplay=true (the roblox:// handler keeps working)."""
    p = os.path.join(APPS_DIR, "org.delayos.delaystrap.desktop")
    try:
        if on:
            if os.path.exists(p):
                os.remove(p)
        else:
            with open(SYS_DESKTOP, encoding="utf-8") as f:
                txt = f.read()
            os.makedirs(APPS_DIR, exist_ok=True)
            txt = txt.replace("[Desktop Entry]\n", "[Desktop Entry]\nNoDisplay=true\n", 1)
            with open(p, "w", encoding="utf-8") as f:
                f.write(txt)
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


# ---- mods (Sober's asset_overlay: files there are used over the Roblox APK's own assets) -----------
OVERLAY = os.path.join(VAR, "data/sober/asset_overlay")
CURSOR_DIR = "content/textures/Cursors/KeyboardMouse"     # documented in Sober's Tips and Tricks
CURSORS = ("ArrowCursor.png", "ArrowFarCursor.png")
DEATH = "content/sounds/ouch.ogg"                         # Roblox's death sound path (not in Sober's docs)
MODS_STATE = os.path.join(CONF_DIR, "mods.json")
# DelayOS's own cursor artwork (original, docs/ko/icon-style.md colours). 64x64, hot spot top-left like Roblox's.
CURSOR_SVG = {
    "delayos": ('<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" viewBox="0 0 64 64">'
                '<path d="M17 12v34l9-8.5 6.5 14 6-2.8-6.4-13.6H44Z" fill="#0A1030" opacity=".35" transform="translate(1.5 2)"/>'
                '<path d="M17 12v34l9-8.5 6.5 14 6-2.8-6.4-13.6H44Z" fill="#fff" stroke="#141A2E" stroke-width="2.6" '
                'stroke-linejoin="round"/><path d="M21 21v15l5.5-5H34Z" fill="#4D6BFE"/></svg>'),
    "dot": ('<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" viewBox="0 0 64 64">'
            '<circle cx="32" cy="32" r="7" fill="#fff" stroke="#141A2E" stroke-width="2.4"/>'
            '<circle cx="32" cy="32" r="2.6" fill="#4D6BFE"/></svg>'),
}


def _mods_state():
    try:
        with open(MODS_STATE, encoding="utf-8") as f:
            d = json.load(f)
            return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def _save_mods_state(d):
    os.makedirs(CONF_DIR, exist_ok=True)
    with open(MODS_STATE, "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False)


def mods():
    st = _mods_state()
    return {"cursor": st.get("cursor", "default"), "cursorFile": st.get("cursorFile", ""),
            "death": st.get("death", ""), "overlay": OVERLAY, "overlayFiles": _overlay_count()}


def _overlay_count():
    n = 0
    for _r, _d, fs in os.walk(OVERLAY):
        n += len(fs)
    return n


def _render_svg(svg, out):
    from PySide6.QtCore import QByteArray
    from PySide6.QtGui import QImage, QPainter, QColor
    from PySide6.QtSvg import QSvgRenderer
    r = QSvgRenderer(QByteArray(svg.encode()))
    img = QImage(64, 64, QImage.Format_ARGB32_Premultiplied)
    img.fill(QColor(0, 0, 0, 0))
    p = QPainter(img)
    r.render(p)
    p.end()
    if not img.save(out, "PNG"):
        raise OSError("cannot write " + out)


def set_cursor(style, path=""):
    """style: default (Roblox's own) | delayos | dot | file (the user's own PNG)."""
    d = os.path.join(OVERLAY, CURSOR_DIR)
    try:
        for n in CURSORS:
            if os.path.exists(os.path.join(d, n)):
                os.remove(os.path.join(d, n))
        if style in CURSOR_SVG:
            os.makedirs(d, exist_ok=True)
            for n in CURSORS:
                _render_svg(CURSOR_SVG[style], os.path.join(d, n))
        elif style == "file":
            if not path.lower().endswith(".png") or not os.path.isfile(path):
                return {"ok": False, "error": tr("PNG 파일을 고르세요")}
            os.makedirs(d, exist_ok=True)
            for n in CURSORS:
                shutil.copyfile(path, os.path.join(d, n))
        elif style != "default":
            return {"ok": False}
    except (OSError, ImportError) as e:
        return {"ok": False, "error": str(e)}
    st = _mods_state()
    st["cursor"], st["cursorFile"] = style, path if style == "file" else ""
    _save_mods_state(st)
    return {"ok": True}


def set_death_sound(path):
    """The user's own .ogg as the death sound ("" = Roblox's own). DelayOS ships no Roblox sounds."""
    dst = os.path.join(OVERLAY, DEATH)
    try:
        if not path:
            if os.path.exists(dst):
                os.remove(dst)
        else:
            if not path.lower().endswith(".ogg") or not os.path.isfile(path):
                return {"ok": False, "error": tr(".ogg 파일을 고르세요")}
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(path, dst)
    except OSError as e:
        return {"ok": False, "error": str(e)}
    st = _mods_state()
    st["death"] = path
    _save_mods_state(st)
    return {"ok": True}


def clear_mods():
    try:
        if os.path.isdir(OVERLAY):
            shutil.rmtree(OVERLAY)
        _save_mods_state({})
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


# ---- game shortcuts (roblox:// deep links of the Roblox app, which Sober runs) ----------------------
GAMES = os.path.join(CONF_DIR, "games.json")


def _digits(s):
    s = str(s or "").strip()
    return s if s.isdigit() and len(s) < 20 else ""


def game_uri(place, kind="game", code="", instance=""):
    """Deep link for one game. kind: game | private (share code or link) | instance (server id)."""
    place = _digits(place)
    if kind == "private":
        c = str(code or "").strip()
        if "code=" in c:                                    # a full https://www.roblox.com/share?code=...&type=Server link
            c = c.split("code=", 1)[1].split("&", 1)[0]
        c = "".join(ch for ch in c if ch.isalnum())
        return "roblox://navigation/share_links?code=%s&type=Server" % c if c else ""
    if not place:
        return ""
    inst = "".join(ch for ch in str(instance or "") if ch.isalnum() or ch == "-")
    if kind == "instance" and inst:
        return "roblox://experiences/start?placeId=%s&gameInstanceId=%s" % (place, inst)
    return "roblox://experiences/start?placeId=%s" % place


def games():
    try:
        with open(GAMES, encoding="utf-8") as f:
            d = json.load(f)
            return d if isinstance(d, list) else []
    except (OSError, ValueError):
        return []


def _save_games(lst):
    os.makedirs(CONF_DIR, exist_ok=True)
    tmp = GAMES + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(lst[:100], f, ensure_ascii=False)
    os.replace(tmp, GAMES)


def add_game(name, place, kind="game", code="", instance=""):
    uri = game_uri(place, kind, code, instance)
    if not uri:
        return {"ok": False, "error": tr("Place ID 또는 비공개 서버 코드를 확인하세요")}
    lst = [g for g in games() if g.get("uri") != uri]
    name = (str(name).strip() or _default_name(place, uri))[:80]
    lst.insert(0, {"name": name, "place": _digits(place), "kind": kind, "uri": uri, "added": int(time.time())})
    _save_games(lst)
    return {"ok": True, "uri": uri, "name": name}


def _default_name(place, uri):
    """Name of a game added without one. A private server has no Place ID here, and the default read
    "게임 비공개 서버"; the game's own name would need the Roblox web API (DelayStrap uses no network)."""
    if "share_links" in uri:
        code = uri.split("code=", 1)[1].split("&", 1)[0] if "code=" in uri else ""
        return tr("비공개 서버") + (" " + code[:6] if code else "")      # two private servers stay apart in 내 게임
    if "gameInstanceId=" in uri:
        return tr("게임 %s (서버 지정)") % _digits(place)
    return tr("게임 %s") % _digits(place)


def del_game(uri):
    _save_games([g for g in games() if g.get("uri") != uri])
    return {"ok": True}


def game_desktop(uri, name):
    """A desktop shortcut that starts this game through delaystrap."""
    if not uri.startswith("roblox://"):
        return {"ok": False}
    dd = _desktop_dir()
    safe = "".join(c for c in uri if c.isalnum())[-24:]
    p = os.path.join(dd, "delaystrap-game-%s.desktop" % safe)
    try:
        os.makedirs(dd, exist_ok=True)
        with open(p, "w", encoding="utf-8") as f:
            f.write("[Desktop Entry]\nType=Application\nName=%s\nIcon=delayos-delaystrap\nExec=/usr/share/delayos/apps/delaystrap/launch --play \"%s\"\n"
                    "Categories=Game;\n" % (name.replace("\n", " ")[:80], "".join(c for c in uri if c.isalnum() or c in ":/?&=._-")))
        os.chmod(p, 0o755)
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


# ---- custom integrations: programs started together with Roblox (one shell command per line) ---------
WITH = os.path.join(CONF_DIR, "with.list")


def integrations():
    try:
        with open(WITH, encoding="utf-8") as f:
            return [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    except OSError:
        return []


def set_integrations(lines):
    lines = [str(l).replace("\n", " ").strip() for l in (lines or []) if str(l).strip()]
    try:
        if not lines:
            if os.path.exists(WITH):
                os.remove(WITH)
        else:
            os.makedirs(CONF_DIR, exist_ok=True)
            with open(WITH, "w", encoding="utf-8") as f:
                f.write("\n".join(lines[:20]) + "\n")
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


# ---- 관리자 / cleanup ------------------------------------------------------------------------------
def _du(path):
    n = 0
    for r, _d, fs in os.walk(path):
        for f in fs:
            try:
                n += os.lstat(os.path.join(r, f)).st_size
            except OSError:
                pass
    return n


def storage():
    """Sizes of Sober's folders (data holds the downloaded Roblox app and the login)."""
    return {"cache": _du(os.path.join(VAR, "cache")), "logs": _du(LOGS), "data": _du(os.path.join(VAR, "data")),
            "config": _du(os.path.join(VAR, "config")), "var": VAR, "overlay": _du(OVERLAY)}


def cleanup(what, days=0):
    """what: cache (Sober's cache folder) | logs (Sober logs older than `days` days)."""
    removed = 0
    now = time.time()
    root = os.path.join(VAR, "cache") if what == "cache" else LOGS if what == "logs" else ""
    if not root or not os.path.isdir(root):
        return {"ok": True, "removed": 0}
    for r, _d, fs in os.walk(root):
        for f in fs:
            p = os.path.join(r, f)
            try:
                st = os.lstat(p)
                if what == "logs" and now - st.st_mtime < max(0, int(days)) * 86400:
                    continue
                os.remove(p)
                removed += st.st_size
            except OSError:
                pass
    return {"ok": True, "removed": removed}


# ---- launcher settings profiles (export / import everything the launcher manages) -------------------
def export_profile(path):
    cfg, err = _read_cfg()
    doc = {"delaystrap-profile": 1, "opts": read_opts(), "ui": ui_get(), "games": games(),
           "integrations": integrations(), "sober": cfg if not err else None}
    try:
        with open(path, "w", encoding="utf-8") as f:
            json.dump(doc, f, ensure_ascii=False, indent=1)
        return {"ok": True}
    except OSError as e:
        return {"ok": False, "error": str(e)}


def import_profile(path):
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
        if not isinstance(doc, dict) or doc.get("delaystrap-profile") != 1:
            return {"ok": False, "error": tr("DelayOS 로블록스 설정 파일이 아닙니다")}
    except (OSError, ValueError) as e:
        return {"ok": False, "error": str(e)}
    # The Sober part first: it is the one that can fail (the config on disk is not valid JSON), and the
    # rest was already written then.
    if isinstance(doc.get("sober"), dict):
        def f(cfg):
            cfg.clear()
            cfg.update(doc["sober"])
        r = _modify(f)
        if not r["ok"]:
            return r
        ff = doc["sober"].get("fflags")     # a profile the user chose to import: its flags are DelayStrap's
        _save_manifest(set(ff) if isinstance(ff, dict) else set())
    if isinstance(doc.get("opts"), dict):
        o = read_opts()
        # 12-10: checked like set_opt: a profile from another PC (cpus=8-15 on a 4-core PC) made taskset fail and Play did nothing
        o.update({k: str(v) for k, v in doc["opts"].items() if k in OPT_DEFAULTS and _opt_ok(k, str(v))})
        write_opts(o)
    if isinstance(doc.get("ui"), dict):
        for k, v in doc["ui"].items():
            if k in UI_DEFAULTS and k != "setupDone":
                ui_set(k, v)
    if isinstance(doc.get("games"), list):
        _save_games([g for g in doc["games"] if isinstance(g, dict) and str(g.get("uri", "")).startswith("roblox://")])
    # "함께 실행" lines are shell commands that run at every start of Roblox. A settings file from somebody
    # else must not install them unseen: they are not imported; the page says how many were left out.
    skipped = len([l for l in doc["integrations"] if str(l).strip()]) if isinstance(doc.get("integrations"), list) else 0
    return {"ok": True, "skippedCommands": skipped}


def news():
    """Launcher release notes shipped with DelayOS (news.json next to this file)."""
    try:
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "news.json"), encoding="utf-8") as f:
            notes = json.load(f)
    except (OSError, ValueError):
        return []
    for n in notes if isinstance(notes, list) else []:          # shown texts in the UI language (en.json entries)
        if isinstance(n, dict):
            if isinstance(n.get("title"), str):
                n["title"] = tr(n["title"])
            if isinstance(n.get("items"), list):
                n["items"] = [tr(x) if isinstance(x, str) else x for x in n["items"]]
    return notes


def gpu():
    return {"nvidia": os.path.exists("/proc/driver/nvidia/version"), "cpus": os.cpu_count() or 1,
            "memGB": round(os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 2 ** 30)}


# ---- roblox:// and roblox-player: links -------------------------------------------------------------
SCHEMES = ("x-scheme-handler/roblox", "x-scheme-handler/roblox-player")


def handler_status():
    import subprocess
    # xdg-mime is a shell script that starts several programs of its own each time: both schemes
    # are asked at the same time instead of one after the other
    # 주의(성능): 이걸 바꾸면 느려져요 — xdg-mime 두 개를 동시에 띄워요. 하나씩 기다리면 시간이 두 배
    procs, res = {}, {}
    for s in SCHEMES:
        try:
            procs[s] = subprocess.Popen(["xdg-mime", "query", "default", s], stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, text=True)
        except OSError:
            res[s] = ""
    for s, p in procs.items():
        try:
            res[s] = p.communicate(timeout=10)[0].strip()
        except subprocess.SubprocessError:
            p.kill()
            p.communicate()
            res[s] = ""
    return {"ours": all(v == "org.delayos.delaystrap.desktop" for v in res.values()), "handlers": res}


def set_handler():
    """Our launcher for both schemes in ~/.config/mimeapps.list (a user's own choice there wins over
    /etc/xdg/mimeapps.list; Sober's own desktop file registers the same schemes)."""
    import subprocess
    try:
        for s in SCHEMES:
            subprocess.run(["xdg-mime", "default", "org.delayos.delaystrap.desktop", s], timeout=10, check=True)
        return {"ok": True}
    except (OSError, subprocess.SubprocessError) as e:
        return {"ok": False, "error": str(e)}


def logs_dir():
    return LOGS if os.path.isdir(LOGS) else (VAR if os.path.isdir(VAR) else HOME)


# ---- Roblox's own settings file (GlobalBasicSettings_13.xml) ------------------------------------------
# Sober keeps the Roblox client's settings here (frame rate cap, graphics level, volume, mouse ...). The file
# only exists after Roblox ran once, and Sober hangs when it is missing, so it is never created here.
# The XML is edited as text (one value replaced in place): every other byte stays as Roblox wrote it, and
# a copy of the first original (.delayos-orig) and of the state before each write (.delayos-bak) is kept.
# Roblox must not be running: it writes the file back when it exits and would undo the change.
GBS = os.path.join(VAR, "data/sober/appData/GlobalBasicSettings_13.xml")
_GLOCK = threading.Lock()
# friendly name, type, min, max, Korean text (the editor also lists every other simple property in the file)
GBS_KNOWN = {
    "FramerateCap": ("int", -1, 100000, tr("최대 프레임 속도 (0 또는 -1 = 제한 없음)")),
    "GraphicsQualityLevel": ("int", 1, 21, tr("그래픽 품질 단계 1~21")),
    "MasterVolume": ("float", 0, 1, tr("전체 소리 크기 0~1")),
    "MouseSensitivity": ("float", 0.01, 10, tr("마우스 감도")),
}
_GBS_PROP = None


# 주의(성능): 이걸 바꾸면 느려져요 — re 는 처음 쓸 때만 불러오고, 한 번 만든 패턴은 계속 다시 써요
def _gbs_prop():
    global _GBS_PROP
    if _GBS_PROP is None:
        import re
        # <int name="FramerateCap">144</int>   (simple one-line properties only; Vector2 and the like are left alone)
        _GBS_PROP = re.compile(r'<(int|int64|bool|float|double|string|token)\s+name="([A-Za-z0-9_]+)">([^<]*)</\1>')
    return _GBS_PROP


def _gbs_text():
    with open(GBS, encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read()


def gbs_status():
    """{exists, path, running, items: [{name, type, value, known, hint}]} for the editor page."""
    res = {"path": GBS, "exists": os.path.exists(GBS), "running": _sober_running(), "items": []}
    if not res["exists"]:
        return res
    try:
        text = _gbs_text()
    except OSError as e:
        res["error"] = str(e)
        return res
    import html
    for m in _gbs_prop().finditer(text):
        typ, name, val = m.group(1), m.group(2), html.unescape(m.group(3))
        k = GBS_KNOWN.get(name)
        res["items"].append({"name": name, "type": typ, "value": val, "known": k is not None, "hint": k[3] if k else ""})
    return res


def _sober_running():
    import subprocess
    try:
        # exact process names (pgrep -f would also match any shell whose command line merely mentions Sober)
        return subprocess.run(["pgrep", "-x", "sober"], capture_output=True, timeout=5).returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def _gbs_fmt(typ, value):
    value = str(value).strip()
    if typ in ("int", "int64"):
        return str(int(float(value)))
    if typ in ("float", "double"):
        if float(value) != float(value) or abs(float(value)) == float("inf"):
            raise ValueError("finite")
        return repr(round(float(value), 6))
    if typ == "bool":
        if value.lower() in ("1", "true", "on", "yes"):
            return "true"
        if value.lower() in ("0", "false", "off", "no"):
            return "false"
        raise ValueError("bool")
    if typ == "token":
        return str(int(value))
    import html
    return html.escape(value, quote=False)


def gbs_set(name, value):
    """Replace one property's value in place. Returns {ok, error?}."""
    import re
    if not re.fullmatch(r"[A-Za-z0-9_]+", str(name)):
        return {"ok": False, "error": tr("이름이 올바르지 않습니다")}
    with _GLOCK:
        if not os.path.exists(GBS):
            return {"ok": False, "error": tr("Roblox 설정 파일이 아직 없습니다. 게임을 한 번 실행한 뒤 닫고 다시 여세요.")}
        if _sober_running():
            return {"ok": False, "error": tr("Roblox가 실행 중입니다. 게임을 끝낸 뒤 바꾸세요(실행 중에 바꾸면 Roblox가 종료할 때 덮어씁니다).")}
        try:
            text = _gbs_text()
        except OSError as e:
            return {"ok": False, "error": str(e)}
        hit = None
        for m in _gbs_prop().finditer(text):
            if m.group(2) == name:
                hit = m
                break
        if hit is None:
            return {"ok": False, "error": tr("이 설정은 파일에 없습니다")}
        typ = hit.group(1)
        try:
            new = _gbs_fmt(typ, value)
            k = GBS_KNOWN.get(name)
            if k and typ in ("int", "float"):
                x = float(new)
                if not (k[1] <= x <= k[2]):
                    return {"ok": False, "error": tr("%s ~ %s 사이여야 합니다") % (k[1], k[2])}
        except (ValueError, TypeError, OverflowError):
            return {"ok": False, "error": tr("값이 올바르지 않습니다")}
        # 값 한 군데만 글자 그대로 바꿔 끼워요. XML 을 통째로 다시 만들면 Roblox 가 쓴 나머지 내용이 달라져요
        out = text[:hit.start(3)] + new + text[hit.end(3):]
        try:
            orig = GBS + ".delayos-orig"
            if not os.path.exists(orig):
                shutil.copy2(GBS, orig)
            shutil.copy2(GBS, GBS + ".delayos-bak")
            tmp = GBS + ".delayos-tmp"
            with open(tmp, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
                f.write(out)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, GBS)
        except OSError as e:
            return {"ok": False, "error": tr("저장하지 못했습니다: %s") % e}
    return {"ok": True}


def gbs_restore():
    bak = GBS + ".delayos-bak"
    with _GLOCK:
        if not os.path.exists(bak):
            return {"ok": False, "error": tr("백업이 없습니다")}
        if _sober_running():
            return {"ok": False, "error": tr("Roblox가 실행 중입니다")}
        try:
            shutil.copy2(bak, GBS)
        except OSError as e:
            return {"ok": False, "error": str(e)}
    return {"ok": True}


# ---- MangoHud overlay inside the sandbox --------------------------------------------------------------------
# The host's MangoHud (/usr/lib/mangohud, packages mangohud / lib32-mangohud) is not visible inside a Flatpak
# sandbox. The overlay there comes from the Flathub runtime extension org.freedesktop.Platform.VulkanLayer.MangoHud,
# in the branch of the runtime Sober uses (read from Sober's own metadata); the launcher then starts Sober with
# MANGOHUD=1 (flatpak run --env) and lets the sandbox read ~/.config/MangoHud. It is a Vulkan layer: with
# Sober's OpenGL renderer nothing is drawn.
MANGOHUD_EXT = "org.freedesktop.Platform.VulkanLayer.MangoHud"


def _sober_runtime(d):
    """Branch of the Freedesktop runtime Sober runs on ("24.08"), from its deployment's metadata file."""
    try:
        with open(os.path.join(d, "current/active/metadata"), encoding="utf-8") as f:
            for line in f:
                if line.startswith("runtime="):         # runtime=org.freedesktop.Platform/x86_64/24.08
                    br = line.strip().rsplit("/", 1)[-1]
                    return br if br and br.isascii() and br.replace(".", "").isalnum() else ""
    except OSError:
        pass
    return ""


def mangohud_info(d=None):
    """{available, branch, ext, reason} for the MangoHud row of the 설정 page. Files only, no process."""
    d = _deploy_dir() if d is None else d
    if not d:
        return {"available": False, "branch": "", "ext": "", "reason": tr("Sober가 설치되어 있지 않습니다")}
    br = _sober_runtime(d)
    if not br:
        return {"available": False, "branch": "", "ext": "", "reason": tr("Sober가 쓰는 런타임 버전을 알 수 없습니다")}
    ext = "%s//%s" % (MANGOHUD_EXT, br)
    for base in ("/var/lib/flatpak", os.path.join(DATA, "flatpak")):
        if os.path.exists(os.path.join(base, "runtime", MANGOHUD_EXT, os.uname().machine, br, "active")):
            return {"available": True, "branch": br, "ext": ext, "reason": ""}
    return {"available": False, "branch": br, "ext": ext,
            "reason": tr("Flatpak용 MangoHud 확장(%s)이 없습니다. DelayOS에 깔린 MangoHud는 Sober 안에서 보이지 않습니다.") % ext}


def mangohud_install():
    """Install the Flatpak MangoHud extension for Sober's runtime from Flathub, where Sober itself is installed
    (system or this user). Only on the button in the 설정 page; needs internet, may take a minute."""
    import subprocess
    d = _deploy_dir()
    info = mangohud_info(d)
    if info["available"]:
        return {"ok": True, "text": tr("이미 설치되어 있습니다")}
    if not info["ext"]:
        return {"ok": False, "error": info["reason"]}
    scope = "--system" if d.startswith("/var/") else "--user"
    try:
        r = subprocess.run(["flatpak", "install", "-y", "--noninteractive", scope, "flathub", info["ext"]],
                           capture_output=True, text=True, timeout=1800)
    except (OSError, subprocess.SubprocessError) as e:
        return {"ok": False, "error": str(e)}
    if r.returncode != 0:
        return {"ok": False, "error": (r.stderr or r.stdout)[-300:]}
    return {"ok": True, "text": tr("MangoHud 확장을 설치했습니다")}


# ---- recent games (written by watch.py while Roblox runs) ------------------------------------------------------
def _watch():
    try:
        import watch                # next to this file (not on sys.path when run as `python3 -I dsback.py`)
    except ImportError:
        here = os.path.dirname(os.path.abspath(__file__))
        if here not in sys.path:
            sys.path.append(here)
        import watch
    return watch


def history():
    """Recent games, most recent first: [{place, name, last, secs, count}] (name "" when it is not known)."""
    return [{"place": e["place"], "name": e["name"], "last": e["last"], "secs": e["secs"], "count": e["count"]}
            for e in _watch().hist_load()]


def history_clear():
    return {"ok": bool(_watch().hist_clear())}


def history_remove(place):
    return {"ok": bool(_watch().hist_remove(place))}


# ---- diagnosis: why does Sober not start / show a graphics error / a Cloudflare page ---------------------------
def _nv_ext():
    """(driver version, flatpak GL extension name it needs, installed?) on an NVIDIA system, else None."""
    import re
    import subprocess
    try:
        with open("/proc/driver/nvidia/version", encoding="utf-8", errors="replace") as f:
            m = re.search(r"\b(\d+\.\d+(?:\.\d+)?)\b", f.read().split("\n", 1)[0].split("Module", 1)[-1])
    except OSError:
        return None
    if not m:
        return None
    ver = m.group(1)
    ext = "org.freedesktop.Platform.GL.nvidia-" + ver.replace(".", "-")
    try:
        out = subprocess.run(["flatpak", "list", "--runtime", "--columns=application"], capture_output=True,
                             text=True, timeout=20).stdout.split()
    except (OSError, subprocess.SubprocessError):
        out = []
    return ver, ext, ext in out


def _http(url, timeout=8):
    import urllib.error
    import urllib.request
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 (X11; Linux x86_64) DelayStrap"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, ""
    except urllib.error.HTTPError as e:
        return e.code, (e.headers.get("server") or "").lower()
    except Exception as e:                      # DNS failure, timeout, TLS ...
        return 0, str(e)[:80]


def health():
    """A list of {level: ok|warn|bad, text, fix?} for the 문제 진단 button. Nothing is changed."""
    import subprocess
    res = []
    # the two web checks (up to 8 s each without a network) and the local ones run at the same time
    # 주의(성능): 이걸 바꾸면 느려져요 — 웹 확인 둘(각각 최대 8초)을 스레드로 동시에 하고, 그동안 PC 쪽 확인을 해요
    web = {}
    threads = [threading.Thread(target=lambda k=k, u=u: web.__setitem__(k, _http(u)), daemon=True)
               for k, u in (("sober", "https://sober.vinegarhq.org/"), ("roblox", "https://www.roblox.com/"))]
    for t in threads:
        t.start()
    try:
        virt = subprocess.run(["systemd-detect-virt"], capture_output=True, text=True, timeout=5).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        virt = "none"
    if virt not in ("none", ""):
        res.append({"level": "bad", "text": tr("가상 머신(%s) 안에서는 Sober가 그래픽 오류로 켜지지 않습니다. VMware/VirtualBox는 Roblox가 필요한 GPU(Vulkan/GLES)를 주지 않습니다. 실제 PC에 설치해서 쓰세요.") % virt})
    nv = _nv_ext()
    if nv:
        ver, ext, have = nv
        if have:
            res.append({"level": "ok", "text": tr("NVIDIA 드라이버 %s 와 Flatpak 그래픽 확장이 일치합니다.") % ver})
        else:
            res.append({"level": "bad", "fix": "nvidia",
                        "text": tr("NVIDIA 드라이버 %s 용 Flatpak 그래픽 확장(%s)이 없습니다. 이것이 'You might have to run flatpak update'/그래픽 오류의 가장 흔한 원인입니다.") % (ver, ext)})
    elif virt in ("none", ""):
        if not os.path.exists("/dev/dri/renderD128"):
            res.append({"level": "bad", "text": tr("그래픽 장치(/dev/dri/renderD128)가 없습니다. GPU 드라이버가 불러와지지 않았습니다.")})
    for t in threads:
        t.join()
    code, srv = web.get("sober", (0, "?"))
    if code == 0:
        res.append({"level": "bad", "text": tr("sober.vinegarhq.org에 연결할 수 없습니다(%s). 인터넷/DNS를 확인하세요.") % srv, "fix": "dns"})
    elif code in (403, 429, 503) or "cloudflare" in srv:
        res.append({"level": "bad", "fix": "dns",
                    "text": tr("Cloudflare가 이 연결을 막고 있습니다(HTTP %d). 통신사/공유기 DNS·IP 평판 때문에 생기며 DelayStrap이 우회할 수는 없습니다. DNS를 1.1.1.1로 바꾸거나 다른 네트워크(휴대폰 핫스팟)로 시도하세요.") % code})
    else:
        res.append({"level": "ok", "text": tr("sober.vinegarhq.org 연결 정상(HTTP %d).") % code})
    code, srv = web.get("roblox", (0, "?"))
    res.append({"level": "ok" if 0 < code < 400 else "warn", "text": "roblox.com: HTTP %d %s" % (code, "" if 0 < code < 400 else srv)})
    return res


def fix_nvidia():
    """Install the Flatpak GL extension that matches the running NVIDIA driver (needs internet, may take minutes)."""
    import subprocess
    nv = _nv_ext()
    if not nv:
        return {"ok": False, "error": tr("NVIDIA 드라이버가 없습니다")}
    ver, ext, have = nv
    if have:
        return {"ok": True, "text": tr("이미 설치되어 있습니다")}
    try:
        r = subprocess.run(["flatpak", "install", "-y", "--noninteractive", "flathub", ext],
                           capture_output=True, text=True, timeout=1800)
    except (OSError, subprocess.SubprocessError) as e:
        return {"ok": False, "error": str(e)}
    if r.returncode != 0:
        return {"ok": False, "error": (r.stderr or r.stdout)[-300:]}
    return {"ok": True, "text": ext + tr(" 설치 완료")}


if __name__ == "__main__":
    import sys
    if sys.argv[1:] == ["health"]:
        print(json.dumps(health(), ensure_ascii=False, indent=1))
        sys.exit(0)
    if sys.argv[1:] == ["first-run"]:
        r = first_run()
        sys.exit(0 if r.get("ok") else 1)
    print(json.dumps(status(), ensure_ascii=False, indent=1))
