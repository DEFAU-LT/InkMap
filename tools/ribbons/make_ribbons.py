"""Builds dist/Interface/InkMap/InkRibbons.swf from art/ribbons.png (a sheet of ribbon pictures on a
transparent background). Each ribbon is cut into three pieces - its left end, the middle of its band,
its right end - so the map can stretch the middle to fit a name and leave the painted ends alone. The
pieces go into the swf as bitmaps inside exported clips (rib<k>L, rib<k>M, rib<k>R); InkMap.swf loads
it and attaches them (InkBanner.as). The cut points and where the band runs are in RIBBONS below;
print_table() writes the matching table for InkBanner.as.

python -I tools/ribbons/make_ribbons.py <sheet.png> <out.swf>
"""
import struct
import sys
import zlib

import numpy as np
from PIL import Image
from scipy import ndimage

SCALE = 0.5  # the pictures are drawn at about a fifth of their size: half resolution is plenty

# per ribbon, by its place on the sheet (top left, top right, bottom left, bottom right), in the
# sheet's pixels within the ribbon's own box: where the middle of the band starts and ends (only band
# in between), the middle of the band's height at those two places and halfway, its height
RIBBONS = [
    # (which, xa, xb, cy at xa, cy halfway, cy at xb, thickness)
    ("tl", 230, 590, 140, 166, 145, 205),
    ("tr", 260, 560, 209, 173, 130, 180),
    ("bl", 300, 600, 203, 184, 133, 140),
    ("br", 310, 580, 125, 137, 120, 190),
]


def pieces(sheet_path):
    sheet = np.array(Image.open(sheet_path).convert("RGBA"))
    solid = ndimage.binary_dilation(sheet[:, :, 3] > 20, iterations=6)
    labels, _ = ndimage.label(solid)
    boxes = ndimage.find_objects(labels)
    found = {}
    h, w = sheet.shape[:2]
    for i, box in enumerate(boxes):
        cy = (box[0].start + box[0].stop) / 2
        cx = (box[1].start + box[1].stop) / 2
        key = ("t" if cy < h / 2 else "b") + ("l" if cx < w / 2 else "r")
        sub = sheet[box].copy()
        sub[labels[box] != i + 1] = 0
        found[key] = sub
    return found


def premultiplied_argb(img):
    a = img[:, :, 3:4].astype(np.uint32)
    rgb = (img[:, :, :3].astype(np.uint32) * a + 127) // 255
    out = np.concatenate([a, rgb], axis=2).astype(np.uint8)  # A R G B
    return out.tobytes()


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def put(self, value, bits):
        for i in range(bits - 1, -1, -1):
            self.acc = (self.acc << 1) | ((value >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                self.acc = 0
                self.n = 0

    def done(self):
        if self.n:
            self.out.append(self.acc << (8 - self.n))
            self.acc = 0
            self.n = 0
        return bytes(self.out)


def sbits(*values):
    need = 1
    for v in values:
        while not (-(1 << (need - 1)) <= v < (1 << (need - 1))):
            need += 1
    return need


def rect(x0, x1, y0, y1):
    b = Bits()
    n = sbits(x0, x1, y0, y1)
    b.put(n, 5)
    for v in (x0, x1, y0, y1):
        b.put(v & ((1 << n) - 1), n)
    return b.done()


def tag(code, body):
    if len(body) < 0x3F:
        return struct.pack("<H", (code << 6) | len(body)) + body
    return struct.pack("<HI", (code << 6) | 0x3F, len(body)) + body


def bitmap_tag(cid, img):
    h, w = img.shape[:2]
    body = struct.pack("<HBHH", cid, 5, w, h) + zlib.compress(premultiplied_argb(img), 9)
    return tag(36, body)  # DefineBitsLossless2


def shape_tag(sid, bid, w, h):
    tw, th = w * 20, h * 20
    body = struct.pack("<H", sid) + rect(0, tw, 0, th)
    b = Bits()
    # fill styles: one clipped smoothed bitmap fill, its matrix scaled 20 (twips per pixel)
    fill = bytearray([1, 0x41]) + struct.pack("<H", bid)
    m = Bits()
    m.put(1, 1)  # has scale
    scale = 20 << 16
    nb = sbits(scale)
    m.put(nb, 5)
    m.put(scale, nb)
    m.put(scale, nb)
    m.put(0, 1)  # no rotate
    m.put(0, 5)  # translate bits 0
    fill += m.done()
    body += bytes(fill) + bytes([0])  # no line styles
    b.put(1, 4)  # fill bits
    b.put(0, 4)  # line bits
    # style change: move to 0,0, fill style 1 = 1
    b.put(0, 1)
    b.put(0b00101, 5)  # flags: new styles 0, line 0, fill1 1, fill0 0, moveto 1
    nb = sbits(0, 0)
    b.put(nb, 5)
    b.put(0, nb)
    b.put(0, nb)
    b.put(1, 1)  # fill style 1
    for dx, dy in ((tw, 0), (0, th), (-tw, 0), (0, -th)):
        b.put(1, 1)  # edge
        b.put(1, 1)  # straight
        n = max(sbits(dx, dy), 2)
        b.put(n - 2, 4)
        if dx == 0 or dy == 0:
            b.put(0, 1)  # vertical / horizontal
            b.put(1 if dx == 0 else 0, 1)
            b.put((dy if dx == 0 else dx) & ((1 << n) - 1), n)
    b.put(0, 6)  # end
    body += b.done()
    return tag(2, body)  # DefineShape


def sprite_tag(spid, shape_id):
    place = tag(26, bytes([0x02]) + struct.pack("<HH", 1, shape_id))  # PlaceObject2: character, depth 1
    body = struct.pack("<HH", spid, 1) + place + tag(1, b"") + tag(0, b"")
    return tag(39, body)


def build(sheet_path, out_path):
    found = pieces(sheet_path)
    tags = [tag(69, struct.pack("<I", 0)), tag(9, bytes([0xF1, 0xE2, 0xBC]))]
    exports = []
    cid = 1
    for k, (which, xa, xb, *_rest) in enumerate(RIBBONS):
        img = found[which]
        parts = {"L": img[:, :xa], "M": img[:, xa:xb], "R": img[:, xb:]}
        for name, part in parts.items():
            pil = Image.fromarray(part)
            pil = pil.resize((max(1, round(part.shape[1] * SCALE)), max(1, round(part.shape[0] * SCALE))), Image.LANCZOS)
            arr = np.array(pil)
            h, w = arr.shape[:2]
            tags.append(bitmap_tag(cid, arr))
            tags.append(shape_tag(cid + 1, cid, w, h))
            tags.append(sprite_tag(cid + 2, cid + 1))
            exports.append((cid + 2, f"rib{k}{name}"))
            cid += 3
    body = struct.pack("<H", len(exports)) + b"".join(struct.pack("<H", i) + n.encode() + b"\0" for i, n in exports)
    tags.append(tag(56, body))  # ExportAssets
    tags.append(tag(1, b""))
    tags.append(tag(0, b""))
    content = rect(0, 1920 * 20, 0, 1080 * 20) + struct.pack("<HH", 30 << 8, 1) + b"".join(tags)
    data = b"FWS" + bytes([8]) + struct.pack("<I", 8 + len(content)) + content
    with open(out_path, "wb") as f:
        f.write(data)
    print(f"{out_path}: {len(data) // 1024} KB, {len(exports)} pieces")


def print_table():
    print("// generated by tools/ribbons/make_ribbons.py: per ribbon, at half size: xa, xb, full width, height,")
    print("// band middle at xa, halfway, xb, band thickness")
    for which, xa, xb, ca, cm, cb, th in RIBBONS:
        print(which, [round(v * SCALE, 1) for v in (xa, xb, ca, cm, cb, th)])


if __name__ == "__main__":
    build(sys.argv[1], sys.argv[2])
    print_table()
