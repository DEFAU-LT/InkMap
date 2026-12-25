// Ink Map: a name on a painted ribbon. The ribbons are pictures (art/ribbons.png), cut into three pieces
// each - the left end, the middle of the band, the right end - and kept in InkRibbons.swf
// (tools/ribbons/make_ribbons.py); they attach only inside that movie, so the banners live in it (lib).
// The middle stretches to fit the name, the painted ends stay as drawn. Which ribbon: by the name.
// Alive: it unrolls from left to right when someone appears (the right end travels out, the name writes
// itself in), its ends sway gently, and it rolls back up when they go.
class InkBanner
{
	// per ribbon, at its pieces' size (make_ribbons.py): left, middle, right widths, height; the middle
	// of the band's height at the left cut, halfway and at the right cut; the band's thickness
	static var RIB: Array = [
		[115, 180, 118, 217, 70.0, 83.0, 72.5, 102.5],
		[130, 150, 118, 242, 104.5, 86.5, 65.0, 90.0],
		[150, 150, 126, 203, 101.5, 92.0, 66.5, 70.0],
		[155, 135, 140, 147, 62.5, 68.5, 60.0, 95.0]
	];

	static function Make(lib: MovieClip, name: String, depth: Number, text: String, color: Number, font: String, big: Boolean): MovieClip
	{
		var seed: Number = InkDraw.Hash(text);
		var k: Number = seed % InkBanner.RIB.length;
		var d: Array = InkBanner.RIB[k];
		var c: MovieClip = lib.createEmptyMovieClip(name, depth);
		var g: MovieClip = c.createEmptyMovieClip("g", 1);
		var words: MovieClip = c.createEmptyMovieClip("words", 2);
		// the name first: its size decides the ribbon's
		var space: Number = text.indexOf(" ");
		var two: Boolean = space > 0 && text.length > 9;
		var size: Number = big ? 13 : 12;
		var a: TextField = InkDraw.Text(words, "a", 1, two ? text.substr(0, space) : text, font, size, color, "left");
		var b: TextField = two ? InkDraw.Text(words, "b", 2, text.substr(space + 1), font, size, color, "left") : undefined;
		var tw: Number = Math.max(a._width, two ? b._width : 0);
		var th: Number = two ? a._height * 1.75 : a._height;
		var s: Number = (th + 7) / d[7];                        // the band just taller than the name
		var sx: Number = Math.max(0.6, (tw + 12) / (d[1] * s));  // the middle stretched (or squeezed) to fit
		var mw: Number = d[1] * s * sx;
		// the left end and the middle (unrolled behind a mask), the right end on its own (it travels)
		var band: MovieClip = g.createEmptyMovieClip("band", 1);
		var lh: MovieClip = band.createEmptyMovieClip("lh", 1);  // pivots at its seam
		lh._x = d[0] * s;
		lh._y = d[4] * s;
		var L: MovieClip = lh.attachMovie("rib" + k + "L", "p", 1);
		L._xscale = L._yscale = s * 100;
		L._x = -d[0] * s;
		L._y = -d[4] * s;
		var M: MovieClip = band.attachMovie("rib" + k + "M", "m", 2);
		M._x = d[0] * s - 0.6;  // a hair over its neighbours: no seam
		M._xscale = (mw + 1.2) / d[1] * 100;
		M._yscale = s * 100;
		var rh: MovieClip = g.createEmptyMovieClip("rh", 2);
		rh._y = d[6] * s;
		var R: MovieClip = rh.attachMovie("rib" + k + "R", "p", 1);
		R._xscale = R._yscale = s * 100;
		R._y = -d[6] * s;
		g.createEmptyMovieClip("mask", 3);
		band.setMask(g.mask);
		var total: Number = (d[0] + d[2]) * s + mw;
		g._x = -total / 2;
		g._y = -d[3] * s - 2;  // above the person
		// the name along the band
		words._x = g._x + d[0] * s + mw / 2;
		words._y = g._y + d[5] * s;
		words._rotation = Math.atan2((d[6] - d[4]) * s, mw) * 180 / Math.PI;
		if (two) {
			a._x = -tw / 2;
			a._y = -th / 2;
			b._x = -b._width / 2 + 6;
			b._y = a._y + a._height * 0.75;
		} else {
			a._x = -a._width / 2;
			a._y = -a._height / 2;
		}
		c.ta = a;
		c.sa = a.text;
		a.text = "";
		if (two) {
			c.tb = b;
			c.sb = b.text;
			b.text = "";
		}
		c.lw = d[0] * s;
		c.mw = mw;
		c.hh = d[3] * s;
		c.phase = (seed % 100) / 15;
		c.u = 0;
		c.target = 1;
		return c;
	}

	// every frame; true: rolled up and gone (the caller removes it)
	static function Draw(c: MovieClip, now: Number, dt: Number): Boolean
	{
		c.u += (c.target - c.u) * Math.min(1, dt / 320);
		var u: Number = c.u;
		if (c.target == 0 && u < 0.03)
			return true;
		var g: MovieClip = c.g;
		var edge: Number = c.lw + c.mw * u;  // how far it has unrolled
		var m: MovieClip = g.mask;
		m.clear();
		m.beginFill(0, 100);
		m.moveTo(-5, -10);
		m.lineTo(edge + 1, -10);
		m.lineTo(edge + 1, c.hh + 10);
		m.lineTo(-5, c.hh + 10);
		m.endFill();
		g.rh._x = edge;
		// the ends sway a little about their seams
		var t: Number = now / 1000 + c.phase;
		g.band.lh._rotation = Math.sin(t * 1.4) * 2;
		g.rh._rotation = Math.sin(t * 1.2 + 1.3) * 2.5;
		// the name, once it has unrolled
		var f: Number = Math.max(0, Math.min(1, (u - 0.65) / 0.33));
		InkBanner.Write(c.ta, c.sa, f);
		if (c.tb != undefined)
			InkBanner.Write(c.tb, c.sb, f);
		c._alpha = Math.min(100, u * 250);
		return false;
	}

	static function Write(tf: TextField, s: String, f: Number): Void
	{
		var n: Number = Math.floor(s.length * f);
		if (tf.text.length != n)
			tf.text = s.substr(0, n);
	}
}
