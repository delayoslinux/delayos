# 하는 일: 지금 로그인한 사람의 이름, 사진, 관리자 여부를 읽고 이름과 사진을 바꿔요.
# 부르는 곳: settings/qml/main.qml(창을 열 때 "sb.accounts.me")과 pages/Accounts.qml.
"""Accounts: current user info via passwd/groups + AccountsService avatar."""
import os
import pwd
import grp
from syskit import sh
from i18n import tr

AVATAR_PX = 256                      # what is written: a square PNG of this size (SDDM and the lock screen show 128 at 2x)
AVATAR_MAX_FILE = 64 * 1024 * 1024   # larger files are not read at all
AVATAR_MAX_PIXELS = 100 * 1000 * 1000


def me():
    u = pwd.getpwuid(os.getuid())
    full = (u.pw_gecos or "").split(",")[0] or u.pw_name
    groups = [g.gr_name for g in grp.getgrall() if u.pw_name in g.gr_mem]
    admin = "wheel" in groups or "sudo" in groups
    avatar = ""
    rev = 0
    for p in (os.path.expanduser("~/.face.icon"), os.path.expanduser("~/.face"),
              "/var/lib/AccountsService/icons/" + u.pw_name):
        if os.path.isfile(p):
            avatar = p
            # the picture keeps its path when it is changed: the pages add this to the image URL, or Qt's
            # image cache kept showing the old picture until Settings was restarted
            try:
                rev = int(os.stat(p).st_mtime_ns // 1000000)
            except OSError:
                pass
            break
    others = [p.pw_name for p in pwd.getpwall() if 1000 <= p.pw_uid < 60000 and p.pw_name != u.pw_name]
    return {"user": u.pw_name, "name": full, "admin": admin, "avatar": avatar, "avatarRev": rev,
            "kind": tr("로컬 계정 · ") + (tr("관리자") if admin else tr("표준 사용자")),
            "others": others, "home": u.pw_dir, "shell": os.path.basename(u.pw_shell)}


def _avatar_png(src, dst):
    """Write `src` (any format Qt reads: JPEG, PNG, WebP, AVIF, SVG ...) to `dst` as a square PNG of at most
    AVATAR_PX, centre-cropped. It used to be copied as it was: SDDM, AccountsService and the lock screen
    expect a raster picture (an SVG or WebP showed nothing there) and a 20 MB photo was kept at full size.
    Runs in the bridge's worker thread (QImage is fine off the GUI thread). Returns "" or an error text."""
    from PySide6.QtCore import QSize, Qt
    from PySide6.QtGui import QImageReader
    try:
        if os.path.getsize(src) > AVATAR_MAX_FILE:
            return "too large"
    except OSError as e:
        return str(e)
    r = QImageReader(src)
    r.setAutoTransform(True)              # camera photos: EXIF orientation
    if not r.canRead():
        return "unreadable"
    s = r.size()
    if s.isValid() and s.width() > 0 and s.height() > 0:
        if s.width() * s.height() > AVATAR_MAX_PIXELS:
            return "too large"
        # 주의(성능): 이걸 바꾸면 느려져요 — 큰 사진은 처음부터 작은 크기로 읽어요. 원본 크기로 읽으면 메모리와 시간이 많이 들어요.
        k = AVATAR_PX / min(s.width(), s.height())
        # decode at the final size: a JPEG is decoded at a fraction, a vector picture is drawn at that size
        if k < 1 or bytes(r.format().data()).lower().startswith(b"svg"):
            r.setScaledSize(QSize(max(1, round(s.width() * k)), max(1, round(s.height() * k))))
    img = r.read()
    if img.isNull():
        return r.errorString() or "unreadable"
    if min(img.width(), img.height()) > AVATAR_PX:
        img = img.scaled(AVATAR_PX, AVATAR_PX, Qt.AspectRatioMode.KeepAspectRatioByExpanding,
                         Qt.TransformationMode.SmoothTransformation)
    side = min(img.width(), img.height())
    img = img.copy((img.width() - side) // 2, (img.height() - side) // 2, side, side)
    # 임시 파일에 먼저 쓰고 이름을 바꿔 넣어요. 로그인 화면이 반쯤 쓰인 사진을 읽지 않게 하려는 거예요.
    tmp = dst + ".tmp"
    if not img.save(tmp, "PNG"):
        return "write failed"
    os.replace(tmp, dst)                  # never a half-written picture at the path the login screen reads
    return ""


def set_avatar(path):
    path = path.replace("file://", "")
    dst = os.path.expanduser("~/.face.icon")
    try:
        err = _avatar_png(path, dst)
    except Exception as e:
        err = str(e)
    if err:
        return {"ok": False, "msg": err}
    # AccountsService (SDDM/lock screen) through D-Bus; works without root for one's own account
    uid = os.getuid()
    sh(["busctl", "--system", "call", "org.freedesktop.Accounts", "/org/freedesktop/Accounts/User%d" % uid,
        "org.freedesktop.Accounts.User", "SetIconFile", "s", dst], 20)
    return {"ok": True, "avatar": dst}


def set_realname(name):
    uid = os.getuid()
    rc, _ = sh(["busctl", "--system", "call", "org.freedesktop.Accounts", "/org/freedesktop/Accounts/User%d" % uid,
                "org.freedesktop.Accounts.User", "SetRealName", "s", name], 60)
    return {"ok": rc == 0}
