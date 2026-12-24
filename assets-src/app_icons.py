#!/usr/bin/env python3
# 하는 일: DelayOS 앱 아이콘(입체 squircle 타일, draft 7 승인안)과 같은 모양의 일반 도구 아이콘을 픽셀 크기마다 맞춰 그려요.
# 부르는 곳: gen_icons.py (테마 16/24/32/48 + scalable), 직접 실행하면 미리보기 sheet.svg / grid.svg.
"""DelayOS app icons, style v5 (approved draft 7, original artwork): soft 3D objects on rounded squircle tiles.

One light (from the top), one tile shape (squircle 56 on the 64 grid), one shadow recipe, for every icon.
No SVG filters (QtSvg): soft shadows are radial gradients and stacked translucent copies.
Every glyph is chubby: big corner radii, round caps and joins, no sharp points.
Light-emitting parts (screens, LEDs, lit dials) carry a soft glow in their own colour. The glow is drawn only in
the large variant (48 px and up); the small variant (16-32 px) leaves it out so small icons stay crisp.

Usage: python3 v8.py <out-dir>   -> svg/ (48 px and up), svg-small/ (24-32 px), svg-16/ (16 px), sheet.svg, grid.svg
"""
import math, os, sys

OUT = sys.argv[1] if len(sys.argv) > 1 else 'out'
SHADOW = '#0A0F24'
GLOW = True          # False while building the small variant
K = 1.0              # stroke-width factor for the pixel size being built (hinting)
GK = 1.0             # glow strength factor for the pixel size being built
# squircle tile (continuous curve), 4..60
def _squircle(cx=32, cy=32, r=28, e=4.6, pts=128):   # 128 points: smooth at 256 px; the size-hinted ones use 64 (<= 48 px)
    out = []
    for i in range(pts):
        t = 2 * math.pi * i / pts
        c, s = math.cos(t), math.sin(t)
        out.append((cx + r * math.copysign(abs(c) ** (2 / e), c), cy + r * math.copysign(abs(s) ** (2 / e), s)))
    return "M" + "L".join("%.2f %.2f" % p for p in out) + "Z"


SQ = _squircle()
SQ_TINY = _squircle(r=30.5)     # 16 px variant: almost no padding
TINY = False                    # True while building the 16 px variant


def n(v):
    s = ('%.2f' % v).rstrip('0').rstrip('.')
    return '0' if s == '-0' else s


def pc(v):
    """bounding-box fraction as a percentage: nanosvg (native shell) scales only % to the shape, not plain numbers"""
    return n(v * 100) + '%'


def scale_about(s, cx=32, cy=32):
    return 'translate(%s %s) scale(%s) translate(%s %s)' % (n(cx), n(cy), s, n(-cx), n(-cy))


class Icon:
    def __init__(self):
        self.defs, self.k = [], 0

    def _id(self):
        self.k += 1
        return 'q%d' % self.k

    def lin(self, stops, x1=0, y1=0, x2=0, y2=1):
        i = self._id()
        self.defs.append('<linearGradient id="%s" x1="%s" y1="%s" x2="%s" y2="%s">%s</linearGradient>'
                         % (i, pc(x1), pc(y1), pc(x2), pc(y2), self._stops(stops)))
        return 'url(#%s)' % i

    def rad(self, stops, cx=.5, cy=.5, r=.5, fx=None, fy=None):
        i = self._id()
        f = '' if fx is None else ' fx="%s" fy="%s"' % (pc(fx), pc(fy))
        self.defs.append('<radialGradient id="%s" cx="%s" cy="%s" r="%s"%s>%s</radialGradient>'
                         % (i, pc(cx), pc(cy), pc(r), f, self._stops(stops)))
        return 'url(#%s)' % i

    @staticmethod
    def _stops(stops):
        out = []
        for s in stops:
            off, col = s[0], s[1]
            op = s[2] if len(s) > 2 else 1
            out.append('<stop offset="%s" stop-color="%s"%s/>' % (off, col, '' if op == 1 else ' stop-opacity="%s"' % op))
        return ''.join(out)

    # ---- drawing helpers
    def soft(self, cx, cy, rx, ry, op=.38, col=SHADOW):
        """soft contact shadow under an object"""
        if TINY:
            return ''
        return '<ellipse cx="%s" cy="%s" rx="%s" ry="%s" fill="%s"/>' % (
            n(cx), n(cy), n(rx), n(ry), self.rad([(0, col, op), (.55, col, op * .45), (1, col, 0)]))

    def glow(self, cx, cy, rx, ry, col, op=.6):
        """soft light in a part's own colour (large variant only)"""
        if not GLOW:
            return ''
        op, rx, ry = min(1, op * 1.6) * GK, rx * 1.2, ry * 1.2
        return '<ellipse cx="%s" cy="%s" rx="%s" ry="%s" fill="%s"/>' % (
            n(cx), n(cy), n(rx), n(ry), self.rad([(0, col, op), (.4, col, op * .72), (.75, col, op * .25), (1, col, 0)]))


def P(d, fill, extra=''):
    return '<path d="%s" fill="%s"%s/>' % (d, fill, extra)


def RR(x, y, w, h, r, fill, extra=''):
    return '<rect x="%s" y="%s" width="%s" height="%s" rx="%s" fill="%s"%s/>' % (n(x), n(y), n(w), n(h), n(r), fill, extra)


U, GS, TR, PX = 0, 1.0, 28, 64   # hinting state set by build_px: tile units per device pixel (0 = off), glyph scale, tile half-size, pixel size


def snap(v):
    """a glyph coordinate moved onto the nearest device-pixel edge (identity when not hinting)"""
    if not U:
        return v
    return 32 + (round((32 + (v - 32) * GS) / U) * U - 32) / GS


def rimw(w):
    """a rim line at least one device pixel wide (in glyph units)"""
    return max(w, U / GS) if U else w


def rimop(op):
    """rims get a little stronger below 48 px so the 1-pixel line still reads"""
    return op + .12 * min(1, max(0, (48 - PX) / 32)) if U else op


def panel(ic, x0, y0, x1, y1, r, fill, bar=None, bar_fill=None, rim=.18):
    """inner panel (screen inset) snapped to whole pixels, with its own top bar and a >= 1 px rim inside its edge"""
    x0, y0, x1, y1 = snap(x0), snap(y0), snap(x1), snap(y1)
    o = RR(x0, y0, x1 - x0, y1 - y0, r, fill)
    if bar is not None:
        b = snap(bar)
        o += P('M%s %sv%sA%s %s 0 0 1 %s %sh%sA%s %s 0 0 1 %s %sV%sZ' % (
            n(x0), n(b), n(-(b - y0 - r)), n(r), n(r), n(x0 + r), n(y0), n(x1 - x0 - 2 * r), n(r), n(r), n(x1), n(y0 + r), n(b)), bar_fill)
    w = rimw(.8)
    o += RR(x0 + w / 2, y0 + w / 2, x1 - x0 - w, y1 - y0 - w, r - w / 2, 'none',
            ' stroke="#fff" stroke-opacity="%s" stroke-width="%s"' % (n(rimop(rim)), n(w)))
    return o


def CI(cx, cy, r, fill, extra=''):
    return '<circle cx="%s" cy="%s" r="%s" fill="%s"%s/>' % (n(cx), n(cy), n(r), fill, extra)


def ST(d, col, w, extra=""):
    w = n(w * K)                                # hinting: lines get slightly thicker at small sizes
    return ('<path d="%s" fill="none" stroke="%s" stroke-width="%s" stroke-linecap="round" stroke-linejoin="round"%s/>'
            % (d, col, w, extra))


def RS(d, fill, r):
    """filled shape whose corners are rounded by a same-colour round-join stroke"""
    r = n(r * K)
    return ('<path d="%s" fill="%s" stroke="%s" stroke-width="%s" stroke-linejoin="round"/>' % (d, fill, fill, r))


def up(markup, dy):
    return '<g transform="translate(0 %s)">%s</g>' % (n(dy), markup)


def star_d(cx, cy, ro, ri, k=5):
    pts = []
    for i in range(k * 2):
        r = ro if i % 2 == 0 else ri
        a = i * math.pi / k - math.pi / 2
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return 'M' + 'L'.join('%s %s' % (n(x), n(y)) for x, y in pts) + 'Z'


def gear_d(cx, cy, ro, ri, teeth, top, root):
    pts, step = [], 2 * math.pi / teeth
    for i in range(teeth):
        a = i * step - math.pi / 2
        for da, r in ((-root / 2, ri), (-top / 2, ro), (top / 2, ro), (root / 2, ri)):
            pts.append((cx + r * math.cos(a + da * step), cy + r * math.sin(a + da * step)))
    return 'M' + 'L'.join('%s %s' % (n(x), n(y)) for x, y in pts) + 'Z'


# --------------------------------------------------------------------------- tile
def tile(ic, top, bottom, light=False):
    if TINY:                                    # 16 px: the tile fills the box, flat light, no drop shadow
        sq = SQ_TINY
        base = ic.lin([(0, top[0]), (.5, top[1]), (1, top[2])], 0, 0, 1, 1) if bottom is None else ic.lin([(0, top), (1, bottom)])
        rim = ic.lin([(0, '#fff', .55), (.5, '#fff', 0)])
        return '\n'.join([P(sq, base), '<path d="%s" fill="none" stroke="%s" stroke-width="1.2" transform="%s"/>' % (sq, rim, scale_about(.98)),
                          '<path d="%s" fill="none" stroke="%s" stroke-opacity=".25" stroke-width="1"/>' % (sq, SHADOW)])
    if bottom is None:                          # three-colour diagonal tile
        base = ic.lin([(0, top[0]), (.5, top[1]), (1, top[2])], 0, 0, 1, 1)
    else:
        base = ic.lin([(0, top), (1, bottom)])
    sheen = ic.rad([(0, '#fff', .34 if not light else .7), (1, '#fff', 0)], .28, .02, .78)
    shade = ic.lin([(0, '#000', 0), (.55, '#000', 0), (1, '#000', .16 if not light else .06)])
    gloss = ic.lin([(0, "#fff", .30 if not light else .55), (.42, "#fff", .07), (.6, "#fff", 0)])
    b = rimop(0)                                # 0 .. .12: the light rim reads at small sizes
    rim = ic.lin([(0, '#fff', (.65 + b * 1.5) if not light else 1), (.35, '#fff', .12 + b), (.75, '#fff', b / 2), (1, '#000', .14)])
    out = []
    for dy, s, op in ((1.0, 1.0, .10), (1.8, 1.012, .07), (2.8, 1.026, .05), (3.8, 1.04, .03)):   # drop shadow
        out.append('<path d="%s" fill="%s" opacity="%s" transform="translate(0 %s) %s"/>' % (SQ, SHADOW, op, dy, scale_about(s)))
    out.append(P(SQ, base))
    out.append(P(SQ, sheen))
    out.append(P(SQ, shade))
    # glossy cap: the top of the tile, fading out before the middle
    out.append(P(SQ, gloss))
    # specular sheen: a soft oblique streak of light near the top-left corner
    spec = ic.rad([(0, '#fff', .34 if not light else .8), (.5, '#fff', .1), (1, '#fff', 0)])
    out.append('<ellipse cx="21" cy="14.5" rx="16" ry="5.2" transform="rotate(-24 21 14.5)" fill="%s"/>' % spec)
    # light rim just inside the edge: at least one device pixel wide, the outermost pixel ring of the tile
    rw = max(.9, U) if U else .9
    out.append('<path d="%s" fill="none" stroke="%s" stroke-width="%s" transform="%s"/>'
               % (SQ, rim, n(rw), scale_about(round((TR - rw / 2) / TR, 4) if U else .984)))
    out.append('<path d="%s" fill="none" stroke="%s" stroke-opacity=".24" stroke-width="%s"/>'
               % (SQ, SHADOW, n(max(.6, .75 * U) if U else .6)))   # edge on light backgrounds
    return '\n'.join(out)


def svg(ic, body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="64" height="64">\n'
            '<defs>%s</defs>\n%s\n</svg>\n' % (''.join(ic.defs), body))


# --------------------------------------------------------------------------- shared object materials
def paper(ic):
    return ic.lin([(0, '#FFFFFF'), (1, '#E6EBF5')])


def plastic(ic, a='#FFFFFF', b='#D3DBEC'):
    return ic.lin([(0, a), (1, b)])


def hilite(ic, d, w=1.1, op=.9):
    """thin bright line on an object's top edge"""
    if TINY:
        return ''
    return ST(d, '#fff', w, ' stroke-opacity="%s"' % op)


# --------------------------------------------------------------------------- icons
ICONS = []


def icon(key, label, name, top, bottom, light=False):
    def wrap(fn):
        ICONS.append((key, label, name, top, bottom, light, fn))
        return fn
    return wrap


@icon('files', 'Files', 'delayos-files', '#3EDCC8', '#0B8796')
def _files(ic):
    o = ic.soft(32, 47.5, 18, 3.2)
    back = ('M15.5 22.5a5 5 0 0 1 5-5h6.8a4 4 0 0 1 3 1.3l1.6 1.8a4 4 0 0 0 3 1.3h9.6a5 5 0 0 1 5 5V42a4 4 0 0 1-4 4H19.5'
            'a4 4 0 0 1-4-4Z')
    o += up(P(back, '#064F58', ' opacity=".4"'), 1.2)
    o += P(back, ic.lin([(0, '#FFC23D'), (1, '#E0870C')]))                          # back: deep amber
    o += ic.glow(32, 27, 15, 9, '#FFF4D6', .75)                                     # light from inside the folder
    o += RR(20, 22.5, 24, 15, 2.5, paper(ic), ' transform="rotate(-4 32 30)"')
    o += RR(21.5, 24.5, 22, 15, 2.5, ic.lin([(0, '#FFFFFF'), (1, '#EEF3F8')]), ' transform="rotate(3 32 30)"')
    front = 'M14.8 31a4.5 4.5 0 0 1 4.5-4.6h25.4a4.5 4.5 0 0 1 4.5 4.8l-.8 10.8a4.5 4.5 0 0 1-4.5 4.2H20.1a4.5 4.5 0 0 1-4.5-4.2Z'
    o += up(P(front, '#8A4A00', ' opacity=".35"'), 1)
    o += P(front, ic.lin([(0, '#FFE58C'), (.5, '#FFD04F'), (1, '#F5A91E')]))       # front: warm yellow
    o += hilite(ic, 'M19.5 27.4h25', 1, .95)
    return o


@icon('store', 'Store', 'delayos-store', "#7792FF", "#2F47DC")
def _store(ic):
    # a wide shopping bag (wider than tall) with two rope handles, front and back
    o = ic.soft(32, 49, 19, 3)
    o += ST('M25.5 26v-4a6.5 6.5 0 0 1 13 0v4', '#0F3E8A', 2.4, ' stroke-opacity=".6"')         # back handle
    body = 'M16.5 25h31l-1.6 18.6a4.4 4.4 0 0 1-4.4 4H22.5a4.4 4.4 0 0 1-4.4-4Z'
    o += up(RS(body, '#0E3A86', 2.4), 1.3).replace('<path ', '<path opacity=".35" ')
    o += RS(body, plastic(ic, '#FFFFFF', '#D6E4F8'), 2.4)
    o += RS('M16.5 25h31l-.35 4H16.85Z', ic.lin([(0, '#FFB547'), (1, '#F28C16')]), 2.4)   # folded rim band
    o += hilite(ic, 'M18 24.4h28', .9, .7)
    o += CI(25.5, 32.8, 1.5, '#8EA2C8') + CI(38.5, 32.8, 1.5, '#8EA2C8')
    o += ST('M25.5 32.8v-4.3a6.5 6.5 0 0 1 13 0v4.3', ic.lin([(0, '#3E6BEA'), (1, '#1C3FA6')]), 2.6)  # front handle
    o += ic.glow(32, 40.5, 8, 6, '#FFD27A', .55)
    o += RS(star_d(32, 40.6, 4.4, 2.1), ic.lin([(0, '#FFD877'), (1, '#F29A1C')]), 1.6)       # chubby star sticker
    return o


@icon('notepad', 'Notepad', 'delayos-notepad', "#FFE680", "#F0B00C")
def _notepad(ic):
    o = ic.glow(32, 31, 23, 21, '#FFF6D8', .6)                                       # warm lamp light behind the pad
    o += ic.soft(32, 49.5, 15, 2.8)
    o += RR(19.5, 18.5, 27, 30.5, 4.5, '#C98A1F', ' opacity=".55"')                # pages under
    o += RR(18, 17, 27, 30.5, 4.5, ic.lin([(0, '#FFFFFF'), (1, '#F3EEE3')]))
    o += ST('M23 29.5h17M23 34.5h17M23 39.5h10', '#C9D2E6', 1.8)
    band = 'M18 21.5a4.5 4.5 0 0 1 4.5-4.5h18a4.5 4.5 0 0 1 4.5 4.5V24H18Z'
    o += P(band, ic.lin([(0, '#4F6BF5'), (1, '#2D44C4')]))
    o += hilite(ic, 'M22.5 18.1h18', .9, .55)
    for x in (23, 28.5, 34, 39.5):                                                # chubby rings
        o += RR(x - 1.3, 13.6, 2.6, 7, 1.3, ic.lin([(0, '#FFFFFF'), (1, '#AEB8CE')]))
    # round-tipped crayon pencil, lying across the page
    pen = ('<g transform="rotate(38 41 37)">'
           + RR(37.6, 25.5, 6.8, 19, 3.4, ic.lin([(0, '#7DD8FF'), (1, '#1E8FD6')], 0, 0, 1, 0))
           + RR(37.6, 25.5, 6.8, 4.2, 2.1, '#EEF2F8')
           + P('M37.6 42.5h6.8l-2.5 5.2a1 1 0 0 1-1.8 0Z', '#F6DDB8', ' stroke="#F6DDB8" stroke-width="1.4" stroke-linejoin="round"')
           + CI(41, 47.6, 1, '#3A3F52')
           + '</g>')
    o += pen
    return o


@icon('calculator', 'Calculator', 'delayos-calculator', "#FFB066", "#EE6418")
def _calc(ic):
    if TINY:                                   # 16 px: body, lit display, four big keys
        o = RR(18, 13, 28, 38, 7, "#FFFFFF") + RR(22, 17, 20, 9, 3, "#22305A")
        for x, y, c in ((22, 30, "#C9D0DF"), (33, 30, "#C9D0DF"), (22, 39.5, "#C9D0DF"), (33, 39.5, "#3550E6")):
            o += RR(x, y, 9, 7.5, 2.5, c)
        return o
    o = ic.soft(32, 50, 14, 2.8, .5)
    o += RR(19, 15.5, 26, 35, 6, '#8C95AB')                                          # thickness
    o += RR(19, 14, 26, 35, 6, ic.lin([(0, '#FFFFFF'), (1, '#D5DBE8')]))
    o += hilite(ic, 'M25 15.1h14', 1, .9)
    o += RR(22.5, 17.5, 19, 8.5, 3, ic.lin([(0, '#22305A'), (1, '#33467C')]))
    o += ic.glow(35.5, 21.8, 9, 4.2, '#5FD8FF', .55)                                 # lit display
    o += ST('M33 21.8h5.5', '#8EE6FF', 4, ' stroke-opacity=".3"') if GLOW else ''
    o += ST('M33 21.8h5.5', '#B8F1FF', 1.8)
    key = ic.lin([(0, '#FFFFFF'), (1, '#C9D0DF')])
    for r in range(3):
        for c in range(3):
            if c == 2 and r > 0:
                continue
            x, y = 22.5 + c * 6.7, 29 + r * 6.3
            o += RR(x, y + .7, 5.4, 4.8, 2, '#9AA3B8') + RR(x, y, 5.4, 4.8, 2, key)
    eq = ic.lin([(0, '#86A2FF'), (1, '#3550E6')])
    o += RR(35.9, 36, 5.6, 11.1, 2.2, '#1E2F9A') + RR(35.9, 35.3, 5.6, 11.1, 2.2, eq)
    o += ST('M37.6 39.6h2.2M37.6 42h2.2', '#fff', 1)
    return o


@icon('settings', 'Settings', 'delayos-settings', "#A7B0C4", "#3E4659")
def _settings(ic):
    # silver gear on a steel tile, with a lit DelayOS-blue core
    o = ic.soft(32, 49, 16, 3.2, .55)
    g = gear_d(32, 31, 16.2, 12.4, 8, .40, .62)
    o += '<path d="%s" fill="#141824" stroke="#141824" stroke-width="3" stroke-linejoin="round" opacity=".7" transform="translate(0 1.8)"/>' % g
    face = ic.lin([(0, "#FFFFFF"), (.55, "#E2E7F2"), (1, "#A9B3C9")], 0, 0, .4, 1)
    o += '<path d="%s" fill="%s" stroke="%s" stroke-width="3" stroke-linejoin="round"/>' % (g, face, face)
    o += hilite(ic, "M27.6 15.6h8.8", .9, .9)
    o += CI(32, 31, 8.6, ic.lin([(0, "#2A3042"), (1, "#5A6580")]))                  # recessed ring
    o += ic.glow(32, 31, 9, 9, '#6F8DFF', .7)
    o += CI(32, 31, 5, ic.rad([(0, '#E9EEFF'), (.4, '#86A0FF'), (1, '#2F49E0')]) if GLOW else ic.lin([(0, '#86A0FF'), (1, '#2F49E0')]))
    o += '<path d="M24.6 26.4a8.6 8.6 0 0 1 14.8 0" fill="none" stroke="#7C8BB5" stroke-opacity=".35" stroke-width="1"/>'
    return o


@icon('taskmanager', 'Task Manager', 'delayos-taskmanager', "#8A7BFF", "#3826C8")
def _task(ic):
    o = panel(ic, 14, 15, 50, 48, 7, '#FFFFFF" opacity=".07', rim=.16)
    o += ic.soft(32, 44.5, 15, 2, .55)
    cols = ((19, 35, ('#9DF3FF', '#1BB0DE')), (28.5, 27, ("#FFE48A", "#F2A30F")), (38, 20, ('#A6F7C2', '#1FB463')))
    for x, y, (a, b) in cols:                                                         # bars light the panel
        o += ic.glow(x + 3.5, (y + 43.5) / 2, 7.5, (43.5 - y) / 2 + 5, b, .5)
    for x, y, (a, b) in cols:
        o += RR(x, y, 7, 43.5 - y, 3.5, ic.lin([(0, a), (1, b)]))
        o += '<ellipse cx="%s" cy="%s" rx="2.2" ry="1.3" fill="#fff" opacity=".55"/>' % (n(x + 3.5), n(y + 2.6))
    return o


@icon('android', 'Android apps', 'delayos-android', "#6EE68E", "#13964B")
def _android(ic):
    o = ic.glow(32, 31, 17, 23, '#EFFFF3', .55)                                      # screen light around the phone
    o += ic.soft(32, 50, 12, 2.6, .45)
    o += RR(20.5, 14, 23, 36.5, 6.5, '#0C1E14', ' opacity=".35" transform="translate(0 1.2)"')
    o += RR(20.5, 13, 23, 36.5, 6.5, ic.lin([(0, '#33405F'), (1, '#121829')]))
    o += RR(21, 13.5, 22, 35.5, 6, 'none', ' stroke="#fff" stroke-opacity=".22" stroke-width=".8"')
    o += RR(23, 17, 18, 28.5, 3.6, ic.lin([(0, '#F3FFF7'), (1, '#C7F2D6')]))
    apps = (('#7FA3FF', '#3F5FEA'), ('#FFD36E', '#F29A1C'), ('#B79BFF', '#7347E6'), ('#5FE3D0', '#119C9A'))
    for i, (a, b) in enumerate(apps):
        x, y = 25.2 + (i % 2) * 7.4, 20 + (i // 2) * 7.4
        o += RR(x, y, 6.2, 6.2, 2.2, ic.lin([(0, a), (1, b)]))
    o += RR(28, 41.3, 8, 1.8, .9, '#33405F', ' opacity=".35"')
    o += CI(32, 15.2, .8, '#55617F')
    return o


@icon('terminal', 'Terminal', 'delayos-terminal', '#30374B', '#0C0F17')
def _terminal(ic):
    if TINY:                                   # 16 px: just a big prompt on the dark tile
        return (ST("M18 23l8 7.5-8 7.5", "#7FE3FF", 4.4) + ST("M30.5 39h12", "#EEF2FF", 4.4))
    o = ic.soft(32, 48, 18, 2.6, .6)
    o += panel(ic, 13, 16, 51, 47, 6.5, ic.lin([(0, '#4E5B84'), (1, '#2A3352')]), 24, ic.lin([(0, '#5E6C94'), (1, '#46527A')]))
    for x in (18.5, 22.5, 26.5):
        o += CI(x, 20, 1.25, '#9AA6C8')
    o += ic.glow(26, 34, 13, 8, '#4FC8F5', .3)                                       # screen glow
    o += ST('M19.5 29.5l5.5 4.3-5.5 4.3', '#7FE3FF', 6, ' stroke-opacity=".18"') if GLOW else ''
    o += ST('M19.5 29.5l5.5 4.3-5.5 4.3', ic.lin([(0, '#B5F1FF'), (1, '#4FC8F5')]), 2.8)
    o += ST('M28.5 39h8.5', '#EEF2FF', 2.8)
    return o


@icon('capture', 'Capture', 'delayos-snip', "#D69CFF", "#8E3FE6")
def _capture(ic):
    if TINY:                                   # 16 px: heavy corners and a lens
        return (ST("M15 26v-5a6 6 0 0 1 6-6h5M38 15h5a6 6 0 0 1 6 6v5M49 38v5a6 6 0 0 1-6 6h-5M26 49h-5a6 6 0 0 1-6-6v-5", "#FFFFFF", 5)
                + CI(32, 32, 8.5, "#1E2438") + CI(32, 32, 5, "#4D6BFE"))
    corners = 'M16 26v-4.5a5.5 5.5 0 0 1 5.5-5.5H26M38 16h4.5a5.5 5.5 0 0 1 5.5 5.5V26M48 38v4.5a5.5 5.5 0 0 1-5.5 5.5H38M26 48h-4.5a5.5 5.5 0 0 1-5.5-5.5V38'
    o = ST(corners, '#8E2214', 3.8, ' stroke-opacity=".3" transform="translate(0 1.1)"')
    o += ST(corners, ic.lin([(0, '#FFFFFF'), (1, '#FFE3DA')]), 3.8)
    o += ic.glow(32, 32, 15, 15, '#FFE6DA', .6)                                      # flash halo
    o += ic.soft(32, 42.5, 10, 2, .4)
    o += CI(32, 32.8, 9.2, '#6E1A10', ' opacity=".3"')
    o += CI(32, 32, 9.2, ic.lin([(0, '#3B4667'), (1, '#151A2C')]))
    o += CI(32, 32, 6, ic.rad([(0, '#A9C0FF'), (.55, '#4D6BFE'), (1, '#1C2A8A')], .42, .38, .7))
    o += CI(32, 32, 2.4, '#0F1530', ' opacity=".7"')
    o += '<ellipse cx="29.6" cy="29.3" rx="1.9" ry="1.3" fill="#fff" opacity=".85"/>'
    o += '<path d="M24.3 30a8 8 0 0 1 4-5.6" fill="none" stroke="#fff" stroke-opacity=".35" stroke-width="1" stroke-linecap="round"/>'
    return o


@icon('drivers', 'Drivers', 'delayos-drivers', "#EBA673", "#8E4321")
def _drivers(ic):
    o = ic.soft(32, 45, 19, 2.6, .45)
    gold = ic.lin([(0, '#FFFFFF'), (1, '#AEB8CC')])                                 # silver legs on the copper tile
    for x in (21.3, 26.6, 31.9 - 0.0, 37.2, 42.5):
        o += RR(x - 1.4, 16.8, 2.8, 7, 1.4, gold) + RR(x - 1.4, 40.2, 2.8, 7, 1.4, gold)
    o += RR(14.5, 23.5, 35, 19.5, 6, '#060A18', ' opacity=".55" transform="translate(0 1.6)"')
    o += RR(14.5, 22.5, 35, 19.5, 6, ic.lin([(0, '#3C4870'), (1, '#171D35')]))
    o += hilite(ic, 'M20.5 23.6h23', .9, .3)
    o += RR(24.5, 27.2, 15, 10, 3.2, ic.lin([(0, '#F2F5FC'), (1, '#AAB5D0')]))
    o += ic.glow(32, 32.2, 9.5, 5.5, '#7E97FF', .6)                                 # lit core
    o += RR(28.3, 30.2, 7.4, 4, 2, ic.lin([(0, '#A9BAFF'), (1, '#3550E6')]) if GLOW else ic.lin([(0, '#7E97FF'), (1, '#3550E6')]))
    o += CI(19, 27, 1.1, '#fff', ' opacity=".35"')
    o += ic.glow(44.8, 27, 3.4, 3.4, '#5CFFA8', .8)                                  # status LED
    o += CI(44.8, 27, 1.15, '#6BFFB2')
    return o


@icon('appsupport', 'App support', 'delayos-welcome', ("#FFC85A", "#3ED6A0", "#4C7DFF"), None)
def _appsupport(ic):
    if TINY:                                   # 16 px: four solid coloured tiles
        return "".join(RR(x, y, 13, 13, 4.2, c) for x, y, c in ((17, 17, "#FFFFFF"), (34, 17, "#14A257"), (17, 34, "#F08A12"), (34, 34, "#3550E6")))
    o = ic.glow(32, 32, 21, 21, '#FFFFFF', .4)
    o += ic.soft(32, 48.5, 17, 2.6, .35)
    # four white app tiles, each with a coloured light: the four kinds of apps this PC can run
    tiles = ((17.5, 17.5, '#6F93FF', '#2F52E6'), (34.5, 17.5, '#6FEA94', '#14A257'),
             (17.5, 34.5, '#FFC95C', '#F08A12'), (34.5, 34.5, '#C2A4FF', '#7146E6'))
    for x, y, a, b in tiles:
        o += RR(x, y + 1.1, 12, 12, 4, '#0B3E5E', ' opacity=".35"')
        o += RR(x, y, 12, 12, 4, plastic(ic, '#FFFFFF', '#DDE5F2'))
        o += ic.glow(x + 6, y + 6, 4.5, 4.5, a, .7)
        o += CI(x + 6, y + 6, 3, ic.lin([(0, a), (1, b)]))
    return o


@icon('delaystrap', 'DelayStrap', 'delayos-delaystrap', "#FF7B66", "#D82A35")
def _delaystrap(ic):
    # a chubby launch rocket (game launcher), tilted up-right, with a lit flame
    o = ic.soft(30, 50, 16, 2.6, .4)
    body = 'M32 11.5c6.2 3.8 9.5 10.8 9.5 18.5v8.5a3 3 0 0 1-3 3h-13a3 3 0 0 1-3-3V30c0-7.7 3.3-14.7 9.5-18.5Z'
    finl = 'M22.5 31.5l-4.8 5.2a3 3 0 0 0-.8 2V44a1.5 1.5 0 0 0 2.4 1.2l3.2-2.4Z'
    finr = 'M41.5 31.5l4.8 5.2a3 3 0 0 1 .8 2V44a1.5 1.5 0 0 1-2.4 1.2l-3.2-2.4Z'
    flame = 'M27.5 44.5h9c0 4.8-2.2 8.3-4.5 10.5-2.3-2.2-4.5-5.7-4.5-10.5Z'
    fin = ic.lin([(0, '#7E98FF'), (1, '#2F49D6')])
    r = ''
    r += ic.glow(32, 49, 8, 9, '#FFD166', .9)
    r += RS(flame, ic.lin([(0, '#FFF6C2'), (.45, '#FFC233'), (1, '#FF7A1A')]), 1.5)
    r += RR(26.5, 40.5, 11, 4, 2, ic.lin([(0, '#B8C0D4'), (1, '#6E7891')]))
    r += RS(finl, fin, 1.6) + RS(finr, fin, 1.6)
    r += up(P(body, '#7A0F1C', ' opacity=".35"'), 1.2)
    r += P(body, ic.lin([(0, '#FFFFFF'), (.6, '#EEF1F8'), (1, '#C9D0E0')], 0, 0, 1, 0))
    r += CI(32, 26, 4.8, ic.lin([(0, '#C9D0E0'), (1, '#8E98B2')]))
    r += CI(32, 26, 3.5, ic.lin([(0, '#7FA6FF'), (1, '#2340C8')]))
    r += '<ellipse cx="30.9" cy="24.9" rx="1.4" ry="1" fill="#fff" opacity=".85"/>'
    r += RS('M27.6 17.5c1.3-2.2 2.8-4 4.4-5.3 1.6 1.3 3.1 3.1 4.4 5.3Z', ic.lin([(0, '#FF8A73'), (1, '#E03A3F')]), 1.4)  # red nose
    o += '<g transform="translate(1.6 -1.2) rotate(38 32 33) translate(32 33) scale(.9) translate(-32 -33)">%s</g>' % r
    return o


@icon('winapp', 'Windows VM app', 'delayos-winapp', "#7A8DFF", "#302394")
def _winapp(ic):
    # Two overlapping windows and a cursor. Keep the silhouette clear in the 16 px taskbar.
    o = ic.soft(32, 49, 19, 3, .38)
    o += RR(13, 15, 31, 25, 5, '#17145B', ' opacity=".45" transform="translate(0 1)"')
    o += RR(13, 15, 31, 25, 5, ic.lin([(0, '#B6FFFF'), (1, '#24C7F1')]))
    o += RR(16, 21, 25, 16, 2, '#2552A8')
    o += RR(21, 22, 30, 25, 5, '#151454', ' opacity=".48" transform="translate(0 1.4)"')
    o += RR(21, 22, 30, 25, 5, paper(ic))
    o += RR(24, 28, 24, 16, 2, ic.lin([(0, '#3944B8'), (1, '#191454')]))
    if PX >= 24:
        for x in (25.5, 29):
            o += CI(x, 25, 1, '#4860CC')
    o += P('M30 31L45 37L39 39L43 45L39 47L35 41L31 46Z', '#142258', ' opacity=".65" transform="translate(0 1)"')
    o += P('M30 31L45 37L39 39L43 45L39 47L35 41L31 46Z', '#FFFFFF')
    return o


@icon('delayengine', 'Delay Engine', 'delayos-winengine', "#63E6FF", "#1590D6")
def _engine(ic):
    o = ic.glow(32, 32, 25, 20, '#D3D6FF', .5)                                       # backlit window
    o += ic.soft(32, 48.5, 18, 2.8, .4)
    o += RR(14, 18, 36, 28.5, 6.5, '#1A1870', ' opacity=".45" transform="translate(0 1.5)"')
    o += RR(14, 17, 36, 28.5, 6.5, paper(ic))
    o += P('M14 25v-1.5a6.5 6.5 0 0 1 6.5-6.5h23a6.5 6.5 0 0 1 6.5 6.5V25Z', ic.lin([(0, '#8C96FF'), (1, '#4C55EA')]))
    o += hilite(ic, 'M20.5 18.1h23', .9, .6)
    for x in (19.5, 23.3):
        o += CI(x, 21, 1.15, '#fff', ' opacity=".8"')
    o += ic.glow(32.5, 34.5, 8, 6.5, '#8C96FF', .35)
    tri = 'M29 29.8v9.4l8-4.7Z'
    o += RS(tri, ic.lin([(0, '#8C96FF'), (1, '#3B3FD6')]), 3)
    return o


@icon('gamecontrols', 'Game controls', 'delayos-gamecontrols', "#FF6F9B", "#C21D5C")
def _game(ic):
    o = ic.soft(32, 47, 18, 2.8, .45)
    pad = ('M23.5 21.5h17a8.5 8.5 0 0 1 8.3 6.7l1.9 9a5.2 5.2 0 0 1-9 4.5L38.5 38h-13l-3.2 3.7a5.2 5.2 0 0 1-9-4.5l1.9-9'
           'a8.5 8.5 0 0 1 8.3-6.7Z')
    o += up(P(pad, '#24106E', ' opacity=".45"'), 1.6)
    o += P(pad, ic.lin([(0, '#FFFFFF'), (1, '#D9D3F2')]))
    o += hilite(ic, 'M24 22.6h16', .9, .9)
    o += ST('M23.5 26.7v6.6M20.2 30h6.6', '#3A3F5C', 2.8)
    for cx, cy, c in ((39.7, 27.6, '#5FE4FF'), (44, 31.9, '#B08CFF'), (35.4, 31.9, '#FFC24D'), (39.7, 36.2, '#5FF09A')):
        o += ic.glow(cx, cy, 4, 4, c, .75)                                            # lit buttons
    o += CI(39.7, 27.6, 2.1, ic.lin([(0, '#7FE9FF'), (1, '#1BA6D8')]))
    o += CI(44, 31.9, 2.1, ic.lin([(0, '#C3A8FF'), (1, '#7445E8')]))
    o += CI(35.4, 31.9, 2.1, ic.lin([(0, '#FFD36E'), (1, '#F29A1C')]))
    o += CI(39.7, 36.2, 2.1, ic.lin([(0, '#8CF0A8'), (1, '#1FA65A')]))
    return o


@icon('installer', 'Installer', 'delayos-installer', "#2A93B5", "#0C3A58")
def _installer(ic):
    o = ic.soft(32, 48.5, 17, 2.6, .45)
    tray = 'M16 36a4 4 0 0 1 4-4h4.5l3 4h9l3-4H44a4 4 0 0 1 4 4v6.5a4.5 4.5 0 0 1-4.5 4.5h-23a4.5 4.5 0 0 1-4.5-4.5Z'
    o += up(P(tray, '#0E1A6E', ' opacity=".45"'), 1.4)
    o += RS(tray, ic.lin([(0, '#FFFFFF'), (1, '#C9D3EE')]), 1.5)
    o += ic.glow(42.5, 42, 3.4, 3.4, '#5CFFA8', .8)
    o += CI(42.5, 42, 1.2, '#6BFFB2' if GLOW else '#3FD68A')
    o += ic.glow(32, 24, 11, 13, '#E6ECFF', .55)                                     # the arrow shines
    arrow = 'M28.6 14.5h6.8a1 1 0 0 1 1 1v8.5h4.1a1 1 0 0 1 .7 1.7l-8.5 8.5a1 1 0 0 1-1.4 0l-8.5-8.5a1 1 0 0 1 .7-1.7h4.1v-8.5a1 1 0 0 1 1-1Z'
    o += up(RS(arrow, '#0E1A6E', 2.2), 1.3).replace('<path ', '<path opacity=".4" ')
    o += RS(arrow, ic.lin([(0, '#FFFFFF'), (1, '#DDE5FF')]), 2.2)
    return o


@icon('macapps', 'Mac apps', 'delayos-macapps', "#C4EE5C", "#4FA51C")
def _mac(ic):
    if TINY:                                   # 16 px: dark app, white app with a green check
        return (RR(14, 14, 16, 16, 5, "#2A3148") + RR(30, 30, 20, 20, 6, "#FFFFFF")
                + ST("M35.5 40.5l3.8 3.8 6.6-7", "#16994A", 3.6) + ST("M32 21.5h5a4 4 0 0 1 4 4v1.5", "#FFFFFF", 3.4))
    # a dark Mac app window, a chunky arrow, and the white app that runs here, with a green check
    o = ic.soft(32, 50, 18, 2.4, .3)
    o += "<g transform=\"translate(1.2 1)\">"
    o += RR(13.5, 16.2, 17, 15, 4.6, '#22400A', ' opacity=".35"')
    o += RR(13.5, 15, 17, 15, 4.6, ic.lin([(0, '#5A6480'), (1, '#1E2438')]))          # the Mac app (no logo)
    o += RR(15.2, 16, 13.6, 4.4, 2.2, '#fff', ' opacity=".18"')
    for x in (17.4, 20.4, 23.4):
        o += CI(x, 18.6, .95, '#C9D0E0')
    o += RR(17, 23.5, 10, 2.2, 1.1, '#C9D0E0', ' opacity=".55"')
    arrow = 'M30 20.5h6.5a5.5 5.5 0 0 1 5.5 5.5v4'
    o += ST(arrow, '#22400A', 3.6, ' stroke-opacity=".3" transform="translate(0 1)"')
    o += ST(arrow + 'M37.6 26.6l4.4 4.4 4.4-4.4', '#FFFFFF', 3.6)
    o += RR(31.5, 34.7, 19, 16, 5, '#22400A', ' opacity=".35"')
    o += RR(31.5, 33.5, 19, 16, 5, plastic(ic, '#FFFFFF', '#DCE6EE'))                # the Linux version
    o += hilite(ic, 'M36 34.6h10', .9, .9)
    o += ic.glow(41, 41.5, 7, 6, '#5CE38A', .55)
    o += ST('M36.4 41.6l3.2 3.2 6.2-6.6', ic.lin([(0, '#4CD97B'), (1, '#16994A')]), 3)
    o += "</g>"
    return o


# --------------------------------------------------------------------------- generic utility icons (same style)
@icon('activity', 'Activity monitor', 'delayos-activity-monitor', '#3A4A7A', '#111833')
def _activity(ic):
    o = panel(ic, 13.5, 16, 50.5, 47, 6.5, '#FFFFFF" opacity=".07', rim=.16)
    o += ST('M18 39.5h28M18 33h28M18 26.5h28', '#fff', .8, ' stroke-opacity=".12"')
    line = 'M18 37.5l6-3.5 4.5 2.5 5.5-11 5 7 6.5-5.5'
    o += ic.glow(32, 31, 15, 8, '#4DF0A0', .45)
    o += ST(line, '#4DF0A0', 4.2, ' stroke-opacity=".25"') if GLOW else ''
    o += ST(line, ic.lin([(0, '#B8FFD6'), (1, '#2BD07E')], 0, 0, 1, 0), 2.4)
    o += CI(45.5, 27, 2.2, '#E9FFF2')
    return o


@icon('archive', 'Archive', 'delayos-archive', '#8FC8FF', '#2C6FD6')
def _archive(ic):
    o = ic.soft(32, 49, 17, 3)
    o += RR(15.5, 23.5, 33, 24.5, 4.5, '#173E80', ' opacity=".35"')
    o += RR(15.5, 22, 33, 24.5, 4.5, ic.lin([(0, '#F2C98F'), (1, '#C98E4E')]))           # kraft box
    o += RR(13.5, 16, 37, 9, 4, ic.lin([(0, '#FBDDAF'), (1, '#DDA462')]))                # lid
    o += hilite(ic, 'M18 16.9h28', .9, .8)
    o += RR(28.5, 16, 7, 30.5, 2, ic.lin([(0, '#5B6478'), (1, '#2E3446')]))              # zipper band
    for y in (19, 23, 27, 31, 35):
        o += RR(29.6, y, 4.8, 1.8, .9, '#D9DEEA')
    o += RR(29, 38, 6, 6.5, 2, ic.lin([(0, '#FFFFFF'), (1, '#B9C2D6')]))                 # pull tab
    return o


@icon('clock', 'Clock', 'delayos-clock', '#FF8C7A', '#D8443A')
def _clock(ic):
    o = ic.soft(32, 49.5, 15, 2.8, .45)
    o += CI(32, 32.8, 16, '#7A1E16', ' opacity=".35"')
    o += CI(32, 31.5, 16, ic.lin([(0, '#FFFFFF'), (1, '#D9DFEB')]))
    o += CI(32, 31.5, 13, ic.lin([(0, '#F4F7FC'), (1, '#FFFFFF')]))
    for k in range(12):
        a = k * math.pi / 6
        r0, r1 = (9.8, 11.6) if k % 3 else (9, 11.6)
        o += ST('M%s %sL%s %s' % (n(32 + r0 * math.sin(a)), n(31.5 - r0 * math.cos(a)), n(32 + r1 * math.sin(a)), n(31.5 - r1 * math.cos(a))),
                '#9AA3B8' if k % 3 else '#3A4155', 1.2 if k % 3 else 1.6)
    o += ST('M32 31.5V23.5', '#2A3042', 2.4) + ST('M32 31.5l6 3.5', '#2A3042', 2.4)
    o += ST('M32 31.5L26 39', '#E8473A', 1.2)
    o += CI(32, 31.5, 1.9, '#E8473A')
    return o


@icon('disks', 'Disks', 'delayos-disks', '#B4BED2', '#525C76')
def _disks(ic):
    o = ic.soft(32, 49, 17, 3, .5)
    o += RR(14, 20.5, 36, 27, 6, '#1E2436', ' opacity=".4"')
    o += RR(14, 19, 36, 27, 6, ic.lin([(0, '#FFFFFF'), (1, '#CDD4E3')]))                 # drive body
    o += hilite(ic, 'M20 20.1h24', .9, .9)
    o += CI(28, 32.5, 9.5, ic.lin([(0, '#DDE3EF'), (1, '#B5BED2')]))
    o += P('M28 32.5V23a9.5 9.5 0 0 1 9.2 7.1Z', ic.lin([(0, '#7DA2FF'), (1, '#2F55E0')]))     # used space
    o += P('M28 32.5l9.2-2.4a9.5 9.5 0 0 1-3.1 9.6Z', ic.lin([(0, '#FFC66B'), (1, '#F08A16')]))
    o += CI(28, 32.5, 2.4, '#FFFFFF')
    o += ic.glow(44, 40.5, 3, 3, '#4DF08A', .7)
    o += CI(44, 40.5, 1.6, '#3BE07A')
    return o


@icon('emoji', 'Emoji', 'delayos-emoji', '#B9A3FF', '#5B3FD6')
def _emoji(ic):
    o = ic.soft(32, 49.5, 15, 2.8, .45)
    o += CI(32, 33, 16, '#2A1A6E', ' opacity=".35"')
    o += ic.glow(32, 31.5, 17, 17, '#FFE48A', .4)
    o += CI(32, 31.5, 16, ic.rad([(0, '#FFF3B0'), (.6, '#FFD54A'), (1, '#F2A818')], .4, .3, .75))
    o += '<ellipse cx="26.5" cy="28" rx="2.1" ry="2.9" fill="#4A2E0C"/><ellipse cx="37.5" cy="28" rx="2.1" ry="2.9" fill="#4A2E0C"/>'
    o += P('M23.5 34.5a8.5 8.5 0 0 0 17 0Z', '#4A2E0C', ' stroke="#4A2E0C" stroke-width="1.6" stroke-linejoin="round"')
    o += P('M27.5 38.6a6 6 0 0 0 9 0 5 5 0 0 0-9 0Z', '#FF7A8A')
    o += '<ellipse cx="26" cy="20.5" rx="6" ry="3" fill="#fff" opacity=".45" transform="rotate(-20 26 20.5)"/>'
    return o


@icon('info', 'System info', 'delayos-info', '#6FB7FF', '#1F5FD0')
def _info(ic):
    o = ic.soft(32, 49.5, 15, 2.8, .45)
    o += RR(17, 18.5, 30, 30, 8, '#0E2F7A', ' opacity=".35"')
    o += RR(17, 17, 30, 30, 8, ic.lin([(0, '#FFFFFF'), (1, '#D6E0F2')]))                 # chip
    for x in (22, 28, 34, 40):
        o += RR(x - 1, 12.5, 2.4, 5, 1.2, '#E9EEF8') + RR(x - 1, 46.5, 2.4, 5, 1.2, '#B9C4DA')
    o += ic.glow(32, 32, 9, 9, '#5B8DFF', .6)
    o += CI(32, 32, 9, ic.lin([(0, '#6E93FF'), (1, '#2D4FD6')]))
    o += CI(32, 27.8, 1.8, '#FFFFFF') + RR(30.4, 30.6, 3.2, 7.8, 1.6, '#FFFFFF')
    return o


@icon('mediaplayer', 'Media player', 'delayos-media-player', '#FF7A8A', '#C8243F')
def _mediaplayer(ic):
    o = ic.soft(32, 49, 18, 2.8, .45)
    o += RR(12.5, 18.5, 39, 28, 6, '#5C0A1C', ' opacity=".35"')
    o += RR(12.5, 17, 39, 28, 6, ic.lin([(0, '#2E3448'), (1, '#121624')]))              # screen
    o += RR(14, 18.4, 36, 4, 2, '#fff', ' opacity=".1"')
    o += ic.glow(33, 31, 9, 8, '#FFFFFF', .45)
    o += RS('M28.5 24.5v13l11-6.5Z', ic.lin([(0, '#FFFFFF'), (1, '#E3E8F4')]), 2.6)
    o += RR(17, 41, 30, 1.8, .9, '#fff', ' opacity=".25"') + RR(17, 41, 12, 1.8, .9, '#FF6B7E')
    return o


@icon('netmon', 'Network monitor', 'delayos-network-monitor', '#5EE0C9', '#0E8C7E')
def _netmon(ic):
    o = panel(ic, 13.5, 16, 50.5, 47, 6.5, '#0A2E2A" opacity=".35', rim=.16)
    o += ic.glow(25, 31.5, 6, 11, '#8CF5FF', .45) + ic.glow(39, 31.5, 6, 11, '#FFD27A', .45)
    o += ST('M25 41V23.5M19.5 29l5.5-5.5 5.5 5.5', ic.lin([(0, '#D6FBFF'), (1, '#4CD8F0')]), 3.2)   # upload
    o += ST('M39 22v17.5M33.5 34l5.5 5.5 5.5-5.5', ic.lin([(0, '#FFE9B0'), (1, '#F5A623')]), 3.2)  # download
    return o


@icon('pdf', 'PDF reader', 'delayos-pdf-reader', '#FF8B6B', '#D63A2A')
def _pdf(ic):
    o = ic.soft(32, 50, 14, 2.8, .45)
    page = 'M19 17a4 4 0 0 1 4-4h12.5l9.5 9.5V46a4 4 0 0 1-4 4H23a4 4 0 0 1-4-4Z'
    o += up(P(page, '#6A140C', ' opacity=".35"'), 1.3)
    o += P(page, paper(ic))
    o += P('M35.5 13v6a3.5 3.5 0 0 0 3.5 3.5h6Z', ic.lin([(0, '#E6EBF5'), (1, '#BFC8DA')]))
    o += ST('M24 28h13M24 32.5h16', '#C9D2E6', 1.8)
    o += RR(22.5, 37, 19, 8.5, 3, ic.lin([(0, '#FF6B5A'), (1, '#D72E1E')]))             # red band
    o += ST('M26 41.2h12', '#fff', 1.6, ' stroke-opacity=".85"')
    return o


@icon('photos', 'Photos', 'delayos-photos', '#7AD3FF', '#1C86D6')
def _photos(ic):
    o = ic.soft(32, 49, 18, 2.8, .45)
    o += RR(13.5, 18.5, 37, 29, 5.5, '#0B3E6E', ' opacity=".35"')
    o += RR(13.5, 17, 37, 29, 5.5, ic.lin([(0, '#FFFFFF'), (1, '#E1E8F4')]))            # print
    o += RR(17, 20.5, 30, 20, 3, ic.lin([(0, '#8FD9FF'), (1, '#CFEFFF')]))                # sky
    o += ic.glow(40, 26, 4.5, 4.5, '#FFE27A', .7)
    o += CI(40, 26, 3, ic.lin([(0, '#FFE98F'), (1, '#F7B21C')]))
    o += RS('M17 40.5l8.5-10 6 7 4-4.5 11.5 7.5Z', ic.lin([(0, '#5BD68A'), (1, '#1E9A52')]), 1.4)
    return o


@icon('ping', 'Ping monitor', 'delayos-ping-monitor', '#7BE8A8', '#159A5C')
def _ping(ic):
    o = ic.soft(32, 49.5, 15, 2.8, .45)
    o += CI(32, 33, 16, '#0A3D22', ' opacity=".35"')
    o += CI(32, 31.5, 16, ic.lin([(0, '#22304A'), (1, '#0F1626')]))                     # radar face
    o += '<circle cx="32" cy="31.5" r="10.5" fill="none" stroke="#5CF0A0" stroke-opacity=".3" stroke-width="1"/>'
    o += '<circle cx="32" cy="31.5" r="5.5" fill="none" stroke="#5CF0A0" stroke-opacity=".3" stroke-width="1"/>'
    o += P('M32 31.5V16a15.5 15.5 0 0 1 13.4 7.7Z', ic.lin([(0, '#5CF0A0', .55), (1, '#5CF0A0', 0)], 0, 0, 1, 1))
    o += ST('M32 31.5L45 24', '#9CFFC8', 1.6)
    o += ic.glow(39, 37, 3.5, 3.5, '#5CF0A0', .8)
    o += CI(39, 37, 2, '#C8FFE0')
    return o


@icon('rules', 'Process rules', 'delayos-process-rules', '#FFC06B', '#E07A12')
def _rules(ic):
    o = ic.soft(32, 50, 14, 2.8, .45)
    o += RR(18.5, 17.5, 27, 32, 5, '#7A3A06', ' opacity=".35"')
    o += RR(18.5, 16, 27, 32, 5, paper(ic))                                                # clipboard sheet
    o += RR(25.5, 12.5, 13, 6.5, 3, ic.lin([(0, '#6E7890'), (1, '#3A4156')]))              # clip
    for i, y in enumerate((25, 32, 39)):
        o += RR(22.5, y - 2.3, 4.6, 4.6, 1.5, '#3FBF6E' if i < 2 else '#C9D2E6')
        if i < 2:
            o += ST('M23.6 %sl1.1 1.1 2-2.2' % n(y), '#fff', 1.1)
        o += ST('M30 %sh11' % n(y), '#C9D2E6', 1.8)
    return o


@icon('weather', 'Weather', 'delayos-weather', '#7CC8FF', '#2C7FE0')
def _weather(ic):
    o = ic.glow(26, 25, 11, 11, '#FFE27A', .6)
    o += CI(26, 25, 8.5, ic.rad([(0, '#FFF3B0'), (.6, '#FFD54A'), (1, '#F5A51A')], .4, .35, .7))     # sun
    cloud = 'M22 46a7 7 0 0 1-.6-14 9.5 9.5 0 0 1 18.3-2.4A7.6 7.6 0 1 1 41.5 46Z'
    o += ic.soft(33, 48.5, 15, 2.4, .35)
    o += up(P(cloud, '#0E3F80', ' opacity=".3"'), 1.3)
    o += P(cloud, ic.lin([(0, '#FFFFFF'), (1, '#DCE6F5')]))
    o += hilite(ic, 'M27 31.5a8 8 0 0 1 10-3', .9, .8)
    return o



ADJ = {"delayengine": scale_about(.92), "installer": "translate(0 1.2)", "store": "translate(0 -.6)"}

def inner(s):
    return s.split('\n', 1)[1].rsplit('</svg>', 1)[0]


def place(s, x, y, size, tag):
    body = inner(s).replace('id="', 'id="%s' % tag).replace('url(#', 'url(#%s' % tag)
    return '<svg x="%s" y="%s" width="%s" height="%s" viewBox="0 0 64 64">%s</svg>' % (n(x), n(y), size, size, body)


def grid(svgs):
    """mock app grid (Start's pinned apps) in a dark and a light panel"""
    cols, cw, ch, s = 6, 112, 96, 48
    pw, ph = 40 + cols * cw, 70 + 3 * ch + 20
    W, H = pw * 2 + 90, ph + 60
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="Adwaita Sans">' % (W, H),
           '<defs><linearGradient id="wp" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#2B3A8C"/>'
           '<stop offset=".5" stop-color="#5A6FD8"/><stop offset="1" stop-color="#9FB0F2"/></linearGradient></defs>',
           '<rect width="%d" height="%d" fill="url(#wp)"/>' % (W, H)]
    for pi, (bg, fg, sub, title) in enumerate((('#1E2130', '#E9ECF5', '#9BA2B8', 'Pinned (dark mode)'),
                                               ('#F7F8FB', '#1D2030', '#6A7088', 'Pinned (light mode)'))):
        x0, y0 = 30 + pi * (pw + 30), 30
        out.append('<rect x="%d" y="%d" width="%d" height="%d" rx="26" fill="#000" opacity=".18" transform="translate(0 6)"/>' % (x0, y0, pw, ph))
        out.append('<rect x="%d" y="%d" width="%d" height="%d" rx="26" fill="%s" fill-opacity=".96"/>' % (x0, y0, pw, ph, bg))
        out.append('<text x="%d" y="%d" font-size="16" font-weight="bold" fill="%s">%s</text>' % (x0 + 28, y0 + 42, fg, title))
        for i, (it, sv) in enumerate(svgs):
            r, c = divmod(i, cols)
            cx = x0 + 20 + c * cw + cw / 2
            cy = y0 + 66 + r * ch
            out.append(place(sv, cx - s / 2, cy, s, 'g%d%d' % (pi, i)))
            out.append('<text x="%s" y="%s" font-size="12.5" text-anchor="middle" fill="%s">%s</text>' % (n(cx), n(cy + s + 18), fg, it[1]))
    out.append('</svg>')
    return '\n'.join(out)




# --------------------------------------------------------------------------- one design, hinted per pixel size
SIZES = (16, 22, 24, 32, 48, 64, 96, 128, 256)
HIDPI = ((16, 2), (24, 1.25), (24, 1.5), (24, 2), (32, 1.25), (32, 1.5), (32, 2))   # (logical size, scale)


def build_px(item, px):
    """The same design at every size. Only hinting changes with the pixel size:
    - the tile margin is a whole number of pixels, so the tile's edges sit on the pixel grid;
    - the glyph is scaled with the tile, so its optical size relative to the tile never changes;
    - lines get up to 25 % thicker below 32 px; the glow is kept, a little softer below 32 px."""
    global SQ, K, GK, GLOW, TINY, U, GS, TR, PX
    key, label, name, top, bottom, light, fn = item
    m = max(1, round(4 * px / 64))                 # tile margin in whole pixels
    r = 32 - m * 64 / px                           # tile half-size in 64-grid units
    SQ, GLOW, TINY = _squircle(r=r, pts=64 if px <= 48 else 128), True, False
    U, GS, TR, PX = 64 / px, round(r / 28, 4), r, px
    K = 1 + max(0, 32 - px) / 16 * .25
    GK = .75 if px < 24 else (.88 if px < 32 else 1)
    ic = Icon()
    t = tile(ic, top, bottom, light)
    g = fn(ic)
    if key in ADJ:
        g = '<g transform="%s">%s</g>' % (ADJ[key], g)
    g = '<g transform="%s">%s</g>' % (scale_about(round(r / 28, 4)), g)
    out = svg(ic, t + '\n' + g)
    SQ, K, GK = _squircle(), 1.0, 1.0
    U, GS, TR, PX = 0, 1.0, 28, 64
    return out


def sheet7():
    """each icon in one row at every size, then its HiDPI renders; left half on dark, right half on light"""
    gap, lab = 22, 150
    row_w = lab + sum(SIZES) + gap * len(SIZES) + 30 + sum(round(s * k) for s, k in HIDPI) + gap * len(HIDPI)
    row_h = 256 + 44
    half = len(ICONS) // 2
    W, H = row_w * 2 + 40, 70 + half * row_h + 20
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="Adwaita Sans">' % (W, H),
           '<rect width="%d" height="%d" fill="#0E1016"/>' % (W, 70),
           '<text x="30" y="30" font-size="20" fill="#EEF1FF">DelayOS app icons - DRAFT 7: one design at every size, hinted per pixel size (real pixels, no scaling)</text>',
           '<text x="30" y="56" font-size="14" fill="#AEB4C8">16 22 24 32 48 64 96 128 256 px  |  HiDPI: 16@200%, 24@125%/150%/200%, 32@125%/150%/200%</text>']
    for side, (bg, fg) in enumerate((('#1B1C21', '#C9CCD6'), ('#F2F3F6', '#3A3D48'))):
        x0 = side * (row_w + 40)
        out.append('<rect x="%d" y="70" width="%d" height="%d" fill="%s"/>' % (x0, row_w + 40 * side, H - 70, bg))
        for j in range(half):
            i = side * half + j
            it = ICONS[i]
            y0 = 70 + 14 + j * row_h
            out.append('<text x="%d" y="%d" font-size="15" fill="%s">%s</text>' % (x0 + 24, y0 + 136, fg, it[1]))
            x = x0 + lab
            for s in SIZES:
                out.append(place(build_px(it, s), x, y0 + 256 - s, s, 'p%d_%d' % (i, s)))
                out.append('<text x="%d" y="%d" font-size="11" text-anchor="middle" fill="%s">%d</text>' % (x + s // 2, y0 + 256 + 18, fg, s))
                x += s + gap
            x += 30
            for s, k in HIDPI:
                px = round(s * k)
                out.append(place(build_px(it, px), x, y0 + 256 - px, px, 'h%d_%d' % (i, px)))
                out.append('<text x="%d" y="%d" font-size="11" text-anchor="middle" fill="%s">%d@%d%%</text>' % (x + px // 2, y0 + 256 + 18, fg, s, k * 100))
                x += px + gap
    out.append('</svg>')
    return '\n'.join(out)


if __name__ == '__main__':
    for px in sorted(set(SIZES) | {round(s * k) for s, k in HIDPI}):
        d = os.path.join(OUT, 'px', str(px))
        os.makedirs(d, exist_ok=True)
        for it in ICONS:
            with open(os.path.join(d, it[2] + '.svg'), 'w') as f:
                f.write(build_px(it, px))
    with open(os.path.join(OUT, 'sheet.svg'), 'w') as f:
        f.write(sheet7())
    with open(os.path.join(OUT, 'grid.svg'), 'w') as f:
        f.write(grid([(it, build_px(it, 48)) for it in ICONS]))
    print('icons:', len(ICONS))


def by_size(px):
    """{icon name: svg} for one pixel size (64 = the scalable master)"""
    return {it[2]: build_px(it, px) for it in ICONS}
