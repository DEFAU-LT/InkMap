"""Builds dist/Interface/InkMap/InkCover.swf (and swf/src/InkCoverArt.as): the blank note's cover, shown
while the phrase is asked for: a watercolour blot of ink in the middle with the title on it, a ribbon of
small handwriting unwinding beneath it, and trails of footsteps round the edges.

The ink and the writing are painted here (numpy / cairo) and put into the swf as bitmaps, on a 1500 x
1060 design page centred on (750, 530):
  blot   - the blot coming, as a flipbook: drops land and splash, the ink soaks out along the paper's
           fibres (travel times by fast marching over a fibrous speed field), wet and dark at first,
           drying into the painted blot. FLIP_N frames at half size, FLIP_FPS a second, then the dry
           blot (also at half size). Its origin is the middle of the page
  dry    - the dry blot at full size, faded in over the flipbook's last frame (and out again before the
           flipbook plays backwards, when the cover goes)
  title  - "The INK MAP" in pale ink, origin likewise
  w0..wN - the ribbon of writing, cut by how far along it each letter is, so the clips can be shown one
           after another and the ribbon seems to be written
The footsteps are drawn by InkCover.as from the table written to InkCoverArt.as.

Needs numpy, opencv, cairocffi, scikit-fmm, and the Cardo and Cinzel fonts (Google Fonts, OFL) installed. Builds on any machine with them; the
built swf is kept in dist so the mod's build does not need them.

python -I tools/cover/make_cover.py <repo root>
"""
import math
import os
import random
import struct
import sys
import zlib

import cairocffi as cairo
import cv2
import numpy as np
import skfmm

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "ribbons"))
from make_ribbons import Bits, premultiplied_argb, rect, sbits, shape_tag, tag  # noqa: E402

W, H = 1500, 1060
CX, CY = W / 2, H / 2
PAPER = np.array([0.93, 0.87, 0.76], np.float32)  # about the note's paper, to work out the overlay
WINE = (0.42, 0.04, 0.07)
INK = (0x5A / 255, 0x26 / 255, 0x16 / 255)  # InkDraw.INK: the map's own ink
PALE = (0.97, 0.91, 0.82)
PIECES = 28  # the ribbon of writing, in this many parts
FLIP_FPS = 15
FLIP_DUR = 2.4  # seconds of the blot coming
FLIP_N = int(FLIP_DUR * FLIP_FPS)  # half-size frames; then the dry blot


# ---- the blot -----------------------------------------------------------------------------------------
def fbm(h, w, base, octs, seed, gain=0.5):
    rng = np.random.default_rng(seed)
    out = np.zeros((h, w), np.float32)
    amp, tot, s = 1.0, 0.0, base
    for _ in range(octs):
        g = rng.standard_normal((max(2, h // s + 2), max(2, w // s + 2))).astype(np.float32)
        out += amp * cv2.resize(g, (w, h), interpolation=cv2.INTER_CUBIC)
        tot += amp
        amp *= gain
        s = max(1, s // 2)
    return out / tot


def blot_density(seed=31, made_at=360):
    # the shape depends on where it is painted: painted where it was liked, then moved to the middle
    h, w = H, W
    cx, cy, ax, ay = W / 2, made_at, 330, 215
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    wx = fbm(h, w, 160, 5, seed) * 70
    wy = fbm(h, w, 160, 5, seed + 1) * 55
    X = (x + wx - cx) / ax
    Y = (y + wy - cy) / ay
    field = 1 - np.sqrt(X * X + Y * Y)
    rng = np.random.default_rng(seed + 9)
    for _ in range(6):
        a = rng.uniform(0, 6.28)
        d = rng.uniform(0.7, 1.0)
        lx, ly = cx + np.cos(a) * ax * d, cy + np.sin(a) * ay * d
        r = rng.uniform(0.18, 0.32)
        field = np.maximum(field, (r - np.sqrt(((x + wx - lx) / ax) ** 2 + ((y + wy - ly) / ay) ** 2)) * 1.2)
    field += fbm(h, w, 40, 4, seed + 2) * 0.06 + fbm(h, w, 12, 2, seed + 3) * 0.015
    mask = (field > 0).astype(np.uint8)
    for _ in range(22):  # drops thrown off the edge
        a = rng.uniform(0, 6.28)
        d = rng.uniform(1.04, 1.35)
        px, py = int(cx + np.cos(a) * ax * d), int(cy + np.sin(a) * ay * d)
        cv2.circle(mask, (px, py), int(max(1, rng.gamma(1.2, 2.2))), 1, -1, cv2.LINE_AA)
    mask = (cv2.GaussianBlur(mask.astype(np.float32), (0, 0), 0.8) > 0.5).astype(np.uint8)
    d = cv2.distanceTransform(mask, cv2.DIST_L2, 5)
    dens = 0.55 + 0.22 * fbm(h, w, 90, 4, seed + 4) + 0.10 * fbm(h, w, 25, 3, seed + 5)
    dens += 0.45 * np.exp(-d / 3.0) + 0.18 * np.exp(-d / 14)  # pigment dries heavier at the rim
    b = fbm(h, w, 70, 5, seed + 6) + fbm(h, w, 15, 2, seed + 7) * 0.25
    bloom = ((b > 0.32) & (d > 18)).astype(np.uint8)  # paler pools with their own dark frill
    bd = cv2.distanceTransform(bloom, cv2.DIST_L2, 5)
    dens -= bloom * (0.12 * (1 - np.exp(-bd / 10)))
    dens += bloom * (0.25 * np.exp(-bd / 2.5))
    do = cv2.distanceTransform((1 - mask).astype(np.uint8), cv2.DIST_L2, 5)
    halo = np.exp(-do / 3.5) * 0.06 * (1 + 0.6 * fbm(h, w, 8, 2, seed + 8))
    gran = 1 + 0.12 * fbm(h, w, 3, 2, seed + 10)
    a = np.clip(mask * dens * gran, 0, 1.15) + halo * (1 - mask)
    a = np.clip(a, 0, 1.2).astype(np.float32)
    return cv2.warpAffine(a, np.float32([[1, 0, 0], [0, 1, CY - made_at]]), (W, H))


def blot_rgba():
    # what the paper would look like under the ink, then as a colour and an opacity laid over the paper
    a = blot_density()[..., None]
    trans = np.power(np.array(WINE, np.float32), a * 1.35)  # deeper where denser
    out = PAPER * trans
    alpha = np.clip((1 - (out / PAPER).mean(axis=2, keepdims=True)) * 1.25, 0, 1)
    col = np.where(alpha > 1e-3, (out - PAPER * (1 - alpha)) / np.maximum(alpha, 1e-3), 0)
    col = np.clip(col, 0, 1)
    rgba = np.concatenate([col, alpha], axis=2)
    return (rgba * 255 + 0.5).astype(np.uint8)


# ---- the blot coming: drops, splashes, the ink soaking out ---------------------------------------------
def arrival_times(Af):
    """When the ink reaches each point (seconds), and where the drops land: (x, y, r, when)."""
    S = 2
    h, w = H // S, W // S
    mask = (Af > 0.02).astype(np.uint8)
    mk = cv2.resize(mask, (w, h), interpolation=cv2.INTER_NEAREST)
    n, lab, stats, cent = cv2.connectedComponentsWithStats(mk)
    main = 1 + np.argmax(stats[1:, cv2.CC_STAT_AREA])
    body = (lab == main).astype(np.uint8)
    # paper fibres: the ink runs faster along some, slower across others
    fib = np.zeros((h, w), np.float32)
    for k, ang in enumerate([0, 35, 80, 120, 160]):
        nz = fbm(h, w, 6, 3, 40 + k)
        rot = cv2.getRotationMatrix2D((7, 7), ang, 1)
        line = np.zeros((15, 15), np.float32)
        line[7, :] = 1
        line = cv2.warpAffine(line, rot, (15, 15))
        line /= line.sum()
        fib += np.abs(cv2.filter2D(nz, -1, line))
    fib = (fib - fib.min()) / (fib.max() - fib.min())
    speed = 0.25 + 0.75 * (0.55 * fib + 0.45 * (fbm(h, w, 40, 4, 77) * 0.5 + 0.5))
    speed = np.where(mk > 0, speed, 0.03).astype(np.float64)
    # where the drops land: the middle of the biggest part first, then the widest parts left
    unc = body.copy()
    src = []
    for _ in range(7):
        dd = cv2.distanceTransform(unc, cv2.DIST_L2, 5)
        y, x = np.unravel_index(np.argmax(dd), dd.shape)
        r = dd[y, x]
        src.append((x, y, r))
        cv2.circle(unc, (int(x), int(y)), int(r * 1.05), 0, -1)
    lands = [0.0, 0.32, 0.5, 0.66, 0.8, 0.95, 1.1]
    R = random.Random(5)
    T = np.full((h, w), 99.0)
    for (x, y, r), land in zip(src, lands):
        phi = np.ones((h, w))
        phi[int(y), int(x)] = -1
        tt = np.asarray(np.ma.filled(skfmm.travel_time(phi, speed, dx=1.0), 1e9))
        reach = r * 0.55  # the drop's own puddle comes at once; then it wicks out, slowing
        s = np.maximum(0, tt - reach / 0.8)
        T = np.minimum(T, land + 0.06 * np.clip(tt / (reach / 0.8), 0, 1) + (s / r) ** 1.35 * 0.55)
    for k in range(1, n):  # the drops thrown clear: when the ink nearest them lands
        if k == main:
            continue
        x, y = cent[k]
        near = min(zip(src, lands), key=lambda p: (p[0][0] - x) ** 2 + (p[0][1] - y) ** 2)
        T[lab == k] = near[1] + 0.05 + R.uniform(0, 0.08)
    T = cv2.resize(T.astype(np.float32), (W, H), interpolation=cv2.INTER_LINEAR)
    # where there is no ink it never comes (clamping all of it to 2 s made the last frames a faint wash over the page)
    return np.where(Af > 0, np.minimum(T, 2.0), 99.0).astype(np.float32), [(x * S, y * S, r * S, l) for (x, y, r), l in zip(src, lands)]


def blot_frames():
    """FLIP_N frames of the blot coming (full size here; halved when stored), then the dry blot."""
    rgba = blot_rgba().astype(np.float32) / 255
    Af, Cf = rgba[..., 3], rgba[..., :3]
    T, src = arrival_times(Af)
    R = random.Random(11)
    specks = []  # splashes: specks and short streaks thrown out where each drop hits
    for x, y, r, land in src:
        for _ in range(int(6 + r / 12)):
            a = R.uniform(0, 6.28)
            dist = r * R.uniform(0.75, 1.5)
            sz = R.gammavariate(1.3, 1.6) + 0.8
            specks.append((x + math.cos(a) * dist, y + math.sin(a) * dist, a, sz, R.uniform(1.2, 2.6), land + 0.02 + dist / r * 0.03))
    spk = np.zeros((H, W), np.float32)
    spT = np.full((H, W), 99.0, np.float32)
    for x, y, a, sz, el, t0 in specks:
        box = ((float(x), float(y)), (sz * 2 * el, sz * 2), math.degrees(a))
        cv2.ellipse(spk, box, 1.0, -1, cv2.LINE_AA)
        tmp = np.zeros((H, W), np.uint8)
        cv2.ellipse(tmp, ((float(x), float(y)), (sz * 2 * el + 2, sz * 2 + 2), math.degrees(a)), 1, -1)
        spT[tmp > 0] = np.minimum(spT[tmp > 0], t0)
    spkA = np.clip(spk * 0.9, 0, 1) * (Af < 0.05)
    speckC = np.array(WINE, np.float32) * 0.8
    wetC = np.array(WINE, np.float32) * 0.15

    def frame(t):
        cov = np.clip((t - T) / 0.018, 0, 1)
        wet = np.exp(-np.maximum(0, t - T) / 0.55) * cov
        A = (Af * (1 - wet) + np.minimum(1, Af * 1.1 + 0.12) * wet) * cov
        C = Cf * (1 - wet[..., None]) + (Cf * 0.5 + wetC) * wet[..., None]
        for x, y, r, land in src:  # gloss: a soft light on a puddle just landed
            u = t - land
            if 0 < u < 0.6:
                g = np.zeros((H, W), np.float32)
                cv2.ellipse(g, ((float(x - r * 0.25), float(y - r * 0.3)), (float(r * 0.7), float(r * 0.35)), -20), 1.0, -1, cv2.LINE_AA)
                g = cv2.GaussianBlur(g, (0, 0), r * 0.12) * (1 - u / 0.6) * 0.22 * cov
                A2 = A + g * (1 - A)
                C = (C * (A * (1 - g))[..., None] + g[..., None]) / np.maximum(A2, 1e-4)[..., None]
                A = A2
        sa = spkA * np.clip((t - spT) / 0.04, 0, 1)
        A2 = A + sa * (1 - A)
        C = (C * (A * (1 - sa))[..., None] + speckC * sa[..., None]) / np.maximum(A2, 1e-4)[..., None]
        out = np.concatenate([np.clip(C, 0, 1), np.clip(A2, 0, 1)[..., None]], axis=2)
        return (out * 255 + 0.5).astype(np.uint8)

    return [frame(i / FLIP_FPS) for i in range(FLIP_N)] + [frame(60.0)]


# ---- text, painted with cairo -------------------------------------------------------------------------
def surface():
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, W, H)
    return s, cairo.Context(s)


def to_rgba(s):
    a = np.ndarray((H, W, 4), np.uint8, buffer=s.get_data()).copy()  # B G R A, premultiplied
    al = a[..., 3:4].astype(np.float32)
    rgb = np.where(al > 0, a[..., [2, 1, 0]].astype(np.float32) * 255 / np.maximum(al, 1), 0)
    return np.concatenate([np.clip(rgb, 0, 255), al], axis=2).astype(np.uint8)


def title_rgba():
    R = random.Random(4)
    s, c = surface()

    def ctext(t, x, y, size, font="Cardo", slant=cairo.FONT_SLANT_ITALIC, a=0.95, spacing=0):
        c.select_font_face(font, slant, cairo.FONT_WEIGHT_NORMAL)
        c.set_font_size(size)
        tw = c.text_extents(t)[4] + spacing * (len(t) - 1)
        xx = x - tw / 2
        for ch in t:
            c.save()
            c.translate(xx, y + R.uniform(-0.7, 0.7))
            c.rotate(R.uniform(-0.02, 0.02))
            c.move_to(0, 0)
            c.set_source_rgba(*PALE, a)
            c.show_text(ch)
            c.restore()
            xx += c.text_extents(ch)[4] + spacing

    ctext("The", CX, CY - 62, 40)
    ctext("INK MAP", CX, CY + 14, 86, font="Cinzel", slant=cairo.FONT_SLANT_NORMAL, spacing=5)
    c.set_source_rgba(*PALE, 0.7)
    c.set_line_width(1.3)
    for sg in (1, -1):
        c.move_to(CX + sg * 40, CY + 44)
        c.curve_to(CX + sg * 110, CY + 36, CX + sg * 150, CY + 54, CX + sg * 210, CY + 42)
        c.stroke()
    c.arc(CX, CY + 44, 3, 0, 7)
    c.fill()
    return to_rgba(s)


LATIN = ("per montes et flumina iter nostrum scribitur · atramentum vigilat et omnia videt · quis ambulat hic, "
         "quis transit, quis redit · vestigia in charta servantur · calamus non dormit · nox et nix et via · "
         "omnis gradus memoratur, omnis porta, omnis domus · qui legit, iter videt; qui scribit, iter servat · ")


def ribbon_pieces():
    """The ribbon of writing: one winding line that opens into a broad band. Returns PIECES images,
    each holding the letters written in that part of the way along it."""
    R = random.Random(4)
    for _ in range(9000):  # the same random draws as the picture that was chosen
        R.random()
    lines = 9
    N = 2400

    def spine(t):
        if t < 0.35:
            u = t / 0.35
            return (150 + u * 260 + 40 * math.sin(u * 9), 520 + u * 300 + 35 * math.cos(u * 7))
        u = (t - 0.35) / 0.65
        return (410 + u * 1000, 820 + 60 * math.sin(u * 3.1) - u * u * 230)

    def width(t):
        if t < 0.33:
            return 0
        u = (t - 0.33) / 0.67
        return 170 * math.sin(min(1, u * 1.25) * math.pi * 0.5) ** 0.8 * (1 - u ** 4 * 0.6) * (0.75 + 0.25 * math.cos(u * 6.5))

    P = [spine(i / N) for i in range(N + 1)]
    xs = [p[0] for p in P]
    off = W / 2 - (min(xs) + max(xs)) / 2
    P = [(x + off, y) for x, y in P]
    dy = (H - 70) - max(p[1] for p in P)
    P = [(x, y + dy - 60) for x, y in P]

    surfs = [surface() for _ in range(PIECES)]
    for _, c in surfs:
        c.select_font_face("Cardo", cairo.FONT_SLANT_ITALIC, cairo.FONT_WEIGHT_NORMAL)

    def offset_line(f):
        pts = []
        for i in range(N + 1):
            a = P[max(0, i - 1)]
            b = P[min(N, i + 1)]
            dx, dyy = b[0] - a[0], b[1] - a[1]
            L = math.hypot(dx, dyy) or 1
            o = f * width(i / N)
            pts.append((P[i][0] - dyy / L * o, P[i][1] + dx / L * o))
        return pts

    def write(pts, size, alpha, f):
        meas = surfs[0][1]
        meas.set_font_size(size)
        acc = [0]
        for i in range(N):
            acc.append(acc[-1] + math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]))
        d = R.uniform(0, 30)
        k = R.randrange(len(LATIN))
        j = 0
        tstart = 0.36 + abs(f) * 0.16 + R.uniform(0, 0.03)
        tend = 0.985 - abs(f) * 0.10 - R.uniform(0, 0.03)
        while True:
            ch = LATIN[k % len(LATIN)]
            adv = meas.text_extents(ch)[4]
            if d + adv > acc[-1]:
                break
            while j < N and acc[j] < d:
                j += 1
            i = max(1, min(N - 1, j))
            t = i / N
            if f == 0 or (tstart <= t <= tend):
                x, y = pts[i]
                ang = math.atan2(pts[i + 1][1] - pts[i - 1][1], pts[i + 1][0] - pts[i - 1][0])
                fade = min(1, t * 12, (1 - t) * 14)
                _, c = surfs[min(PIECES - 1, int(t * PIECES))]
                c.set_font_size(size)
                c.save()
                c.translate(x, y)
                c.rotate(ang)
                c.move_to(0, size * 0.3)
                c.set_source_rgba(*INK, alpha * fade * R.uniform(0.8, 1))
                c.show_text(ch)
                c.restore()
            d += adv
            k += 1

    write(offset_line(0), 17, 0.9, 0)
    for li in range(lines):
        f = (li / (lines - 1) - 0.5)
        if abs(f) > 1e-6:
            write(offset_line(f), 13.5, 0.85, f)
    return [to_rgba(s) for s, _ in surfs]


# ---- footsteps: a table for InkCover.as -----------------------------------------------------------------
def trails():
    out = []

    def trail(path, n):
        prints = []
        for i in range(n):
            t = i / (n - 1)
            (x0, y0), (x1, y1) = path(max(0, t - 0.004)), path(min(1, t + 0.004))
            x, y = path(t)
            ang = math.degrees(math.atan2(y1 - y0, x1 - x0)) + 90
            prints.append((round(x), round(y), round(ang), 1 if i % 2 == 0 else 0))
        out.append(prints)

    trail(lambda t: (70 + 30 * math.sin(t * 9), 80 + t * 560), 20)
    trail(lambda t: (1440 + 28 * math.sin(t * 8), 980 - t * 600), 20)
    trail(lambda t: (220 + t * 380, 70 + 40 * math.sin(t * 6)), 12)
    trail(lambda t: (1290 - t * 360, 60 + 50 * math.sin(t * 5)), 12)
    trail(lambda t: (1080 + 120 * math.cos(t * 4), 150 + t * 170), 10)
    trail(lambda t: (380 - 100 * math.sin(t * 4), 140 + t * 200), 10)
    return out


# ---- the swf --------------------------------------------------------------------------------------------
def matrix(tx, ty, scale=1):
    m = Bits()
    if scale != 1:
        v = int(scale * 65536)
        nb = sbits(v)
        m.put(1, 1)
        m.put(nb, 5)
        m.put(v, nb)
        m.put(v, nb)
    else:
        m.put(0, 1)  # no scale
    m.put(0, 1)  # no rotate
    nb = sbits(tx, ty)
    m.put(nb, 5)
    m.put(tx & ((1 << nb) - 1), nb)
    m.put(ty & ((1 << nb) - 1), nb)
    return m.done()


def place(cid, depth, tx, ty, name=None, scale=1, move=False):
    flags = 0x02 | 0x04 | (0x20 if name else 0) | (0x01 if move else 0)
    body = bytes([flags]) + struct.pack("<HH", depth, cid) + matrix(tx, ty, scale)
    if name:
        body += name.encode() + b"\0"
    return tag(26, body)


def crop(img, pad=2):
    ys, xs = np.nonzero(img[..., 3] > 0)
    if len(xs) == 0:
        return None
    x0, x1 = max(0, xs.min() - pad), min(W, xs.max() + 1 + pad)
    y0, y1 = max(0, ys.min() - pad), min(H, ys.max() + 1 + pad)
    return img[y0:y1, x0:x1], x0, y0


def bitmap_shape(tags, cid, img, half):
    """A bitmap and a shape filled with it; returns (shape id, x, y of its corner on the page, scale)."""
    ys, xs = np.nonzero(img[..., 3] > 0)
    if len(xs) == 0:  # nothing yet: a speck of nothing
        part, x0, y0 = np.zeros((2, 2, 4), np.uint8), int(CX), int(CY)
    else:
        x0, x1 = max(0, xs.min() - 4), min(W, xs.max() + 5)
        y0, y1 = max(0, ys.min() - 4), min(H, ys.max() + 5)
        if half:  # even corners, so the halved picture lands where the full one would
            x0, y0 = x0 - x0 % 2, y0 - y0 % 2
            x1, y1 = min(W, x1 + x1 % 2), min(H, y1 + y1 % 2)
        part = img[y0:y1, x0:x1]
        if half:
            part = cv2.resize(part, (part.shape[1] // 2, part.shape[0] // 2), interpolation=cv2.INTER_AREA)
    h, w = part.shape[:2]
    body = struct.pack("<HBHH", cid, 5, w, h) + zlib.compress(premultiplied_argb(part), 9)
    tags.append(tag(36, body))
    tags.append(shape_tag(cid + 1, cid, w, h))
    return cid + 1, x0, y0, 2 if half else 1


def build(root):
    layers = [("title", title_rgba())]
    for k, img in enumerate(ribbon_pieces()):
        layers.append((f"w{k}", img))
    tags = [tag(69, struct.pack("<I", 0)), tag(9, bytes([0xF1, 0xE2, 0xBC]))]
    cid = 1
    depth = 1
    # the blot: a clip whose frames are the flipbook (stopped by InkCover.as, which picks the frame)
    frames = blot_frames()
    inner = b""
    for i, img in enumerate(frames):
        sid, x0, y0, sc = bitmap_shape(tags, cid, img, True)
        cid += 2
        inner += place(sid, 1, int((x0 - CX) * 20), int((y0 - CY) * 20), scale=sc, move=i > 0) + tag(1, b"")
    tags.append(tag(39, struct.pack("<HH", cid, len(frames)) + inner + tag(0, b"")))
    tags.append(place(cid, depth, int(CX * 20), int(CY * 20), "blot"))
    cid += 1
    depth += 1
    layers.insert(0, ("dry", frames[-1]))
    for name, img in layers:
        got = crop(img)
        if got is None:
            continue
        part, x0, y0 = got
        h, w = part.shape[:2]
        body = struct.pack("<HBHH", cid, 5, w, h) + zlib.compress(premultiplied_argb(part), 9)
        tags.append(tag(36, body))
        tags.append(shape_tag(cid + 1, cid, w, h))
        # the clip's origin is the middle of the page: the bitmap sits at its place relative to it
        inner = place(cid + 1, 1, int((x0 - CX) * 20), int((y0 - CY) * 20))
        tags.append(tag(39, struct.pack("<HH", cid + 2, 1) + inner + tag(1, b"") + tag(0, b"")))
        tags.append(place(cid + 2, depth, int(CX * 20), int(CY * 20), name))
        cid += 3
        depth += 1
    tags.append(tag(1, b""))
    tags.append(tag(0, b""))
    content = rect(0, W * 20, 0, H * 20) + struct.pack("<HH", 30 << 8, 1) + b"".join(tags)
    data = b"FWS" + bytes([8]) + struct.pack("<I", 8 + len(content)) + content
    out = os.path.join(root, "dist", "Interface", "InkMap", "InkCover.swf")
    with open(out, "wb") as f:
        f.write(data)
    print(f"{out}: {len(data) // 1024} KB, {depth - 1} clips")

    lines = ["// generated by tools/cover/make_cover.py: the cover's footsteps, on its 1500 x 1060 page:",
             "// per trail, per print: x, y, turn (degrees), left (1) or right (0)",
             "class InkCoverArt", "{",
             f"\tstatic var PIECES: Number = {PIECES};",
             f"\tstatic var FLIP_N: Number = {FLIP_N};  // the blot coming: frames 1 - FLIP_N, then the dry blot (half size; dry: full size)",
             f"\tstatic var FLIP_FPS: Number = {FLIP_FPS};",
             "\tstatic var TRAILS: Array = ["]
    for tr in trails():
        lines.append("\t\t[" + ", ".join(f"[{x}, {y}, {a}, {l}]" for x, y, a, l in tr) + "],")
    lines[-1] = lines[-1].rstrip(",")
    lines += ["\t];", "}", ""]
    with open(os.path.join(root, "swf", "src", "InkCoverArt.as"), "w", newline="\r\n") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    build(sys.argv[1])
