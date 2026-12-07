# 하는 일: 설치된 앱의 .desktop 파일을 읽어 이름, 아이콘, 실행 명령, 열 수 있는 파일 종류를 찾아 주는 작은 목록이에요.
# 부르는 곳: files/main.py(연결 프로그램), taskmanager/main.py(앱 이름과 아이콘).
"""Tiny .desktop index (names in the UI language: Name[ko] in a Korean session, else Name; icons, exec, StartupWMClass,
MIME types)."""
import os

DIRS = [os.path.expanduser("~/.local/share/applications"), "/usr/local/share/applications",
        "/usr/share/applications", "/var/lib/flatpak/exports/share/applications",
        os.path.expanduser("~/.local/share/flatpak/exports/share/applications")]


def parse_desktop(path):
    entry, section = {}, None
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.rstrip("\n")
                if line.startswith("["):
                    section = line.strip()
                    continue
                if section != "[Desktop Entry]" or "=" not in line or line.startswith("#"):
                    continue
                k, v = line.split("=", 1)
                entry[k.strip()] = v.strip()
    except OSError:
        return None
    return entry


try:                           # Name[<lang>] of the UI language (pt_BR -> Name[pt_BR], Name[pt]), else Name
    from i18n import locale_code as _lc
    _code = _lc()
    _NAME_KEYS = ("Name[%s]" % _code, "Name[%s]" % _code.split("_")[0], "Name") if not _code.startswith("en") else ("Name",)
except Exception:              # i18n.py missing: plain Name (English is the default language)
    _NAME_KEYS = ("Name",)


def name_of(e):
    for k in _NAME_KEYS:
        if e.get(k):
            return e[k]
    return ""


def exec_base(e):
    # 주의(성능): 이걸 바꾸면 느려져요 — shlex는 쓸 때 불러와요. 맨 위에서 불러오면 창이 뜨기 전 시간이 늘어요.
    import shlex               # here, not at import: the apps load this module before their window is up
    ex = e.get("Exec", "")
    try:
        parts = [p for p in shlex.split(ex) if not p.startswith("%")]
    except ValueError:
        parts = ex.split()
    while parts and (parts[0] == "env" or "=" in parts[0]):
        parts = parts[1:]
    if parts and parts[0] in ("flatpak",) and "--command" not in ex:
        return parts[-1].split(".")[-1].lower() if parts else ""
    return os.path.basename(parts[0]) if parts else ""


class DesktopDB:
    def __init__(self):
        self.entries = {}        # desktop id -> dict
        self.by_wmclass = {}
        self.by_exec = {}
        self.load()

    def load(self):
        seen = set()
        for d in DIRS:
            if not os.path.isdir(d):
                continue
            for fn in os.listdir(d):
                if not fn.endswith(".desktop") or fn in seen:
                    continue
                seen.add(fn)
                e = parse_desktop(os.path.join(d, fn))
                if not e or e.get("Type", "Application") != "Application":
                    continue
                e["_id"] = fn[:-8]
                e["_path"] = os.path.join(d, fn)
                e["_name"] = name_of(e)
                self.entries[e["_id"]] = e
                if e.get("StartupWMClass"):
                    self.by_wmclass.setdefault(e["StartupWMClass"].lower(), e)
                self.by_wmclass.setdefault(e["_id"].lower(), e)
                b = exec_base(e)
                if b and e.get("NoDisplay", "false") != "true":
                    self.by_exec.setdefault(b.lower(), e)

    def for_window(self, resource_class):
        rc = (resource_class or "").lower()
        if not rc:
            return None
        if rc in self.by_wmclass:
            return self.by_wmclass[rc]
        for k, e in self.by_wmclass.items():
            if k.endswith("." + rc) or rc.endswith("." + k):
                return e
        return self.by_exec.get(rc)

    def for_exec(self, name):
        return self.by_exec.get((name or "").lower())

    def for_mime(self, mime):
        # 주의(성능): 이걸 바꾸면 느려져요 — 처음 한 번만 표를 만들어요. 매번 만들면 오른쪽 클릭 때마다 모든 항목을 다시 훑어요.
        # MIME type -> entries, made at the first call (파일 탐색기 asks at every right-click; it used to walk
        # and split every entry each time). Same entries in the same order as the walk.
        by = self.__dict__.get("_by_mime")
        if by is None:
            by = {}
            for e in self.entries.values():
                if e.get("NoDisplay", "false") == "true":
                    continue
                for m in set(e.get("MimeType", "").split(";")):
                    by.setdefault(m, []).append(e)
            self._by_mime = by
        return list(by.get(mime, ()))
