#!/usr/bin/env python3
"""Procedural DelayOS wallpapers (original artwork, numpy + Pillow).

  python3 gen_wallpapers.py <out-root> [name ...]      # render packages
  python3 gen_wallpapers.py <out-root> --preview       # small previews only (preview/<name>-<variant>.jpg)

Every wallpaper is a function draw(c, variant) on a Canvas; it is rendered once at
3840x2160 and downscaled for the other sizes, so all sizes are identical.
"""
import json, math, os, sys
import numpy as np
from PIL import Image

F = np.float32


def hexc(h):
    h = h.lstrip('#')
    return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)], F)


def mix(a, b, t):
    return hexc(a) * (1 - t) + hexc(b) * t


class Canvas:
    def __init__(s, W, H):
        s.W, s.H = W, H
        s.k = H / 1080.0                       # 1080p pixel unit
        s.x = np.arange(W, dtype=F)[None, :]
        s.y = np.arange(H, dtype=F)[:, None]
        s.u = s.x / W                          # 0..1 horizontally
        s.v = s.y / H                          # 0..1 vertically
        s.img = np.zeros((H, W, 3), F)

    # --- paint helpers -------------------------------------------------
    def vgrad(s, stops):
        """stops: [(pos, '#hex'), ...] -> (H,1,3)"""
        pos = np.maximum.accumulate(np.clip(np.array([p for p, _ in stops], F), 0, 1))
        cols = np.stack([hexc(c) for _, c in stops])
        v = s.v[:, 0]
        out = np.stack([np.interp(v, pos, cols[:, i]) for i in range(3)], -1).astype(F)
        return out[:, None, :]

    def fill_bg(s, stops):
        s.img[:] = s.vgrad(stops)

    def paint(s, alpha, color, opacity=1.0):
        a = alpha.astype(F) * F(opacity)
        if a.ndim == 2:
            a = a[..., None]
        col = color if isinstance(color, np.ndarray) else hexc(color)
        s.img += (col - s.img) * a

    def add(s, alpha, color, opacity=1.0):
        a = alpha.astype(F) * F(opacity)
        s.img += (hexc(color) if isinstance(color, str) else color) * a[..., None]

    def multiply(s, alpha, amount):
        s.img *= (1 - alpha.astype(F) * F(amount))[..., None]

    def radial(s, cx, cy, r, aspect=1.0):
        """0..1 falloff (1 at centre) in normalized units (cx in W, cy in H, r in H)."""
        dx = (s.x - cx * s.W) / (r * s.H * aspect)
        dy = (s.y - cy * s.H) / (r * s.H)
        d2 = dx * dx + dy * dy
        return np.exp(-d2 * 2.2).astype(F)

    def glow(s, cx, cy, r, color, opacity, aspect=1.0, mode='screen'):
        g = s.radial(cx, cy, r, aspect) * F(opacity)
        col = hexc(color)
        if mode == 'screen':
            s.img = 1 - (1 - s.img) * (1 - col * g[..., None])
        else:
            s.paint(g, col)

    def vignette(s, amount=0.35, power=2.2):
        dx = (s.u - 0.5) * 1.6
        dy = (s.v - 0.5) * 1.6
        d = np.clip(np.sqrt(dx * dx + dy * dy), 0, 1.6)
        s.multiply(d ** power / 1.6 ** power * 1.6, amount)

    # --- geometry --------------------------------------------------------
    def curve(s, pts):
        """Catmull-Rom through (u, v) points -> y pixel position per column (1,W)."""
        pts = sorted(pts)
        xs = np.array([p[0] for p in pts], F)
        ys = np.array([p[1] for p in pts], F)
        # dense catmull-rom sampling
        dense_x, dense_y = [], []
        P = list(zip(xs, ys))
        P = [(2 * P[0][0] - P[1][0], 2 * P[0][1] - P[1][1])] + P + [(2 * P[-1][0] - P[-2][0], 2 * P[-1][1] - P[-2][1])]
        for i in range(1, len(P) - 2):
            p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]
            for t in np.linspace(0, 1, 64, endpoint=False):
                t2, t3 = t * t, t * t * t
                bx = 0.5 * ((2 * p1[0]) + (-p0[0] + p2[0]) * t + (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t2 + (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t3)
                by = 0.5 * ((2 * p1[1]) + (-p0[1] + p2[1]) * t + (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2 + (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3)
                dense_x.append(bx); dense_y.append(by)
        dense_x.append(P[-2][0]); dense_y.append(P[-2][1])
        y = np.interp(s.u[0], np.array(dense_x), np.array(dense_y)).astype(F) * s.H
        return y[None, :]

    def fn_curve(s, f):
        """f(u ndarray) -> v ndarray, returns (1,W) pixel y."""
        return (f(s.u[0].astype(np.float64)) * s.H).astype(F)[None, :]

    def below(s, ycurve, soft=1.0):
        """signed distance (px) below a y(x) curve (positive below) + coverage."""
        dy = np.gradient(ycurve[0])
        n = np.sqrt(1 + dy * dy).astype(F)[None, :]
        d = (s.y - ycurve) / n
        return d, np.clip(d / soft + 0.5, 0, 1)

    def sd_circle(s, cx, cy, r):
        dx = s.x - cx * s.W
        dy = s.y - cy * s.H
        return np.sqrt(dx * dx + dy * dy) - r * s.H

    def sd_rrect(s, cx, cy, w, h, r, angle=0.0):
        """rotated rounded rect; cx,cy in (W,H) fractions, w,h,r in H fractions, angle in degrees."""
        a = math.radians(angle)
        dx = s.x - cx * s.W
        dy = s.y - cy * s.H
        lx = dx * math.cos(a) + dy * math.sin(a)
        ly = -dx * math.sin(a) + dy * math.cos(a)
        qx = np.abs(lx) - (w / 2 - r) * s.H
        qy = np.abs(ly) - (h / 2 - r) * s.H
        ox = np.maximum(qx, 0); oy = np.maximum(qy, 0)
        return np.sqrt(ox * ox + oy * oy) + np.minimum(np.maximum(qx, qy), 0) - r * s.H, lx, ly

    def cov(s, sd, soft=1.0):
        return np.clip(0.5 - sd / soft, 0, 1).astype(F)

    def blur(s, a, r):
        """triple box blur ~ gaussian sigma ~ r (pixels at 1080p units)."""
        r = max(1, int(r * s.k / 1.7))
        a = a.astype(F)
        for axis in (0, 1):
            for _ in range(3):
                a = _box(a, r, axis)
        return a

    def rim(s, d, width=1.4, soft=1.0):
        w = max(width * s.k, 1.0)
        return np.clip(1 - np.abs(d) / w, 0, 1).astype(F)

    def finish(s, size=None):
        return quantize(s.img if size is None else resize_float(s.img, size))


def resize_float(img, size):
    chans = [np.asarray(Image.fromarray(np.ascontiguousarray(img[..., i])).resize(size, Image.LANCZOS)) for i in range(3)]
    return np.stack(chans, -1).astype(F)


def quantize(img):
    # 0.6 LSB triangular dither against banding
    rng = np.random.default_rng(7)
    n = (rng.random(img.shape[:2], dtype=F) - rng.random(img.shape[:2], dtype=F))[..., None] * F(0.6 / 255)
    out = np.clip(img + n, 0, 1)
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8), 'RGB')


def _box(a, r, axis):
    pad = [(0, 0)] * a.ndim
    pad[axis] = (r + 1, r)
    p = np.pad(a, pad, mode='edge')
    c = np.cumsum(p, axis=axis, dtype=F)
    n = a.shape[axis]
    hi = np.take(c, np.arange(2 * r + 1, 2 * r + 1 + n), axis=axis)
    lo = np.take(c, np.arange(0, n), axis=axis)
    return (hi - lo) / F(2 * r + 1)


# ===========================================================================
# DelayOS wallpapers, round 16. Drawn for DelayOS around its own idea (latency, signals, a game
# controller's precision): a ping graph, a faceted crystal, an orb with an orbit, a halftone field.
# Night = #0B1024..#151D44, accent #4D6BFE / #7C93FF (docs/ko/brand.md).

def rng(seed):
    return np.random.default_rng(seed)


PAL = {
    'dark': dict(bg=[(0, '#0A0F22'), (0.55, '#10173A'), (1, '#151D44')], ink='#4D6BFE', ink2='#7C93FF',
                 hi='#C5CEFF', grid=('#7C93FF', 0.06), glow=0.55, vig=0.35),
    'day': dict(bg=[(0, '#F4F6FD'), (0.6, '#E9EDFB'), (1, '#DDE3F8')], ink='#4D6BFE', ink2='#6F86FF',
                hi='#FFFFFF', grid=('#4D6BFE', 0.07), glow=0.30, vig=0.05),
}


def hgrid(c, step, color, opacity, vertical=True):
    s = step * c.k
    w = max(1.0 * c.k, 1.0)
    ly = np.clip(1 - np.abs(((c.y + s / 2) % s) - s / 2) / w, 0, 1)
    a = np.broadcast_to(ly, (c.H, c.W)).astype(F)
    if vertical:
        lx = np.clip(1 - np.abs(((c.x + s / 2) % s) - s / 2) / w, 0, 1)
        a = np.maximum(a, np.broadcast_to(lx, (c.H, c.W)))
    c.add(a, color, opacity)


# 1. SIGNAL: a calm ping graph across the lower third, with a few spikes, on a faint grid
def signal_curve(u):
    y = 0.66 + 0.018 * np.sin(u * 9.0 + 0.6) + 0.010 * np.sin(u * 23.0 + 1.7)
    for cx, h, w in [(0.18, -0.10, 0.010), (0.205, 0.05, 0.008), (0.47, -0.17, 0.012), (0.495, 0.07, 0.009),
                     (0.71, -0.07, 0.010), (0.86, -0.22, 0.013), (0.885, 0.08, 0.010)]:
        y = y + h * np.exp(-((u - cx) / w) ** 2)
    return y


def wp_signal(c, variant):
    p = PAL[variant]
    c.fill_bg(p['bg'])
    c.glow(0.70, 0.62, 0.55, p['ink'], p['glow'] * 0.55, aspect=2.2)
    hgrid(c, 72, *p['grid'])
    y = c.fn_curve(signal_curve)
    d, cv = c.below(y, soft=1.0)
    # soft fill under the line, fading downwards
    dv = c.y - y                     # vertical distance: the normal one streaks under the steep spikes
    fade = np.exp(-np.maximum(dv, 0) / F(260 * c.k)) * np.clip(dv / F(c.k) + 0.5, 0, 1)
    c.paint(fade, p['ink'], 0.22 if variant == 'dark' else 0.12)
    line = np.exp(-(d / F(2.2 * c.k)) ** 2)
    c.add(c.blur(line, 18), p['ink'], 0.9 if variant == 'dark' else 0.35)
    c.paint(line, p['ink2'] if variant == 'dark' else p['ink'], 1.0)
    # data points at the spike tips
    for u in (0.18, 0.47, 0.71, 0.86):
        v = float(signal_curve(np.array([u]))[0])
        sd = c.sd_circle(u, v, 0.006)
        c.add(c.blur(c.cov(sd, 1), 14), p['ink'], 0.8)
        c.paint(c.cov(sd, 1.2 * c.k), p['hi'])
    c.vignette(p['vig'])


# 2. CRYSTAL: faceted cells (nearest-point cells of a jittered grid), shaded by a diagonal light
def wp_crystal(c, variant):
    p = PAL[variant]
    c.fill_bg(p['bg'])
    r = rng(11)
    cell = 0.16 * c.H
    nx, ny = int(c.W / cell) + 3, int(c.H / cell) + 3
    jx = (r.random((ny, nx)) - 0.5) * 0.8
    jy = (r.random((ny, nx)) - 0.5) * 0.8
    shade = r.random((ny, nx)).astype(F)
    gx = c.x / cell
    gy = c.y / cell
    ix = np.floor(gx).astype(np.int32)
    iy = np.floor(gy).astype(np.int32)
    best = np.full((c.H, c.W), 1e9, F)
    second = np.full((c.H, c.W), 1e9, F)
    sid = np.zeros((c.H, c.W), F)
    cxs = np.zeros((c.H, c.W), F)
    cys = np.zeros((c.H, c.W), F)
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            cx_i = np.clip(ix + ox + 1, 0, nx - 1)
            cy_i = np.clip(iy + oy + 1, 0, ny - 1)
            px = (cx_i - 1).astype(F) + 0.5 + jx[cy_i, cx_i]
            py = (cy_i - 1).astype(F) + 0.5 + jy[cy_i, cx_i]
            dd = (gx - px) ** 2 + (gy - py) ** 2
            closer = dd < best
            second = np.where(closer, best, np.minimum(second, dd))
            best = np.where(closer, dd, best)
            sid = np.where(closer, shade[cy_i, cx_i], sid)
            cxs = np.where(closer, px, cxs)
            cys = np.where(closer, py, cys)
    # light from the top right; cells further from it are darker, plus a per-cell random facet tone
    lu = cxs * cell / c.W
    lv = cys * cell / c.H
    t = np.clip(0.55 * (1 - lu) + 0.45 * lv, 0, 1)[..., None]
    if variant == 'dark':
        base = hexc('#3550D8') * (1 - t) + hexc('#0E1538') * t
        facet = (sid[..., None] - 0.5) * F(0.10)
    else:
        base = hexc('#C9D3FB') * (1 - t) + hexc('#F3F5FD') * t
        facet = (sid[..., None] - 0.5) * F(0.06)
    c.img = np.clip(base + facet, 0, 1).astype(F)
    # thin bright edges where two cells meet
    edge = np.sqrt(second) - np.sqrt(best)
    e = np.clip(1 - edge * cell / F(1.6 * c.k), 0, 1)
    c.add(e, p['hi'], 0.10 if variant == 'dark' else 0.55)
    c.glow(0.88, 0.08, 0.60, p['ink2'], p['glow'] * 0.6, aspect=1.6)
    c.vignette(p['vig'])


# 3. ORBIT (default): a large lit orb low on the right with a thin tilted orbit ring and a few stars
def ellipse_dist(c, cx, cy, a, b, angle):
    t = math.radians(angle)
    dx = c.x - cx * c.W
    dy = c.y - cy * c.H
    lx = dx * math.cos(t) + dy * math.sin(t)
    ly = -dx * math.sin(t) + dy * math.cos(t)
    k = np.sqrt((lx / (a * c.H)) ** 2 + (ly / (b * c.H)) ** 2)
    return (k - 1) * min(a, b) * c.H, ly


def wp_orbit(c, variant):
    p = PAL[variant]
    c.fill_bg(p['bg'])
    if variant == 'dark':
        r = rng(5)
        for _ in range(140):
            u, v = r.random(), r.random() * 0.8
            s = c.sd_circle(u, v, (0.6 + r.random() * 1.2) / 1080)
            c.add(c.cov(s, 1.0 * c.k), '#C5CEFF', 0.25 + 0.5 * r.random())
    cx, cy, R = 0.76, 0.86, 0.46
    c.glow(cx, cy, R * 1.25, p['ink'], p['glow'] * 0.8, aspect=1.0)
    # ring behind the orb
    rd, ly = ellipse_dist(c, cx, cy, R * 2.05, R * 0.38, -16)
    ring = np.clip(1 - np.abs(rd) / F(2.2 * c.k), 0, 1)
    ring = np.maximum(ring, c.blur(ring, 10) * 0.6)
    sd = c.sd_circle(cx, cy, R)
    inside = c.cov(sd, 1.2 * c.k)
    c.add(ring * (ly < 0), p['ink2'], 0.85)
    # orb: lit from the top left
    nx = (c.x - cx * c.W) / (R * c.H)
    ny = (c.y - cy * c.H) / (R * c.H)
    lit = np.clip(-(nx * 0.62 + ny * 0.78), 0, 1)[..., None]
    if variant == 'dark':
        body = hexc('#0F1740') * (1 - lit) + hexc('#4D6BFE') * lit
    else:
        body = hexc('#C2CDFB') * (1 - lit) + hexc('#FFFFFF') * lit
    c.paint(inside, body)
    c.add(c.rim(sd, 1.6) * np.clip(-ny, 0, 1), p['hi'], 0.6)
    # ring in front of the orb
    c.add(ring * (ly >= 0), p['hi'] if variant == 'dark' else p['ink'], 0.9)
    c.vignette(p['vig'])


# 4. HALFTONE: a field of dots that grow towards a soft accent glow
def wp_halftone(c, variant):
    p = PAL[variant]
    c.fill_bg(p['bg'])
    step = 26 * c.k
    gx = np.floor(c.x / step) * step + step / 2
    gy = np.floor(c.y / step) * step + step / 2
    # size field: strongest low-left, falling off diagonally, with a slow wave
    u = gx / c.W
    v = gy / c.H
    f = np.clip(1.15 - np.hypot((u - 0.12) * 1.2, (v - 0.95) * 1.6) + 0.06 * np.sin(u * 11 + v * 7), 0, 1)
    rad = (0.5 + 9.5 * f ** 1.6) * c.k
    dist = np.hypot(c.x - gx, c.y - gy)
    dots = np.clip(rad - dist + 0.5, 0, 1).astype(F)
    col = hexc(p['ink']) * (1 - f[..., None]) + hexc(p['ink2']) * f[..., None]
    c.glow(0.10, 0.95, 0.75, p['ink'], p['glow'] * 0.7, aspect=1.4)
    c.paint(dots * (0.35 + 0.65 * f).astype(F), col)
    c.vignette(p['vig'])


WALLS = {
    # package name: (function, variants, korean name, english name)
    'DelayOrbit': (wp_orbit, ('dark', 'day'), '궤도', 'Orbit'),
    'DelaySignal': (wp_signal, ('dark', 'day'), '시그널', 'Signal'),
    'DelayCrystal': (wp_crystal, ('dark', 'day'), '크리스털', 'Crystal'),
    'DelayHalftone': (wp_halftone, ('dark', 'day'), '하프톤', 'Halftone'),
}
ORDER = list(WALLS)
WIDE = {'DelayOrbit'}     # packages that also ship 16:10 sizes
DEFAULT = 'DelayOrbit'
PICTURES = {'Orbit': (wp_orbit, 'day'), 'Crystal': (wp_crystal, 'dark')}


def render(fn, variant, W, H):
    c = Canvas(W, H)
    fn(c, variant)
    return c.finish()


def save_pkg(root, name, png=False):
    fn, variants, ko, en = WALLS[name]
    pkg = os.path.join(root, 'usr/share/wallpapers', name)
    os.makedirs(pkg, exist_ok=True)
    meta = {"KPlugin": {"Authors": [{"Name": "DelayOS"}], "Id": name, "License": "CC-BY-SA-4.0",
                        "Name": "DelayOS %s" % en, "Name[ko]": "DelayOS %s" % ko}}
    with open(os.path.join(pkg, 'metadata.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(meta, f, ensure_ascii=False, indent=4); f.write('\n')
    # 16:9 and (for the newer packages) 16:10, each family drawn once at 4K and scaled down: Plasma's image
    # wallpaper picks the size closest to the screen, so the decoded texture is never much larger than it
    families = [[(3840, 2160), (2560, 1440), (1920, 1080)]]
    if name in WIDE:
        # 16:10 and the smaller laptop sizes too (Plasma scales the closest one to the screen)
        families = [[(3840, 2160), (2560, 1440), (1920, 1080), (1366, 768)],
                    [(2560, 1600), (1920, 1200), (1280, 800)]]
    for variant in variants:
        # KDE: contents/images = light/default, contents/images_dark = dark-scheme variant
        sub = 'images_dark' if (variant == 'dark' and len(variants) > 1) else 'images'
        d = os.path.join(pkg, 'contents', sub)
        os.makedirs(d, exist_ok=True)
        for sizes in families:
            cv = Canvas(*sizes[0])
            fn(cv, variant)
            for W, H in sizes:
                im = cv.finish(None if W == sizes[0][0] else (W, H))
                if png:
                    im.save(os.path.join(d, '%dx%d.png' % (W, H)), optimize=True)
                else:
                    im.save(os.path.join(d, '%dx%d.jpg' % (W, H)), quality=93, subsampling=0, optimize=True)
            del cv, im
        # 720p screenshot for the wallpaper chooser
        if variant == 'dark':
            render(fn, variant, 1920, 1080).resize((400, 225), Image.LANCZOS).save(os.path.join(pkg, 'contents', 'screenshot.png'))
    print('done', name, flush=True)


def main():
    root = sys.argv[1]
    args = sys.argv[2:]
    if args and args[0] == '--preview':
        os.makedirs(os.path.join(root, 'preview'), exist_ok=True)
        names = args[1:] or ORDER
        for n in names:
            fn, variants, _, _ = WALLS[n]
            for v in variants:
                render(fn, v, 960, 540).save(os.path.join(root, 'preview', '%s-%s.jpg' % (n, v)), quality=92)
            print('preview', n, flush=True)
        return
    if args and args[0] == '--pictures':
        d = os.path.join(root, 'etc/skel/Pictures')   # English default; delay-setlang renames it 사진 for Korean
        os.makedirs(d, exist_ok=True)
        for n, (fn, v) in PICTURES.items():
            render(fn, v, 2560, 1440).save(os.path.join(d, n + '.jpg'), quality=92, subsampling=0, optimize=True)
            print('picture', n, flush=True)
        return
    names = args or ORDER
    for n in names:
        # PNG for the default wallpapers: plasmashell already has the PNG decoder loaded for its icons; a JPEG
        # default loaded libjpeg + the Qt JPEG plugin into it as well (+0.6 MB PSS, measured), for no gain in
        # memory (the image is decoded at the screen size either way)
        save_pkg(root, n, png=(n == DEFAULT))


if __name__ == '__main__':
    main()
