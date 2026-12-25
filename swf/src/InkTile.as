// Ink Map: one tile of the map (one cell of the world), from the plugin, like a floor plan: the
// outlines of buildings' walls (cut at chest height), roofs and bridges overhead dashed, and the walls written in rings of script running along them (outside: inside the outline, one ring
// a line of writing further in, as many as the wall is thick, fainter and sparser inwards, the middle
// left empty; inside: around the rooms), dragon script and cursive mixed; rocks with stipple, water
// with ripples, trees as little crowns, the names of houses. World coordinates in, content coordinates
// out (InkView.U / V). Layers: rings, lines, marks (trees, dots), names; InkView.Lod shows or hides them
// by zoom. The rings' text fields are made by the pen as it reaches them (a tile's hundreds of fields at
// once would stall the movie).
class InkTile
{
	static var NAME_SIZE: Number = 13;
	static var LETTERS: String = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
	static var SYLLABLES: Array = ["ar", "en", "us", "ma", "ri", "ta", "om", "nis", "ver", "do", "li", "sa", "tor", "quo", "em", "an", "el", "is", "ul", "or", "vi", "es", "um", "al"];
	static var MAX_PIECES: Number = 420;  // pieces of writing per tile, at most
	static var FADE: Array = [88, 70, 52, 36, 32, 28, 24, 20, 17, 14];   // the rings' ink, outermost first
	static var GAPS: Array = [0.04, 0.12, 0.25, 0.42, 0.45, 0.48, 0.5, 0.52, 0.55, 0.58];  // chance a piece is left out
	static var live: Array = [];          // the pieces written: their words change now and then
	static var metrics: Object = {};      // font|size -> { w, h }

	// a tile: its layers made, and its squares near where the player has been drawn (ink: by the pen)
	static function Draw(t: MovieClip, d: Object, v: InkView, ink: Boolean): Void
	{
		t.createEmptyMovieClip("fill", 1);
		t.createEmptyMovieClip("lines", 2);
		t.createEmptyMovieClip("marks", 3);
		t.createEmptyMovieClip("names", 4);
		t.d = d;
		t.drawn0 = 0;
		t.drawn1 = 0;
		t.drewAll = false;
		t.made = 0;
		t.nameN = 0;
		InkTile.Show(t, v, Number(d.s0), Number(d.s1), ink);
	}

	// a piece's square (c; -1: always) among the squares a0 / a1 (bits 0 - 31, 32 - 63)
	static function In(c: Number, a0: Number, a1: Number): Boolean
	{
		if (c < 0)
			return true;
		return ((c < 32 ? (a0 >>> c) : (a1 >>> (c - 32))) & 1) == 1;
	}

	// the squares now shown that are not drawn yet: drawn (the newly seen ones by the pen, ink spreading)
	static function Show(t: MovieClip, v: InkView, s0: Number, s1: Number, ink: Boolean): Void
	{
		var d: Object = t.d;
		var n0: Number = s0 & ~t.drawn0, n1: Number = s1 & ~t.drawn1;
		var all: Boolean = !t.drewAll;
		if (n0 == 0 && n1 == 0 && !all)
			return;
		t.drawn0 |= s0;
		t.drawn1 |= s1;
		t.drewAll = true;
		InkDraw.Seed(InkDraw.Hash(String(d.id)) + 1 + n0 % 977 + n1 % 991);
		var marks: MovieClip = t.marks, lines: MovieClip = t.lines, names: MovieClip = t.names;
		var i: Number;
		// a square's pieces: the always-shown ones only on the first drawing
		var pick = function(c: Number): Boolean {
			return c < 0 ? all : InkTile.In(c, n0, n1);
		};
		InkTile.Dots(marks, v, InkTile.Points(d.rd, pick));
		InkTile.Waves(marks, v, InkTile.Points(d.wd, pick));
		InkTile.Trees(marks, v, InkTile.Points(d.t, pick));
		var f: Array = InkTile.Pieces(d.f, pick);
		for (i = 0; i < f.length; i++)
			InkTile.Wood(marks, v, f[i]);
		var l: Array = d.l;
		for (i = 0; l != undefined && i < l.length; i++) {
			if (pick(Number(l[i].c)))
				InkTile.Name(names, v, l[i], t.nameN++, ink);
		}
		var r: Array = InkTile.Pieces(d.r, pick);
		for (i = 0; i < r.length; i++) {
			InkTile.Emit(v.pen, ink, InkPen.Line(marks, InkTile.Wobble(v, r[i], 0.7), 1, InkDraw.INK, 55));
			InkTile.Hachure(marks, v, r[i]);
		}
		var w: Array = InkTile.Pieces(d.w, pick);
		for (i = 0; i < w.length; i++)
			InkTile.Emit(v.pen, ink, InkPen.Line(marks, InkTile.Wobble(v, w[i], 0.5), 1, InkDraw.INK_WATER, 60));
		var ro: Array = InkTile.Pieces(d.ro, pick);  // roads and streets: their sides, dashed
		for (i = 0; i < ro.length; i++)
			InkTile.Dashed(marks, v, ro[i], 5, 4, 50);
		var b: Array = InkTile.Pieces(d.b, pick);
		for (i = 0; i < b.length; i++)
			InkTile.Emit(v.pen, ink, InkPen.Line(lines, InkTile.Wobble(v, b[i], 0.45), 1.3, InkDraw.INK, 90));
		var o: Array = InkTile.Pieces(d.o, pick);
		for (i = 0; i < o.length; i++)
			InkTile.Dashed(lines, v, o[i]);
		var st: Array = InkTile.Pieces(d.st, pick);  // stairs: outline and treads, fine
		for (i = 0; i < st.length; i++)
			InkTile.Emit(v.pen, ink, InkPen.Line(lines, InkTile.Wobble(v, st[i], 0.2), 0.9, InkDraw.INK, 70));
		InkTile.Rings(t.fill, v, InkTile.Pieces(d.k, pick), ink, t);
		v.Lod(t);
	}

	// the lines of the picked squares, without their square
	static function Pieces(a: Array, pick: Function): Array
	{
		var out: Array = [];
		for (var i: Number = 0; a != undefined && i < a.length; i++) {
			if (pick(Number(a[i][0])))
				out.push(a[i].slice(1));
		}
		return out;
	}

	// points (x, y, square) of the picked squares: x, y pairs
	static function Points(a: Array, pick: Function): Array
	{
		var out: Array = [];
		for (var i: Number = 0; a != undefined && i + 2 < a.length; i += 3) {
			if (pick(Number(a[i + 2]))) {
				out.push(a[i]);
				out.push(a[i + 1]);
			}
		}
		return out;
	}

	// what is overhead (roofs, bridges, arches): a thin dashed outline, as plans show it
	static function Dashed(mc: MovieClip, v: InkView, line: Array, dash: Number, gap: Number, alpha: Number): Void
	{
		if (dash == undefined) {
			dash = 3;
			gap = 2;
			alpha = 45;
		}
		InkDraw.Pen(mc, 1, InkDraw.INK, alpha);
		var inked: Boolean = true;
		var left: Number = dash;
		var px: Number = v.U(line[0]), py: Number = v.V(line[1]);
		mc.moveTo(px, py);
		for (var i: Number = 2; i + 1 < line.length; i += 2) {
			var x: Number = v.U(line[i]), y: Number = v.V(line[i + 1]);
			var dx: Number = x - px, dy: Number = y - py;
			var len: Number = Math.sqrt(dx * dx + dy * dy);
			var at: Number = 0;
			while (at < len) {
				var step: Number = Math.min(left, len - at);
				at += step;
				left -= step;
				var qx: Number = px + dx * at / len, qy: Number = py + dy * at / len;
				if (inked)
					mc.lineTo(qx, qy);
				else
					mc.moveTo(qx, qy);
				if (left <= 0) {
					inked = !inked;
					left = inked ? dash : gap;
				}
			}
			px = x;
			py = y;
		}
	}

	static function Emit(pen: InkPen, ink: Boolean, op: Object): Void
	{
		if (ink)
			pen.Add(op);
		else
			InkPen.Now(op);
	}

	// a font's letter width and line height at a size (measured once)
	static function Metric(mc: MovieClip, f: String, size: Number): Object
	{
		var key: String = f + "|" + size;
		var m: Object = InkTile.metrics[key];
		if (m != undefined)
			return m;
		var tf: TextField = InkDraw.Text(mc, "measure", 9999, "abcdefghijklmnopqrstuvwxyz", f, size, InkDraw.INK, "left");
		m = { w: Math.max(0.3, tf.textWidth / 26), h: Math.max(1, tf.textHeight) };
		tf.removeTextField();
		InkTile.metrics[key] = m;
		return m;
	}

	// the walls' writing: each ring cut along its corners into pieces, a piece of dragon script or of
	// cursive (mixed, by chance), fainter and sparser the deeper the ring
	static function Rings(mc: MovieClip, v: InkView, k: Array, ink: Boolean, t: MovieClip): Void
	{
		if (k == undefined)
			return;
		var size: Number = v.scriptSize;
		var dragon: Object = InkTile.Metric(mc, v.scriptFont, size);
		var hand: Object = InkTile.Metric(mc, v.handFont, size * 1.15);
		var made: Number = t.made;
		for (var i: Number = 0; i < k.length && made < InkTile.MAX_PIECES; i++) {
			var line: Array = k[i];
			var depth: Number = Math.max(1, Math.min(10, Number(line[0])));
			for (var j: Number = 3; j + 1 < line.length && made < InkTile.MAX_PIECES; j += 2) {
				var x1: Number = v.U(line[j - 2]), y1: Number = v.V(line[j - 1]);
				var x2: Number = v.U(line[j]), y2: Number = v.V(line[j + 1]);
				if (InkDraw.R() < InkTile.GAPS[depth - 1])
					continue;
				var cursive: Boolean = InkDraw.R() < 0.45;
				var m: Object = cursive ? hand : dragon;
				var len: Number = Math.sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
				if (len < m.w * 3)
					continue;
				var op: Object = { k: 2, mc: mc, x1: x1, y1: y1, x2: x2, y2: y2, len: len, cursive: cursive, m: m,
					font: cursive ? v.handFont : v.scriptFont, size: cursive ? size * 1.15 : size,
					alpha: InkTile.FADE[depth - 1], depth: made + 1, seed: InkDraw.R() };
				InkTile.Emit(v.pen, ink, op);
				made++;
			}
		}
		t.made = made;
	}

	// the pen reaching a piece of writing: its field, turned along the ring, upright where it can be;
	// then it writes like any other
	static function Make(op: Object): Void
	{
		var x1: Number = op.x1, y1: Number = op.y1, x2: Number = op.x2, y2: Number = op.y2;
		if (x2 < x1) {
			x1 = op.x2;
			y1 = op.y2;
			x2 = op.x1;
			y2 = op.y1;
		}
		var m: Object = op.m;
		var n: Number = Math.floor((op.len - m.w) / m.w);
		var s: String = InkTile.Words(n, op.cursive, op.seed);
		var a: Number = Math.atan2(y2 - y1, x2 - x1);
		var tf: TextField = InkDraw.Text(op.mc, "w" + op.depth, op.depth, "", op.font, op.size, InkDraw.INK, "left");
		var off: Number = m.h / 2 + 2;
		var inset: Number = Math.max(0, (op.len - s.length * m.w) / 2);
		tf._rotation = a * 180 / Math.PI;
		tf._x = x1 + Math.cos(a) * (inset - 2) + Math.sin(a) * off;
		tf._y = y1 + Math.sin(a) * (inset - 2) - Math.cos(a) * off;
		tf._alpha = op.alpha;
		op.k = 1;
		op.tf = tf;
		InkTile.live.push(op);
		op.s = s;
		op.n = 0;
		op.r = Math.max(InkPen.WRITE, s.length / 900);
	}

	// about n letters: dragon script in capitals, or cursive in made-up words
	static function Words(n: Number, cursive: Boolean, seed: Number): String
	{
		var s: String = "";
		var x: Number = Math.floor(seed * 233280);
		while (s.length < n) {
			x = (x * 9301 + 49297) % 233280;
			if (cursive) {
				var w: Number = 1 + (x % 3);
				for (var i: Number = 0; i < w && s.length < n; i++) {
					x = (x * 9301 + 49297) % 233280;
					s += InkTile.SYLLABLES[x % InkTile.SYLLABLES.length];
				}
				s += " ";
			} else {
				s += (s.length > 1 && x % 9 == 0) ? " " : InkTile.LETTERS.charAt(x % 26);
			}
		}
		return s.substr(0, Math.max(1, n));
	}

	// now and then a written piece of the walls' writing lifts off the paper, drifts, its letters
	// turning into other words on the way, and settles back where it was (a few at a time)
	static var floats: Array = [];

	static function Shimmer(): Void
	{
		var l: Array = InkTile.live;
		if (InkTile.floats.length >= 6 || l.length == 0)
			return;
		for (var tries: Number = 0; tries < 4; tries++) {
			var at: Number = Math.floor(Math.random() * l.length);
			var op: Object = l[at];
			if (op.tf._name == undefined) {  // its tile is gone
				l.splice(at, 1);
				continue;
			}
			if (op.floating || op.n < op.s.length || !op.tf._parent._visible)
				continue;  // still being written, already up, or not shown at this zoom
			var tf: TextField = op.tf;
			var a: Number = Math.random() * Math.PI * 2, d: Number = tf._height * InkDraw.Between(0.5, 0.9);
			op.floating = true;
			InkTile.floats.push({ op: op, t: 0, dur: InkDraw.Between(2200, 3200), x0: tf._x, y0: tf._y, r0: tf._rotation, a0: tf._alpha,
				dx: Math.cos(a) * d, dy: Math.sin(a) * d, dr: InkDraw.Between(-7, 7), from: op.s,
				to: InkTile.Words(op.s.length, op.cursive, Math.random()), sway: Math.random() * 6 });
			return;
		}
	}

	static function Float(dt: Number): Void
	{
		var f: Array = InkTile.floats;
		for (var i: Number = f.length - 1; i >= 0; i--) {
			var o: Object = f[i];
			var tf: TextField = o.op.tf;
			o.t += dt;
			var p: Number = Math.min(1, o.t / o.dur);
			if (tf._name == undefined || p >= 1) {
				if (tf._name != undefined) {  // settled: where it was, its new words
					tf._x = o.x0;
					tf._y = o.y0;
					tf._rotation = o.r0;
					tf._alpha = o.a0;
					tf.text = o.to;
				}
				o.op.s = o.to;
				o.op.floating = false;
				f.splice(i, 1);
				continue;
			}
			var up: Number = Math.sin(Math.PI * p);  // lifts, then settles
			up = up * up * (3 - 2 * up);
			var sway: Number = Math.sin(o.t / 260 + o.sway) * 0.35 * up;
			tf._x = o.x0 + o.dx * up + o.dy * sway;
			tf._y = o.y0 + o.dy * up - o.dx * sway;
			tf._rotation = o.r0 + o.dr * up;
			tf._alpha = o.a0 * (1 - 0.3 * up);
			// the letters turn one after another, a few flickering through others on the way
			var m: Number = Math.max(0, Math.min(1, (p - 0.2) / 0.55));
			var n: Number = o.to.length, s: String = "";
			for (var k: Number = 0; k < n; k++) {
				var at: Number = k / n;
				if (m > at + 0.12)
					s += o.to.charAt(k);
				else if (m > at && o.to.charAt(k) != " ")
					s += o.to.charAt(Math.floor(Math.random() * n));
				else
					s += o.from.charAt(k);
			}
			if (s != tf.text)
				tf.text = s;
		}
	}

	// a wood: its edge drawn as a row of little bumps, like treetops seen from above
	static function Wood(mc: MovieClip, v: InkView, line: Array): Void
	{
		InkDraw.Pen(mc, 1, InkDraw.INK, 60);
		var px: Number = v.U(line[0]), py: Number = v.V(line[1]);
		mc.moveTo(px, py);
		for (var i: Number = 2; i + 1 < line.length; i += 2) {
			var x: Number = v.U(line[i]), y: Number = v.V(line[i + 1]);
			var dx: Number = x - px, dy: Number = y - py;
			var len: Number = Math.sqrt(dx * dx + dy * dy);
			var n: Number = Math.max(1, Math.round(len / 9));
			for (var k: Number = 1; k <= n; k++) {
				var ax: Number = px + dx * (k - 0.5) / n, ay: Number = py + dy * (k - 0.5) / n;
				var b: Number = InkDraw.Between(3, 5.5) / Math.max(1, len / n) * (len / n);
				mc.curveTo(ax + dy / len * b, ay - dx / len * b, px + dx * k / n, py + dy * k / n);
			}
			px = x;
			py = y;
		}
	}

	// rock: short strokes along its edge, falling inwards like a hill's hachures
	static function Hachure(mc: MovieClip, v: InkView, line: Array): Void
	{
		InkDraw.Pen(mc, 1, InkDraw.INK, 40);
		for (var i: Number = 2; i + 1 < line.length; i += 2) {
			var ax: Number = v.U(line[i - 2]), ay: Number = v.V(line[i - 1]);
			var bx: Number = v.U(line[i]), by: Number = v.V(line[i + 1]);
			var dx: Number = bx - ax, dy: Number = by - ay;
			var len: Number = Math.sqrt(dx * dx + dy * dy);
			if (len < 1)
				continue;
			var n: Number = Math.floor(len / 4);
			for (var k: Number = 0; k < n; k++) {
				var x: Number = ax + dx * (k + 0.5) / n, y: Number = ay + dy * (k + 0.5) / n;
				var s: Number = (k % 2 == 0 ? 5 : 3) + InkDraw.Between(-1, 1);
				mc.moveTo(x, y);
				mc.lineTo(x - dy / len * s, y + dx / len * s);
			}
		}
	}

	// the edge of what was seen: soft paper over it, so the drawing fades out instead of stopping
	static function Fog(mc: MovieClip, v: InkView, p: Array): Void
	{
		if (p == undefined)
			return;
		var r: Number = 600 * v.base;
		for (var i: Number = 0; i + 1 < p.length; i += 2) {
			var x: Number = v.U(p[i]), y: Number = v.V(p[i + 1]);
			mc.lineStyle();
			mc.beginGradientFill("radial", [InkDraw.PAPER, InkDraw.PAPER], [100, 0], [90, 255], { matrixType: "box", x: x - r, y: y - r, w: r * 2, h: r * 2, r: 0 });
			InkDraw.Ellipse(mc, x, y, r, r);
			mc.endFill();
		}
	}

	// a line in content coordinates, cut into short pieces that wander a little (a hand, not a ruler)
	static function Wobble(v: InkView, line: Array, j: Number): Array
	{
		var out: Array = [];
		var px: Number = v.U(line[0]), py: Number = v.V(line[1]);
		out.push(px, py);
		for (var i: Number = 2; i < line.length; i += 2) {
			var x: Number = v.U(line[i]), y: Number = v.V(line[i + 1]);
			var dx: Number = x - px, dy: Number = y - py;
			var n: Number = Math.max(1, Math.round(Math.sqrt(dx * dx + dy * dy) / 7));
			for (var k: Number = 1; k <= n; k++) {
				var t: Number = k / n, jj: Number = k == n ? 0 : j;
				out.push(px + dx * t + InkDraw.Between(-jj, jj), py + dy * t + InkDraw.Between(-jj, jj));
			}
			px = x;
			py = y;
		}
		return out;
	}

	static function Dots(mc: MovieClip, v: InkView, p: Array): Void
	{
		InkDraw.Pen(mc, 1.3, InkDraw.INK, 45);
		for (var i: Number = 0; i < p.length; i += 2) {
			var x: Number = v.U(p[i]) + InkDraw.Between(-3, 3), y: Number = v.V(p[i + 1]) + InkDraw.Between(-3, 3);
			mc.moveTo(x, y);
			mc.lineTo(x + 0.6, y + 0.5);
		}
	}

	static function Waves(mc: MovieClip, v: InkView, p: Array): Void
	{
		InkDraw.Pen(mc, 1, InkDraw.INK_WATER, 45);
		for (var i: Number = 0; i < p.length; i += 2) {
			var x: Number = v.U(p[i]) + InkDraw.Between(-2, 2), y: Number = v.V(p[i + 1]) + InkDraw.Between(-2, 2);
			mc.moveTo(x - 4, y);
			mc.curveTo(x - 2, y - 2, x, y);
			mc.curveTo(x + 2, y + 2, x + 4, y);
		}
	}

	// a fir, as old maps draw them: a trunk and three or four widening chevrons, and a short stroke of
	// shadow at its foot
	static function Trees(mc: MovieClip, v: InkView, p: Array): Void
	{
		for (var i: Number = 0; i < p.length; i += 2) {
			var cx: Number = v.U(p[i]), cy: Number = v.V(p[i + 1]);
			var h: Number = InkDraw.Between(10, 14);
			var w: Number = h * InkDraw.Between(0.36, 0.44);
			var lean: Number = InkDraw.Between(-0.6, 0.6);
			var top: Number = cy - h * 0.6;
			InkDraw.Pen(mc, 1, InkDraw.INK, 65);
			mc.moveTo(cx + lean, top);
			mc.lineTo(cx, cy + h * 0.4);  // the trunk
			var n: Number = h > 12 ? 4 : 3;
			for (var k: Number = 0; k < n; k++) {
				var y: Number = top + (k + 0.6) * h * 0.8 / n;
				var half: Number = w * (k + 1) / n;
				var drop: Number = h * 0.16;
				mc.moveTo(cx - half, y + drop);
				mc.lineTo(cx + lean * (1 - k / n), y);
				mc.lineTo(cx + half, y + drop);
			}
			InkDraw.Pen(mc, 1, InkDraw.INK, 30);
			mc.moveTo(cx + 1, cy + h * 0.42);
			mc.lineTo(cx + w * 0.9, cy + h * 0.38);
		}
	}

	// a house's name, written in; its own clip so InkView.Lod can keep it readable at any zoom
	static function Name(mc: MovieClip, v: InkView, l: Object, i: Number, ink: Boolean): Void
	{
		var c: MovieClip = mc.createEmptyMovieClip("n" + i, i + 1);
		c._x = v.U(Number(l.x));
		c._y = v.V(Number(l.y));
		var text: String = String(l.n).toUpperCase();
		var tf: TextField = InkDraw.Text(c, "t", 1, text, v.nameFont, InkTile.NAME_SIZE, InkDraw.INK_DARK, "center");
		var w: Number = tf._width + 6, h: Number = tf._height;
		tf.autoSize = "none";
		tf._width = w;
		tf._height = h;
		tf._x = -w / 2;
		tf._y = -h / 2;
		if (ink) {
			tf.text = "";
			v.pen.Add(InkPen.Write(tf, text));
		}
	}
}
