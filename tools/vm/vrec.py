# 하는 일: 테스트 VM 화면을 VNC로 녹화하면서 rfb.py 스크립트대로 마우스·키보드를 조작해요 (영상 촬영용).
# 부르는 곳: 개발자가 직접 (python tools/vm/vrec.py <port> out.mp4 script.txt). numpy와 ffmpeg가 필요해요.
# VMware의 VNC는 연결 하나만 받아서, 녹화와 조작이 한 연결을 같이 써요.
# VNC 화면 녹화기 + 조작기. VM 화면을 VNC로 받아 30fps로 ffmpeg에 넘기고, 커서(VM이 보내는 모양, 없으면 화살표)를 그려 넣습니다.
# python vrec.py <port> <out.mp4> <script|-> [명령...]   스크립트는 rfb.py 형식 (move/click/type/key/wait ...)
import socket, struct, sys, time, threading, subprocess, numpy as np
sys.path.insert(0, __import__("os").path.dirname(__file__))
import rfb

FF = __import__("os").environ.get("FFMPEG", "ffmpeg")   # ffmpeg.exe: $env:FFMPEG, else the one on PATH
FPS = 30

class LSock:
    # 녹화 스레드와 조작 스레드가 한 연결로 보낼 때 바이트가 섞이지 않게
    def __init__(s, c): s.c = c; s.l = threading.Lock()
    def sendall(s, b):
        with s.l: s.c.sendall(b)
    def recv(s, n): return s.c.recv(n)

class Rec:
    def __init__(s, port):
        c = socket.create_connection(("127.0.0.1", port)); c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1); c = LSock(c); s.c = c
        s.r(12); c.sendall(b"RFB 003.008\n"); n = s.r(1)[0]; s.r(n); c.sendall(b"\x01")
        assert struct.unpack(">I", s.r(4))[0] == 0
        c.sendall(b"\x01"); si = s.r(24); s.W, s.H = struct.unpack(">HH", si[:4]); s.r(struct.unpack(">I", si[20:24])[0])
        # 32bpp, little endian, BGRX
        c.sendall(bytes([0, 0, 0, 0, 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0]))
        encs = [0, -239, -223]          # raw, cursor shape, desktop size
        c.sendall(struct.pack(">BBH", 2, 0, len(encs)) + b"".join(struct.pack(">i", e) for e in encs))
        s.fb = np.zeros((s.H, s.W, 4), np.uint8); s.lock = threading.Lock()
        s.cur = None; s.hot = (0, 0); s.alive = True; s.frames = 0
        c.sendall(struct.pack(">BBHHHH", 3, 0, 0, 0, s.W, s.H))
    def r(s, n):
        b = bytearray()
        while len(b) < n:
            k = s.c.recv(min(n - len(b), 1 << 20))
            if not k: raise IOError("closed")
            b += k
        return bytes(b)
    def loop(s):
        while s.alive:
            t = s.r(1)[0]
            if t == 0:
                nr = struct.unpack(">xH", s.r(3))[0]
                for _ in range(nr):
                    x, y, w, h, e = struct.unpack(">HHHHi", s.r(12))
                    if e == 0:
                        px = np.frombuffer(s.r(w * h * 4), np.uint8).reshape(h, w, 4)
                        with s.lock: s.fb[y:y + h, x:x + w] = px
                    elif e == -239:
                        if w and h:
                            px = np.frombuffer(s.r(w * h * 4), np.uint8).reshape(h, w, 4).copy()
                            mask = np.unpackbits(np.frombuffer(s.r(((w + 7) // 8) * h), np.uint8).reshape(h, -1), axis=1)[:, :w]
                            px[:, :, 3] = mask * 255; s.cur = px; s.hot = (x, y)
                    elif e == -223:
                        with s.lock: s.W, s.H = w, h; s.fb = np.zeros((h, w, 4), np.uint8)
                    else: raise IOError("enc %d" % e)
                s.c.sendall(struct.pack(">BBHHHH", 3, 1, 0, 0, s.W, s.H))
            elif t == 1:
                h = s.r(5); s.r(struct.unpack(">H", h[3:5])[0] * 6)
            elif t == 2: pass
            elif t == 3: s.r(struct.unpack(">3xI", s.r(7))[0])

ARROW = None
def arrow():
    # 커서 모양이 안 오면 쓰는 흰 화살표 (검은 테두리)
    m = ["X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ", "X....X      ", "X.....X     ", "X......X    ",
         "X.......X   ", "X........X  ", "X.....XXXXX ", "X..X..X     ", "X.X X..X    ", "XX  X..X    ", "X    X..X   ", "     X..X   ", "      XX    "]
    a = np.zeros((len(m), 12, 4), np.uint8)
    for j, row in enumerate(m):
        for i, ch in enumerate(row):
            if ch == "X": a[j, i] = (0, 0, 0, 255)
            elif ch == ".": a[j, i] = (255, 255, 255, 255)
    return np.kron(a, np.ones((2, 2, 1), np.uint8)) if False else a

def main():
    port, out = int(sys.argv[1]), sys.argv[2]
    rec = Rec(port); th = threading.Thread(target=rec.loop, daemon=True); th.start()
    drv = rfb.V.__new__(rfb.V); drv.c = rec.c; drv.W, drv.H = rec.W, rec.H; drv.x, drv.y = rec.W // 2, rec.H // 2; drv.btn = 0
    drv.ptr(drv.x, drv.y)
    time.sleep(0.5)
    W, H = rec.W, rec.H
    ff = subprocess.Popen([FF, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgr0", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-",
                           "-c:v", "libx264", "-preset", "veryfast", "-crf", "16", "-pix_fmt", "yuv420p", out], stdin=subprocess.PIPE)
    arr = arrow(); stop = threading.Event()
    def writer():
        t0 = time.perf_counter(); k = 0
        while not stop.is_set():
            with rec.lock: f = rec.fb.copy()
            cur = rec.cur if rec.cur is not None else arr; hx, hy = rec.hot if rec.cur is not None else (0, 0)
            x0, y0 = drv.x - hx, drv.y - hy; ch, cw = cur.shape[:2]
            xa, ya, xb, yb = max(0, x0), max(0, y0), min(W, x0 + cw), min(H, y0 + ch)
            if xa < xb and ya < yb:
                c = cur[ya - y0:yb - y0, xa - x0:xb - x0]; al = c[:, :, 3:4].astype(np.uint16)
                reg = f[ya:yb, xa:xb]; reg[:, :, :3] = ((c[:, :, :3] * al + reg[:, :, :3] * (255 - al)) // 255).astype(np.uint8)
            ff.stdin.write(f.tobytes()); k += 1
            dt = t0 + k / FPS - time.perf_counter()
            if dt > 0: time.sleep(dt)
        rec.frames = k
    wt = threading.Thread(target=writer); wt.start()
    try:
        if sys.argv[3] == "-": rfb.run(drv, sys.argv[4:])
        else: rfb.run(drv, open(sys.argv[3], encoding="utf-8").readlines())
    finally:
        stop.set(); wt.join(); rec.alive = False; ff.stdin.close(); ff.wait()
        print("frames", rec.frames, "cursor-shape", rec.cur is not None)

main()
