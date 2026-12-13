# 하는 일: VNC로 테스트 VM의 마우스·키보드를 사람처럼 조작해요 (vrec.py가 씀).
# 부르는 곳: tools/vm/vrec.py, 개발자가 직접.
# 영상 촬영용 VNC 조작기: 마우스를 사람처럼 부드럽게 움직이고, 클릭하고, 글자를 사람 속도로 칩니다.
# 사용: python rfb.py <port> <scriptfile>   (스크립트: 한 줄에 명령 하나)
#   move x y [ms] | click x y [ms] | rclick x y | dbl x y | type 텍스트 | key enter | key super | combo ctrl+alt+t
#   wait ms | scroll x y n(+아래/-위) | hover x y ms
import socket, struct, sys, time, math, random

class V:
    def __init__(s, port, pw=None):
        s.c = socket.create_connection(("127.0.0.1", port)); s.c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        s.r(12); s.c.sendall(b"RFB 003.008\n")
        n = s.r(1)[0]; t = s.r(n)
        if 1 in t and not pw: s.c.sendall(b"\x01")
        else: raise SystemExit("password auth not implemented")
        if struct.unpack(">I", s.r(4))[0] != 0: raise SystemExit("auth failed")
        s.c.sendall(b"\x01"); si = s.r(24); s.W, s.H = struct.unpack(">HH", si[:4]); s.r(struct.unpack(">I", si[20:24])[0])
        s.x, s.y = s.W // 2, s.H // 2; s.btn = 0
    def r(s, n):
        b = b""
        while len(b) < n:
            k = s.c.recv(n - len(b))
            if not k: raise IOError("closed")
            b += k
        return b
    def ptr(s, x, y, b=None):
        s.x, s.y = int(x), int(y); s.c.sendall(struct.pack(">BBHH", 5, s.btn if b is None else b, s.x, s.y))
    def move(s, x, y, ms=None):
        x0, y0 = s.x, s.y; d = math.hypot(x - x0, y - y0)
        if ms is None: ms = 250 + min(650, d * 0.55)
        n = max(2, int(ms / 12))
        # 살짝 휘는 경로 + smoothstep 가감속
        cx = (x0 + x) / 2 + (y - y0) * random.uniform(-0.12, 0.12); cy = (y0 + y) / 2 + (x0 - x) * random.uniform(-0.12, 0.12)
        for i in range(1, n + 1):
            u = i / n; u = u * u * (3 - 2 * u)
            px = (1 - u) ** 2 * x0 + 2 * (1 - u) * u * cx + u * u * x; py = (1 - u) ** 2 * y0 + 2 * (1 - u) * u * cy + u * u * y
            s.ptr(px, py); time.sleep(ms / n / 1000)
        s.ptr(x, y)
    def click(s, x, y, ms=None, b=1):
        s.move(x, y, ms); time.sleep(0.12)
        s.ptr(x, y, b); time.sleep(0.07); s.ptr(x, y, 0); time.sleep(0.15)
    def dbl(s, x, y):
        s.move(x, y); time.sleep(0.12)
        for _ in range(2): s.ptr(x, y, 1); time.sleep(0.04); s.ptr(x, y, 0); time.sleep(0.09)
    def scroll(s, x, y, n):
        s.move(x, y); b = 16 if n > 0 else 8
        for _ in range(abs(n)): s.ptr(x, y, b); s.ptr(x, y, 0); time.sleep(0.09)
    def key(s, ks, down): s.c.sendall(struct.pack(">BBHI", 4, 1 if down else 0, 0, ks))
    NAMED = {"enter": 0xff0d, "tab": 0xff09, "esc": 0xff1b, "bs": 0xff08, "del": 0xffff, "up": 0xff52, "down": 0xff54,
             "left": 0xff51, "right": 0xff53, "space": 0x20, "super": 0xffeb, "ctrl": 0xffe3, "alt": 0xffe9, "shift": 0xffe1,
             "f11": 0xffc8, "home": 0xff50, "end": 0xff57}
    def combo(s, names):
        ks = [s.NAMED.get(p, ord(p)) for p in names.split("+")]
        for k in ks: s.key(k, True); time.sleep(0.03)
        time.sleep(0.05)
        for k in reversed(ks): s.key(k, False); time.sleep(0.03)
    def type(s, text):
        for ch in text:
            sh = ch.isupper() or ch in '~!@#$%^&*()_+{}|:"<>?'
            if sh: s.key(0xffe1, True)
            s.key(ord(ch), True); time.sleep(0.03); s.key(ord(ch), False)
            if sh: s.key(0xffe1, False)
            time.sleep(random.uniform(0.07, 0.16))

def run(v, lines):
    for ln in lines:
        ln = ln.rstrip("\n")
        if not ln.strip() or ln.lstrip().startswith("#"): continue
        cmd, _, rest = ln.strip().partition(" ")
        a = rest.split()
        if cmd == "move": v.move(int(a[0]), int(a[1]), int(a[2]) if len(a) > 2 else None)
        elif cmd == "click": v.click(int(a[0]), int(a[1]), int(a[2]) if len(a) > 2 else None)
        elif cmd == "rclick": v.click(int(a[0]), int(a[1]), None, 4)
        elif cmd == "dbl": v.dbl(int(a[0]), int(a[1]))
        elif cmd == "type": v.type(rest)
        elif cmd == "key" or cmd == "combo": v.combo(a[0])
        elif cmd == "wait": time.sleep(int(a[0]) / 1000)
        elif cmd == "scroll": v.scroll(int(a[0]), int(a[1]), int(a[2]))
        elif cmd == "hover": v.move(int(a[0]), int(a[1])); time.sleep(int(a[2]) / 1000)
        else: raise SystemExit("unknown: " + ln)
        print(time.strftime("%H:%M:%S"), ln.strip(), flush=True)

if __name__ == "__main__":
    v = V(int(sys.argv[1]))
    if sys.argv[2] == "-": run(v, sys.argv[3:])
    else: run(v, open(sys.argv[2], encoding="utf-8").readlines())
