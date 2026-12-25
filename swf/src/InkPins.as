// Ink Map: the world map's places near the player, on the map: a "?" where a place is not found yet;
// once found, a little drawing of what it is (a castle for a city, a mound for a cave, a tent for a
// camp...) and its name. When a place is found its "?" sinks into the paper and the drawing inks in.
// The pins live in the view's world (they move and turn with the map) but keep their size and stand
// upright.
class InkPins
{
	static var SIZE: Number = 40;  // a sign, in the view's pixels

	// list: { id, x, y, k (kind), f (1 found), n (its name, found only) }
	static function Update(v: InkView, list: Array): Void
	{
		if (v == undefined || v.pins == undefined)
			return;
		var here: Object = {};
		for (var i: Number = 0; i < list.length; i++) {
			var p: Object = list[i];
			var id: String = "p" + p.id;
			here[id] = true;
			var c: MovieClip = v.pins[id];
			if (c == undefined) {
				c = v.pins.createEmptyMovieClip(id, v.pins.getNextHighestDepth());
				c.found = -1;
			}
			c._x = v.U(Number(p.x));
			c._y = v.V(Number(p.y));
			var f: Number = Number(p.f);
			if (c.found == f)
				continue;
			var was: Number = c.found;
			c.found = f;
			if (f == 1) {
				InkPins.Sign(c, Number(p.k), String(p.n));
				if (was == 0) {  // just found: the "?" sinks, the sign inks in
					c.t = 0;
					c.sign._alpha = 0;
				} else {
					c.q.removeTextField();
				}
			} else {
				InkPins.Ask(c);
			}
		}
		for (var k: String in v.pins) {
			if (typeof(v.pins[k]) == "movieclip" && !here[k])
				v.pins[k].removeMovieClip();
		}
	}

	// every frame: the size and the uprightness kept; a place just found changing
	static function Frame(v: InkView, dt: Number): Void
	{
		if (v.pins == undefined)
			return;
		var s: Number = 100 / Math.max(0.05, v.zoom);
		for (var k: String in v.pins) {
			var c: MovieClip = v.pins[k];
			if (typeof(c) != "movieclip")
				continue;
			c._xscale = c._yscale = s;
			c._rotation = -v.spin;
			if (c.t != undefined) {
				c.t += dt;
				var a: Number = Math.min(1, c.t / 1400);
				c.q._alpha = 100 * (1 - Math.min(1, a * 2));
				c.q._y = c.qy + 8 * a;
				c.sign._alpha = 100 * Math.max(0, a * 1.6 - 0.6);
				if (a >= 1) {
					c.q.removeTextField();
					c.t = undefined;
				}
			}
		}
	}

	static function Ask(c: MovieClip): Void
	{
		var q: TextField = InkDraw.Text(c, "q", 2, "?", "$HandwrittenFont", 48, InkDraw.INK, "center");
		q._x = -q._width / 2;
		q._y = -q._height / 2 + 2;  // the mark itself on the place (the field has room above it)
		q._alpha = 80;
		c.qy = q._y;
	}

	// the sign of a kind of place (RE::MARKER_TYPE), drawn small in ink, its name under it
	static function Sign(c: MovieClip, k: Number, name: String): Void
	{
		c.sign.removeMovieClip();
		var m: MovieClip = c.createEmptyMovieClip("sign", 1);
		InkDraw.Seed(k * 31 + 7);
		InkDraw.Pen(m, 1.8, InkDraw.INK_DARK, 85);
		var h: Number = InkPins.SIZE / 2;
		if (k == 1 || k == 2 || (k >= 35 && k <= 52) || k == 59 || k == 54)
			InkPins.Castle(m, h);
		else if (k == 4 || k == 15 || k == 24)
			InkPins.Cave(m, h);
		else if (k == 5 || k == 16 || k == 17 || k == 29)
			InkPins.Tent(m, h);
		else if (k == 6 || k == 22 || k == 31 || k == 27 || k == 56)
			InkPins.Tower(m, h);
		else if (k == 7 || k == 8 || k == 12 || k == 53)
			InkPins.Ruin(m, h);
		else if (k == 9 || k == 33)
			InkPins.Boat(m, h);
		else if (k == 10 || k == 23)
			InkPins.Tree(m, h);
		else if (k == 11 || k == 18 || k == 25 || k == 26 || k == 34 || k == 55)
			InkPins.Stone(m, h);
		else if (k == 28)
			InkPins.Palisade(m, h);
		else
			InkPins.House(m, h);
		if (name != "" && name != "undefined") {
			var t: TextField = InkDraw.Text(m, "n", 5, name, "$SkyrimBooks", 14, InkDraw.INK_DARK, "center");
			t._x = -t._width / 2;
			t._y = h + 2;
			t._alpha = 85;
		}
	}

	static function L(m: MovieClip, x1: Number, y1: Number, x2: Number, y2: Number): Void
	{
		m.moveTo(x1 + InkDraw.Between(-0.4, 0.4), y1 + InkDraw.Between(-0.4, 0.4));
		m.lineTo(x2 + InkDraw.Between(-0.4, 0.4), y2 + InkDraw.Between(-0.4, 0.4));
	}

	static function Castle(m: MovieClip, h: Number): Void
	{
		var w: Number = h * 0.9;
		InkPins.L(m, -w, h, w, h);
		InkPins.L(m, -w, h, -w, -h * 0.5);
		InkPins.L(m, w, h, w, -h * 0.5);
		// battlements
		var n: Number = 5;
		for (var i: Number = 0; i < n; i++) {
			var x0: Number = -w + 2 * w * i / n, x1: Number = -w + 2 * w * (i + 1) / n;
			var y: Number = i % 2 == 0 ? -h * 0.5 : -h * 0.25;
			InkPins.L(m, x0, y, x1, y);
			InkPins.L(m, x1, -h * 0.5, x1, -h * 0.25);
		}
		// gate
		m.moveTo(-w * 0.3, h);
		m.lineTo(-w * 0.3, h * 0.3);
		m.curveTo(0, -h * 0.05, w * 0.3, h * 0.3);
		m.lineTo(w * 0.3, h);
		// a flag on top
		InkPins.L(m, 0, -h * 0.25, 0, -h * 1.1);
		InkPins.L(m, 0, -h * 1.1, w * 0.5, -h * 0.9);
		InkPins.L(m, w * 0.5, -h * 0.9, 0, -h * 0.7);
	}

	static function Cave(m: MovieClip, h: Number): Void
	{
		m.moveTo(-h, h * 0.7);
		m.curveTo(-h * 0.6, -h * 0.9, 0, -h * 0.8);
		m.curveTo(h * 0.6, -h * 0.9, h, h * 0.7);
		m.moveTo(-h * 0.4, h * 0.7);
		m.curveTo(0, -h * 0.2, h * 0.4, h * 0.7);
		InkPins.L(m, -h * 1.1, h * 0.7, h * 1.1, h * 0.7);
	}

	static function Tent(m: MovieClip, h: Number): Void
	{
		InkPins.L(m, -h, h * 0.8, 0, -h * 0.8);
		InkPins.L(m, 0, -h * 0.8, h, h * 0.8);
		InkPins.L(m, -h, h * 0.8, h, h * 0.8);
		InkPins.L(m, 0, -h * 0.8, -h * 0.25, h * 0.8);
		InkPins.L(m, 0, -h * 0.8, h * 0.25, h * 0.8);
		InkPins.L(m, 0, -h * 0.8, 0, -h * 1.1);
	}

	static function Tower(m: MovieClip, h: Number): Void
	{
		var w: Number = h * 0.4;
		InkPins.L(m, -w, h, -w * 0.8, -h * 0.5);
		InkPins.L(m, w, h, w * 0.8, -h * 0.5);
		InkPins.L(m, -w * 1.3, -h * 0.5, w * 1.3, -h * 0.5);
		InkPins.L(m, -w * 1.3, -h * 0.5, -w * 1.3, -h * 0.8);
		InkPins.L(m, w * 1.3, -h * 0.5, w * 1.3, -h * 0.8);
		InkPins.L(m, -w * 0.3, -h * 0.5, -w * 0.3, -h * 0.8);
		InkPins.L(m, w * 0.3, -h * 0.5, w * 0.3, -h * 0.8);
		InkPins.L(m, -w * 1.5, h, w * 1.5, h);
		InkPins.L(m, -w * 0.2, -h * 0.05, w * 0.2, -h * 0.05);
	}

	static function Ruin(m: MovieClip, h: Number): Void
	{
		InkPins.L(m, -h, h, h, h);
		InkPins.L(m, -h * 0.7, h, -h * 0.7, -h * 0.6);
		InkPins.L(m, -h * 0.4, h, -h * 0.4, -h * 0.6);
		InkPins.L(m, -h * 0.85, -h * 0.6, h * 0.1, -h * 0.6);
		InkPins.L(m, h * 0.3, h, h * 0.3, h * 0.1);
		InkPins.L(m, h * 0.6, h, h * 0.6, -h * 0.1);
		InkPins.L(m, h * 0.3, h * 0.1, h * 0.45, -h * 0.05);
	}

	static function Boat(m: MovieClip, h: Number): Void
	{
		m.moveTo(-h, h * 0.2);
		m.curveTo(0, h * 1.1, h, h * 0.2);
		InkPins.L(m, -h, h * 0.2, h, h * 0.2);
		InkPins.L(m, 0, h * 0.2, 0, -h);
		InkPins.L(m, 0, -h, h * 0.6, -h * 0.1);
		InkPins.L(m, h * 0.6, -h * 0.1, 0, -h * 0.1);
	}

	static function Tree(m: MovieClip, h: Number): Void
	{
		InkPins.L(m, 0, h, 0, h * 0.2);
		InkDraw.Ellipse(m, 0, -h * 0.2, h * 0.6, h * 0.55);
		InkDraw.Ellipse(m, -h * 0.4, h * 0.1, h * 0.35, h * 0.3);
		InkDraw.Ellipse(m, h * 0.4, h * 0.1, h * 0.35, h * 0.3);
	}

	static function Stone(m: MovieClip, h: Number): Void
	{
		m.moveTo(-h * 0.45, h);
		m.lineTo(-h * 0.35, -h * 0.6);
		m.curveTo(0, -h * 1.1, h * 0.35, -h * 0.6);
		m.lineTo(h * 0.45, h);
		InkPins.L(m, -h * 0.8, h, h * 0.8, h);
		InkPins.L(m, -h * 0.15, -h * 0.2, h * 0.15, -h * 0.2);
		InkPins.L(m, 0, -h * 0.35, 0, h * 0.1);
	}

	static function Palisade(m: MovieClip, h: Number): Void
	{
		for (var i: Number = 0; i < 5; i++) {
			var x: Number = -h + i * h * 0.5;
			InkPins.L(m, x, h, x, -h * 0.4);
			InkPins.L(m, x - h * 0.15, -h * 0.4, x, -h * 0.75);
			InkPins.L(m, x, -h * 0.75, x + h * 0.15, -h * 0.4);
		}
		InkPins.L(m, -h * 1.1, h * 0.3, h * 1.1, h * 0.3);
	}

	static function House(m: MovieClip, h: Number): Void
	{
		var w: Number = h * 0.8;
		InkPins.L(m, -w, h, w, h);
		InkPins.L(m, -w, h, -w, 0);
		InkPins.L(m, w, h, w, 0);
		InkPins.L(m, -w * 1.2, 0, 0, -h * 0.9);
		InkPins.L(m, 0, -h * 0.9, w * 1.2, 0);
		InkPins.L(m, -w * 0.25, h, -w * 0.25, h * 0.4);
		InkPins.L(m, -w * 0.25, h * 0.4, w * 0.25, h * 0.4);
		InkPins.L(m, w * 0.25, h * 0.4, w * 0.25, h);
	}
}
