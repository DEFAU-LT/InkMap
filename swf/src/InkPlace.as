// Ink Map: what stays put on the sheet: the border, the title, the compass. The place itself is drawn
// by InkView / InkTile.
class InkPlace
{
	static var MAP_W: Number = 1680;  // the drawn area (the sheet is a little larger)
	static var MAP_H: Number = 840;

	// the frame, the title, the compass
	static function Frame(mc: MovieClip, title: String, sub: String): Void
	{
		var w: Number = InkPlace.MAP_W + 30, h: Number = InkPlace.MAP_H + 70;
		InkDraw.Seed(11);
		mc.lineStyle(2.5, InkDraw.INK, 85);
		InkPlace.Rect(mc, w, h, 0);
		mc.lineStyle(1, InkDraw.INK, 60);
		InkPlace.Rect(mc, w - 14, h - 14, 0);
		// corner knots
		mc.lineStyle(1.5, InkDraw.INK, 70);
		var cx: Array = [-1, 1, 1, -1], cy: Array = [-1, -1, 1, 1];
		for (var i: Number = 0; i < 4; i++) {
			var x: Number = cx[i] * (w / 2 - 7), y: Number = cy[i] * (h / 2 - 7);
			InkDraw.Ellipse(mc, x, y, 9, 9);
			InkDraw.Ellipse(mc, x, y, 4, 4);
		}
		// title band
		var t: TextField = InkDraw.Text(mc, "title", 10, title, "$HandwrittenFont", 46, InkDraw.INK, "center");
		t._x = -t._width / 2;
		t._y = -h / 2 + 8;
		var s: TextField = InkDraw.Text(mc, "sub", 11, sub, "$HandwrittenFont", 20, InkDraw.INK, "center");
		s._x = -s._width / 2;
		s._y = t._y + t._height - 6;
		mc.lineStyle(1, InkDraw.INK, 55);
		var ly: Number = s._y + s._height + 2;
		InkDraw.Line(mc, -t._width / 2 - 40, ly, t._width / 2 + 40, ly);
		InkPlace.Compass(mc, w / 2 - 95, h / 2 - 95);
	}

	static function Rect(mc: MovieClip, w: Number, h: Number, j: Number): Void
	{
		InkDraw.Line(mc, -w / 2, -h / 2, w / 2, -h / 2);
		InkDraw.Line(mc, w / 2, -h / 2, w / 2, h / 2);
		InkDraw.Line(mc, w / 2, h / 2, -w / 2, h / 2);
		InkDraw.Line(mc, -w / 2, h / 2, -w / 2, -h / 2);
	}

	// an eight-pointed star with an N
	static function Compass(mc: MovieClip, x: Number, y: Number): Void
	{
		var c: MovieClip = mc.createEmptyMovieClip("compass", 20);
		c._x = x;
		c._y = y;
		c.lineStyle(1.2, InkDraw.INK, 80);
		InkDraw.Ellipse(c, 0, 0, 46, 46);
		InkDraw.Ellipse(c, 0, 0, 40, 40);
		for (var i: Number = 0; i < 8; i++) {
			var a: Number = i / 8 * Math.PI * 2 - Math.PI / 2;
			var r: Number = i % 2 == 0 ? 56 : 30;
			var l: Number = a - 0.22, rr: Number = a + 0.22;
			c.beginFill(InkDraw.INK, i % 4 == 0 ? 75 : 25);
			c.moveTo(0, 0);
			c.lineTo(Math.cos(l) * 9, Math.sin(l) * 9);
			c.lineTo(Math.cos(a) * r, Math.sin(a) * r);
			c.lineTo(Math.cos(rr) * 9, Math.sin(rr) * 9);
			c.lineTo(0, 0);
			c.endFill();
		}
		var n: TextField = InkDraw.Text(c, "n", 1, "N", "$HandwrittenFont", 22, InkDraw.INK, "center");
		n._x = -n._width / 2;
		n._y = -84;
	}
}
