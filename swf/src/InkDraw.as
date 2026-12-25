// Ink Map: drawing helpers (parchment, ink shapes, text). Everything is drawn in code: an original
// look (no picture files). A small seeded random, so the same place draws the same way each time.
class InkDraw
{
	static var INK: Number = 0x5A2616;       // a rusty brown-red, like old iron-gall ink
	static var INK_DARK: Number = 0x3C170C;  // where it pools
	static var INK_WATER: Number = 0x4A3A3A;
	static var INK_BLUE: Number = 0x2C3F5C;
	static var INK_RED: Number = 0x9A1C10;
	static var PAPER: Number = 0xF1E2BC;
	static var PAPER_DARK: Number = 0xD9C08E;
	static var seed: Number = 1;

	static function Seed(s: Number): Void
	{
		InkDraw.seed = Math.floor(Math.abs(s)) % 2147483646 + 1;
	}

	static function R(): Number
	{
		InkDraw.seed = (InkDraw.seed * 16807) % 2147483647;
		return (InkDraw.seed - 1) / 2147483646;
	}

	static function Between(a: Number, b: Number): Number
	{
		return a + (b - a) * InkDraw.R();
	}

	static function Hash(text: String): Number
	{
		var h: Number = 7;
		for (var i: Number = 0; i < text.length; i++)
			h = (h * 31 + text.charCodeAt(i)) % 1000003;
		return h;
	}

	// a pen whose width stays the same however far the map is zoomed (Flash 8's noScale "none"); called
	// through Object so the compiler takes the extra arguments whatever its MovieClip declares
	static function Pen(mc: MovieClip, th: Number, c: Number, a: Number): Void
	{
		var o: Object = mc;
		o.lineStyle(th, c, a, false, "none", "round", "round");
	}

	static function Box(mc: MovieClip, x: Number, y: Number, w: Number, h: Number, color: Number, alpha: Number): Void
	{
		mc.lineStyle();
		mc.beginFill(color, alpha);
		mc.moveTo(x, y);
		mc.lineTo(x + w, y);
		mc.lineTo(x + w, y + h);
		mc.lineTo(x, y + h);
		mc.lineTo(x, y);
		mc.endFill();
	}

	static function Ellipse(mc: MovieClip, cx: Number, cy: Number, rx: Number, ry: Number): Void
	{
		var n: Number = 16;
		mc.moveTo(cx + rx, cy);
		for (var i: Number = 1; i <= n; i++) {
			var a: Number = i / n * Math.PI * 2, m: Number = (i - 0.5) / n * Math.PI * 2;
			var k: Number = 1 / Math.cos(Math.PI / n);
			mc.curveTo(cx + Math.cos(m) * rx * k, cy + Math.sin(m) * ry * k, cx + Math.cos(a) * rx, cy + Math.sin(a) * ry);
		}
	}

	// a sheet of parchment: warm paper, darker edges, stains, fibres
	static function Paper(mc: MovieClip, x: Number, y: Number, w: Number, h: Number, s: Number): Void
	{
		InkDraw.Seed(s);
		mc.lineStyle();
		mc.beginGradientFill("radial", [0xEFDDB4, 0xE2C995, 0xC9A56D], [100, 100, 100], [0, 170, 255],
			{ matrixType: "box", x: x - w * 0.15, y: y - h * 0.2, w: w * 1.3, h: h * 1.4, r: 0 });
		mc.moveTo(x, y);
		mc.lineTo(x + w, y);
		mc.lineTo(x + w, y + h);
		mc.lineTo(x, y + h);
		mc.lineTo(x, y);
		mc.endFill();
		// stains
		var stains: Number = Math.round(w * h / 60000) + 3;
		for (var i: Number = 0; i < stains; i++) {
			var r: Number = InkDraw.Between(20, 90);
			var sx: Number = InkDraw.Between(x + r, x + w - r), sy: Number = InkDraw.Between(y + r, y + h - r);
			mc.beginGradientFill("radial", [0x8A6233, 0x8A6233], [InkDraw.Between(6, 14), 0], [0, 255],
				{ matrixType: "box", x: sx - r, y: sy - r, w: r * 2, h: r * 2, r: 0 });
			InkDraw.Ellipse(mc, sx, sy, r, r * InkDraw.Between(0.6, 1));
			mc.endFill();
		}
		// fibres
		var fibres: Number = Math.round(w * h / 1500);
		for (var j: Number = 0; j < fibres; j++) {
			var fx: Number = InkDraw.Between(x, x + w), fy: Number = InkDraw.Between(y, y + h);
			var a: Number = InkDraw.Between(0, Math.PI), l: Number = InkDraw.Between(3, 12);
			mc.lineStyle(1, 0x7A5A30, InkDraw.Between(5, 14));
			mc.moveTo(fx, fy);
			mc.lineTo(fx + Math.cos(a) * l, fy + Math.sin(a) * l);
		}
		// darker rim
		mc.lineStyle(6, 0x6E4E28, 18);
		mc.moveTo(x + 3, y + 3);
		mc.lineTo(x + w - 3, y + 3);
		mc.lineTo(x + w - 3, y + h - 3);
		mc.lineTo(x + 3, y + h - 3);
		mc.lineTo(x + 3, y + 3);
		mc.lineStyle();
	}

	// a slightly shaky ink line (drawn by hand)
	static function Line(mc: MovieClip, x1: Number, y1: Number, x2: Number, y2: Number): Void
	{
		var dx: Number = x2 - x1, dy: Number = y2 - y1, l: Number = Math.sqrt(dx * dx + dy * dy);
		var n: Number = Math.max(1, Math.round(l / 40));
		mc.moveTo(x1, y1);
		for (var i: Number = 1; i <= n; i++) {
			var t: Number = i / n, j: Number = i == n ? 0 : 1.1;
			mc.lineTo(x1 + dx * t + InkDraw.Between(-j, j), y1 + dy * t + InkDraw.Between(-j, j));
		}
	}

	static function Text(mc: MovieClip, name: String, depth: Number, text: String, font: String, size: Number, color: Number, align: String): TextField
	{
		mc.createTextField(name, depth, 0, 0, 10, 10);
		var tf: TextField = mc[name];
		tf.embedFonts = true;
		tf.selectable = false;
		tf.autoSize = align == "center" ? "center" : (align == "right" ? "right" : "left");
		var f: TextFormat = new TextFormat(font, size, color);
		f.align = align;
		tf.setNewTextFormat(f);
		tf.text = text;
		return tf;
	}
}
