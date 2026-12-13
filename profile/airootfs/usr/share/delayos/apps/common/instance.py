# 하는 일: 앱이 이미 켜져 있으면 새로 켜지 않고, 받은 인자만 켜져 있는 앱에 넘겨 주는 코드예요.
# 부르는 곳: /usr/bin의 시작 파일들(forward, forward_syskit), delayapp.py(_single_instance), syskit.py(with_token, take_token).
"""Single instance for the DelayOS apps, decided before Qt is imported.

    import instance
    if instance.acquire("org.delayos.TaskManager", sys.argv[1:]):
        sys.exit(0)            # a running instance took the arguments and raises its window

The launchers call this as their first step: a second start (a click on the dock icon of an app that is
already open) then costs the interpreter start plus one connect() instead of importing PySide6 and
creating a QGuiApplication just to find out. delayapp.run(single_instance=True) hooks the listening
socket into the event loop (signal `activated` of `delayApp`).
"""
import os
# 주의(성능): 이걸 바꾸면 느려져요 — socket 대신 C 모듈 _socket을 써요. socket.py는 불러오는 데만 1ms가 걸려요.
import _socket          # the C module: a second start only connects and sends (socket.py is 1 ms of imports)

_srv = None
_bound = None
ACK = b"\x06"


def _path(app_id):
    return os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/tmp", "delayos-%s-%d.sock" % (app_id, os.getuid()))


def server():
    """The listening socket of this process, or None when acquire() has not bound one."""
    return _srv


# 받는 쪽이 다 읽으면 1바이트(\x06)로 답해요. 답이 없으면 넘기지 못한 것으로 봐요.
def _send(path, data):
    """True when a live instance has the data. It answers with one byte once it has read them. An
    instance that is on its way out (killed, quitting) still has the socket open for a moment and takes
    the connection, but never answers: the connection then ends without the byte and the caller starts
    the app itself. No answer and no end within a second is an instance that is busy: it has the data."""
    s = _socket.socket(_socket.AF_UNIX, _socket.SOCK_STREAM)
    try:
        s.settimeout(0.3)
        s.connect(path)
        s.sendall(data)
    except OSError:
        s.close()
        return False
    try:
        s.settimeout(1.0)
        return s.recv(1) != b""
    except TimeoutError:
        return True
    except OSError:
        return False
    finally:
        s.close()


def release():
    """Stop listening (the app is quitting): later starts must not be handed to this process."""
    global _srv, _bound
    if _srv is not None:
        try:
            _srv.close()
        except OSError:
            pass
        _srv = None
    if _bound:
        try:
            os.unlink(_bound)
        except OSError:
            pass
        _bound = None


# A second start hands its Wayland activation token over with its arguments: the running instance may only
# bring its window up (and out of the minimised state) with a token from the launch the user made. Without it
# KWin's focus-stealing prevention kept a minimised Settings minimised when it was opened again from the
# desktop menu (GitHub issue #1, round 18).
TOKEN_ARG = "--delay-activation-token="


def with_token(args):
    t = os.environ.get("XDG_ACTIVATION_TOKEN", "")
    return list(args) + [TOKEN_ARG + t] if t else list(args)


def take_token(args):
    """The arguments without the token; the token goes to XDG_ACTIVATION_TOKEN, where Qt's requestActivate()
    takes it from (and removes it). The caller drops it again after handling the start (drop_token)."""
    rest = []
    for a in args:
        if isinstance(a, str) and a.startswith(TOKEN_ARG):
            if len(a) > len(TOKEN_ARG):
                os.environ["XDG_ACTIVATION_TOKEN"] = a[len(TOKEN_ARG):]
        else:
            rest.append(a)
    return rest


def drop_token():
    os.environ.pop("XDG_ACTIVATION_TOKEN", None)


# 보내는 형식: 인자를 \x1f로 이어 붙이고 줄바꿈으로 끝내요. packages/delayos-launch의 delay-launch.c도 같은 형식을 써요.
def forward(app_id, args):
    """True: another instance runs and has been handed `args` (the caller exits). Binds nothing."""
    args = with_token(args)
    return _send(_path(app_id), ("\x1f".join(args) + "\n").encode("utf-8", "surrogateescape"))


# syskit 앱은 형식이 달라요. 인자를 JSON 배열로 보내요(syskit.py의 single_instance와 맞춰야 해요).
def forward_syskit(app_id, args):
    """The same for the apps built on syskit (설정, Store, 드라이버, ...), which listen on their own socket
    and take the arguments as JSON (syskit.single_instance). Their launchers ask here first, because
    importing syskit means importing PySide6."""
    def esc(a):
        out = []
        for ch in a:
            if ch in '"\\':
                out.append("\\" + ch)
            elif ch < " ":
                out.append("\\u%04x" % ord(ch))
            else:
                out.append(ch)
        return '"' + "".join(out) + '"'
    path = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "delayos-%s.sock" % app_id)
    if not os.path.exists(path):
        return False
    args = with_token(args)
    return _send(path, ("[" + ", ".join(esc(a) for a in args) + "]").encode("utf-8", "replace"))


def acquire(app_id, args):
    """True: another instance runs and has been handed `args` (the caller exits).
    False: this process is the instance now and listens for later starts."""
    global _srv, _bound
    if _srv is not None:
        return False
    path = _path(app_id)
    if forward(app_id, args):
        return True
    try:
        os.unlink(path)            # left behind by an instance that was killed
    except OSError:
        pass
    try:
        import socket
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(path)
        srv.listen(4)
        srv.setblocking(False)
        _srv = srv
        _bound = path
    except OSError:
        _srv = None                # no runtime directory: the app simply is not single-instance
    return False


def receive():
    """Arguments of one pending second start (call when the socket is readable); None if there is none."""
    if _srv is None:
        return None
    try:
        c, _ = _srv.accept()
    except OSError:
        return None
    data = b""
    try:
        c.settimeout(0.3)
        while not data.endswith(b"\n") and len(data) < 1 << 20:
            chunk = c.recv(65536)
            if not chunk:
                break
            data += chunk
        c.sendall(ACK)             # the launcher waits for this (see _send)
    except OSError:
        pass
    finally:
        c.close()
    return [a for a in data.decode("utf-8", "replace").rstrip("\n").split("\x1f") if a]
