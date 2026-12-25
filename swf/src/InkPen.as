// Ink Map: the pen. Lines draw themselves stroke by stroke, writing appears letter by letter: a queue
// of strokes, many going at once (a map fills in all over, not one line after another). fast > 1 while
// the map opens.
class InkPen
{
	static var SPEED: Number = 0.45;   // a stroke: drawn pixels per ms
	static var WRITE: Number = 0.03;   // writing: letters per ms
	static var AT_ONCE: Number = 40;   // strokes going at the same time

	var queue: Array;
	var active: Array;
	var fast: Number = 1;

	function InkPen()
	{
		queue = [];
		active = [];
	}

	function Clear(): Void
	{
		queue = [];
		active = [];
	}

	function Add(op: Object): Void
	{
		queue.push(op);
	}

	function Busy(): Boolean
	{
		return queue.length > 0 || active.length > 0;
	}

	function Frame(dt: Number): Void
	{
		var max: Number = InkPen.AT_ONCE * fast;
		while (active.length < max && queue.length > 0)
			active.push(queue.shift());
		for (var i: Number = active.length - 1; i >= 0; i--) {
			var op: Object = active[i];
			if (op.mc._name == undefined || InkPen.Step(op, dt * fast))
				active.splice(i, 1);
		}
	}

	// a stroke: the points (content coordinates: x, y, x, y...), its width, colour, alpha
	static function Line(mc: MovieClip, p: Array, th: Number, c: Number, a: Number): Object
	{
		return { k: 0, mc: mc, p: p, i: 2, x: p[0], y: p[1], th: th, c: c, a: a };
	}

	// writing: the field (empty) and what it will say
	static function Write(tf: TextField, s: String): Object
	{
		return { k: 1, mc: tf._parent, tf: tf, s: s, n: 0, r: Math.max(InkPen.WRITE, s.length / 1200) };  // a long row: no more than about a second
	}

	// draw a_dt's worth; true: done
	static function Step(op: Object, dt: Number): Boolean
	{
		if (op.k == 2)
			InkTile.Make(op);  // writing whose field is made when the pen reaches it
		if (op.k == 1) {
			op.n += dt * op.r;
			var n: Number = Math.min(op.s.length, Math.floor(op.n));
			op.tf.text = op.s.substr(0, n);
			return n >= op.s.length;
		}
		var mc: MovieClip = op.mc;
		var p: Array = op.p;
		var left: Number = dt * InkPen.SPEED;
		InkDraw.Pen(mc, op.th, op.c, op.a);
		mc.moveTo(op.x, op.y);
		while (left > 0 && op.i < p.length) {
			var tx: Number = p[op.i], ty: Number = p[op.i + 1];
			var dx: Number = tx - op.x, dy: Number = ty - op.y;
			var d: Number = Math.sqrt(dx * dx + dy * dy);
			if (d <= left) {
				mc.lineTo(tx, ty);
				op.x = tx;
				op.y = ty;
				op.i += 2;
				left -= d;
			} else {
				var f: Number = left / d;
				op.x += dx * f;
				op.y += dy * f;
				mc.lineTo(op.x, op.y);
				left = 0;
			}
		}
		return op.i >= p.length;
	}

	// at once (no pen): a tile redrawn because a neighbour changed
	static function Now(op: Object): Void
	{
		InkPen.Step(op, 100000000);
	}
}
