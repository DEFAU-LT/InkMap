"""The Nexus thumbnail (1920 x 1080), in the style of the other DEFAU7LT thumbnails: white on black. The
cover's own pieces (make_cover.py): the blot, its title, the ribbon of writing and the footsteps, turned
into white ink on black, and the subtitle under it.

python -I tools/cover/make_thumbnail.py <out.png>
"""
import math
import os
import sys

import cairocffi as cairo
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_cover as mc  # noqa: E402

OUT = sys.argv[1]
TW, TH = 1920, 1080
SCALE = 0.80             # the cover's 1500 x 1060 page, in the thumbnail
OX = (TW - mc.W * SCALE) / 2
OY = 55


def gray(rgba):
    """A piece of the cover as white ink: its opacity only."""
    return rgba[..., 3].astype(np.float32) / 255


def main():
    # the cover's page, as white ink (1 = white) on black
    blot = np.clip(gray(mc.blot_rgba()) * 1.05, 0, 1)
    ink = blot * 0.96
    for piece in mc.ribbon_pieces():
        ink = np.maximum(ink, gray(piece) * 0.9)
    title = gray(mc.title_rgba())
    ink = ink * (1 - title)  # the title: black, cut out of the white blot

    page = cairo.ImageSurface(cairo.FORMAT_ARGB32, mc.W, mc.H)
    v = (np.clip(ink, 0, 1) * 255 + 0.5).astype(np.uint8)
    buf = np.ndarray((mc.H, page.get_stride() // 4, 4), np.uint8, buffer=page.get_data())
    buf[:, : mc.W, 0] = v
    buf[:, : mc.W, 1] = v
    buf[:, : mc.W, 2] = v
    buf[:, : mc.W, 3] = 255
    page.mark_dirty()

    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, TW, TH)
    c = cairo.Context(s)
    c.set_source_rgb(0, 0, 0)
    c.paint()
    c.save()
    c.translate(OX, OY)
    c.scale(SCALE, SCALE)
    c.set_source_surface(page, 0, 0)
    c.paint()

    # the footsteps (InkCover.Print's boot), fading along each trail
    for trail in mc.trails():
        n = len(trail)
        for i, (x, y, turn, left) in enumerate(trail):
            a = 0.25 + 0.6 * (i / max(1, n - 1))
            c.save()
            c.translate(x, y)
            c.rotate(math.radians(turn))
            c.translate(-7 if left else 7, 0)
            c.scale(-1 if left else 1, 1)
            c.set_source_rgba(1, 1, 1, a)
            c.move_to(0, -15)
            c.curve_to(5.3, -14.7, 7.3, -9.3, 6, 0)  # quadratic curves of the swf, as cubics
            c.curve_to(5.7, 2.7, 4.7, 4.3, 4, 5)
            c.line_to(-3, 5)
            c.curve_to(-5, 1.7, -6, -2, -6, -6)
            c.curve_to(-6, -11.3, -4, -14.3, 0, -15)
            c.fill()
            c.move_to(-4, 8)
            c.line_to(4, 8)
            c.curve_to(4.3, 13.3, 3, 16, 0, 16)
            c.curve_to(-3, 16, -4.3, 13.3, -4, 8)
            c.fill()
            c.restore()
    c.restore()

    # the subtitle, as on the other thumbnails
    c.select_font_face("Montserrat", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_NORMAL)
    c.set_font_size(40)
    line = "A map that draws every step you take"
    ext = c.text_extents(line)
    c.move_to(TW / 2 - ext[4] / 2, 985)
    c.set_source_rgb(0.97, 0.97, 0.97)
    c.show_text(line)
    s.write_to_png(OUT)


main()
