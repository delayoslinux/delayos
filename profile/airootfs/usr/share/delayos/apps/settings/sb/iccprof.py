# 하는 일: 모니터 색 프로필(ICC 파일)을 읽고 바꿔요. 모니터마다 ICC 파일 / 모니터 기본(EDID) / 사용 안 함.
# 부르는 곳: settings/qml/pages/ColorProfile.qml ("sb.iccprof.<함수>" 이름으로 불러요).
"""Display colour profiles through kscreen-doctor (Plasma 6):
    output.<name>.iccprofile.<path>                 the ICC file (the rest of the argument is the path, dots and all)
    output.<name>.colorProfileSource.sRGB|ICC|EDID  which profile KWin uses (Plasma 6.2+; sRGB = none)
kscreen-doctor -j lists "iccProfilePath" only for an output that can take a profile (Capability::IccProfile);
the source is not in its JSON, so it is read from KWin's own ~/.config/kwinoutputconfig.json.
A picked file is copied to ~/.local/share/icc/ first (KWin keeps the path; a file in Downloads may go away)."""
import json
import os
import re
import shutil

from syskit import sh

ICC_DIR = os.path.expanduser("~/.local/share/icc")
SYS_DIRS = ["/usr/share/color/icc", "/var/lib/colord/icc", os.path.expanduser("~/.local/share/color/icc")]
_NAME_RE = re.compile(r"^[A-Za-z0-9._-]+$")
SOURCES = ("sRGB", "ICC", "EDID")


def _kscreen():
    rc, o = sh(["kscreen-doctor", "-j"], 10)
    try:
        return json.loads(o).get("outputs", [])
    except Exception:
        return []


def _kwin_sources():
    """connector name -> {"src": sRGB|ICC|EDID, "icc": path} from KWin's output config"""
    p = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "kwinoutputconfig.json")
    res = {}
    try:
        with open(p, encoding="utf-8") as f:
            data = json.load(f)
    except Exception:
        return res
    for block in data if isinstance(data, list) else [data]:
        if not isinstance(block, dict) or block.get("name") != "outputs":
            continue
        for o in block.get("data", []):
            n = o.get("connectorName")
            if n:
                res[n] = {"src": o.get("colorProfileSource", ""), "icc": o.get("iccProfilePath", "")}
    return res


def _is_icc(path):
    """an ICC profile has the "acsp" signature at byte 36"""
    try:
        if os.path.getsize(path) > 32 * 1024 * 1024:
            return False
        with open(path, "rb") as f:
            head = f.read(40)
        return len(head) == 40 and head[36:40] == b"acsp"
    except OSError:
        return False


def _profiles():
    res, seen = [], set()
    for d in [ICC_DIR] + SYS_DIRS:
        try:
            names = sorted(os.listdir(d))
        except OSError:
            continue
        for n in names:
            p = os.path.join(d, n)
            if n.lower().endswith((".icc", ".icm")) and p not in seen and os.path.isfile(p):
                seen.add(p)
                res.append({"path": p, "name": n.rsplit(".", 1)[0], "mine": d == ICC_DIR})
    return res


def outputs():
    """{outputs: [{name, label, capable, icc, src}], profiles: [{path, name, mine}]}
    src: "sRGB" (none), "ICC", "EDID"; "" when this Plasma does not say (older than 6.2: a set file means ICC)"""
    kw = _kwin_sources()
    res = []
    for op in _kscreen():
        if not op.get("connected", True) or not op.get("enabled", True):
            continue
        n = op.get("name", "")
        k = kw.get(n, {})
        icc = op.get("iccProfilePath", k.get("icc", "")) or ""
        src = k.get("src") or ("ICC" if icc else "sRGB")
        res.append({"name": n, "label": n, "capable": "iccProfilePath" in op, "icc": icc,
                    "iccName": os.path.basename(icc), "src": src if src in SOURCES else "sRGB"})
    return {"outputs": res, "profiles": _profiles()}


def _apply(args):
    rc, _ = sh(["kscreen-doctor"] + args, 15)
    return rc == 0


def set_source(name, src):
    """sRGB (사용 안 함), EDID (모니터가 알려 주는 색), ICC (the file set before)"""
    name, src = str(name), str(src)
    if not _NAME_RE.match(name) or src not in SOURCES:
        return {"ok": False, "error": "invalid"}
    if _apply(["output.%s.colorProfileSource.%s" % (name, src)]):
        return {"ok": True}
    # Plasma before 6.2 has no colorProfileSource: none = an empty profile path; EDID cannot be chosen there
    if src == "sRGB":
        return {"ok": _apply(["output.%s.iccprofile." % name])}
    return {"ok": False, "error": "unsupported"}


def set_profile(name, path):
    """use an ICC file on this output: copied to ~/.local/share/icc/ unless it is there or in a system dir"""
    name, path = str(name), os.path.realpath(os.path.expanduser(str(path)))
    if not _NAME_RE.match(name):
        return {"ok": False, "error": "invalid"}
    if not os.path.isfile(path) or not _is_icc(path):
        return {"ok": False, "error": "notIcc"}
    dst = path
    keep = [os.path.realpath(d) + os.sep for d in [ICC_DIR] + SYS_DIRS]
    if not any(path.startswith(d) for d in keep):
        base = re.sub(r"[^\w.+-]", "_", os.path.basename(path))
        if not base.lower().endswith((".icc", ".icm")):
            base += ".icc"
        try:
            os.makedirs(ICC_DIR, exist_ok=True)
            dst = os.path.join(ICC_DIR, base)
            if os.path.exists(dst) and not _same(path, dst):
                stem, ext = os.path.splitext(base)
                i = 2
                while os.path.exists(os.path.join(ICC_DIR, "%s-%d%s" % (stem, i, ext))):
                    i += 1
                dst = os.path.join(ICC_DIR, "%s-%d%s" % (stem, i, ext))
            if not os.path.exists(dst):
                shutil.copyfile(path, dst)
        except OSError:
            return {"ok": False, "error": "copy"}
    # one call, one configuration change; Plasma 6.0 / 6.1 do not know colorProfileSource (a path alone turns it on)
    if _apply(["output.%s.iccprofile.%s" % (name, dst), "output.%s.colorProfileSource.ICC" % name]):
        return {"ok": True, "path": dst}
    return {"ok": _apply(["output.%s.iccprofile.%s" % (name, dst)]), "path": dst}


def _same(a, b):
    try:
        if os.path.getsize(a) != os.path.getsize(b):
            return False
        with open(a, "rb") as fa, open(b, "rb") as fb:
            return fa.read() == fb.read()
    except OSError:
        return False
