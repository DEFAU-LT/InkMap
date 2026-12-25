// Ink Map: the phrase written on the blank note. Each letter seeps into the paper as it is written: a
// blot of ink spreads under it and fades while the letter darkens. When the phrase is done (or wrong)
// it sinks back into the paper, letter after letter: the ink spreads once more and the letter fades.
// Auto(text): the note writes a known phrase itself, then lets it sink.
class InkPhrase
{
	var mc: MovieClip;
	var line: MovieClip;
	var letters: Array;        // { c (clip), ch, t (ms since written), gone (ms since sinking, or -1) }
	var font: String;
	var size: Number;
	var maxW: Number;
	var fit: Number;      // the writing's scale, settled at the first letter
	var sinking: Boolean = false;
	var gone: Boolean = false;   // sunk away entirely
	var autoText: String = "";
	var autoAt: Number = 0;
	var autoLeft: Number = -1;   // ms till the written phrase sinks by itself (-1: not writing itself)
	var widths: Object;
	var color: Number;

	function InkPhrase(parent: MovieClip, depth: Number, x: Number, y: Number, w: Number, f: String, s: Number, col: Number)
	{
		color = col != undefined ? col : InkDraw.INK;  // pale, written on the cover's blot
		letters = [];
		widths = {};
		mc = parent.createEmptyMovieClip("phrase", depth);
		mc._x = x;
		mc._y = y;
		line = mc.createEmptyMovieClip("line", 1);
		font = f;
		size = s;
		maxW = w;
	}

	function Width(ch: String): Number
	{
		if (ch == " ")
			return size * 0.3;
		if (widths[ch] != undefined)
			return widths[ch];
		var tf: TextField = InkDraw.Text(mc, "m", 9999, ch, font, size, InkDraw.INK, "left");
		widths[ch] = Math.max(2, tf.textWidth);
		tf.removeTextField();
		return widths[ch];
	}

	// the phrase as written now: new letters seep in, removed ones fade
	function Set(text: String): Void
	{
		if (sinking)
			return;
		gone = false;
		var keep: Number = 0;
		while (keep < letters.length && keep < text.length && letters[keep].ch == text.charAt(keep))
			keep++;
		for (var i: Number = letters.length - 1; i >= keep; i--) {
			letters[i].c.removeMovieClip();
			letters.splice(i, 1);
		}
		for (var j: Number = keep; j < text.length; j++) {
			var ch: String = text.charAt(j);
			var c: MovieClip = line.createEmptyMovieClip("l" + j + "_" + getTimer(), line.getNextHighestDepth());
			// the ink bleeding into the paper round the strokes: two faint copies, a little wider
			c.b1 = InkDraw.Text(c, "b1", 1, ch, font, size, color, "left");
			c.b2 = InkDraw.Text(c, "b2", 2, ch, font, size, color, "left");
			var tf: TextField = InkDraw.Text(c, "t", 3, ch, font, size, color, "left");
			c.tf = tf;
			c._alpha = 0;
			letters.push({ c: c, ch: ch, t: 0, gone: 0, sink: false, w: Width(ch) });
		}
		Layout();
	}

	function Layout(): Void
	{
		var total: Number = 0;
		for (var i: Number = 0; i < letters.length; i++)
			total += letters[i].w;
		// one size from the first letter: room for a phrase of about 45 letters (or the known one), so the
		// writing doesn't shrink as it grows; only a longer one makes it smaller still
		if (fit == undefined) {
			var sample: String = autoText.length > 45 ? autoText : "Ink, wake. Show me who walks here, and where.";
			var room: Number = 0;
			for (var s: Number = 0; s < sample.length; s++)
				room += Width(sample.charAt(s));
			fit = room > maxW ? maxW / room : 1;
		}
		var k: Number = Math.min(fit, total > maxW ? maxW / total : 1);
		line._xscale = line._yscale = k * 100;
		var x: Number = -total / 2;
		for (var j: Number = 0; j < letters.length; j++) {
			var l: Object = letters[j];
			l.c._x = x;
			x += l.w;
		}
	}

	// the phrase sinks into the paper, letter after letter
	function Sink(): Void
	{
		if (sinking)
			return;
		sinking = true;
		for (var i: Number = 0; i < letters.length; i++)
			letters[i].gone = -i * 35;  // one after another, quickly
		for (var k: Number = 0; k < letters.length; k++)
			letters[k].sink = true;
		if (letters.length == 0)
			gone = true;
	}

	// wrong words: they sink, and the paper is blank for another try
	function Wrong(): Void
	{
		Sink();
	}

	function Auto(text: String): Void
	{
		autoText = text;
		autoAt = 0;
		autoLeft = 600;
	}

	// the two faint copies round a letter: scaled about its middle, a hair apart
	static function Bleed(c: MovieClip, scale: Number, alpha: Number): Void
	{
		var tf: TextField = c.tf;
		var w: Number = tf._width, h: Number = tf._height;
		var b1: TextField = c.b1, b2: TextField = c.b2;
		b1._xscale = b1._yscale = scale;
		b2._xscale = b2._yscale = scale + 4;
		b1._x = -w * (scale / 100 - 1) / 2 + 0.6;
		b1._y = -h * (scale / 100 - 1) / 2;
		b2._x = -w * ((scale + 4) / 100 - 1) / 2 - 0.6;
		b2._y = -h * ((scale + 4) / 100 - 1) / 2 + 0.5;
		b1._alpha = b2._alpha = Math.max(0, alpha);
	}

	static function Part(t: Number, a: Number, b: Number): Number
	{
		return Math.max(0, Math.min(1, (t - a) / (b - a)));
	}

	function Frame(dt: Number): Void
	{
		if (autoText != "" && !sinking) {  // writing itself, a letter at a time
			autoAt += dt;
			var n: Number = Math.min(autoText.length, Math.floor(autoAt / 75));
			if (n > letters.length)
				Set(autoText.substr(0, n));
			if (n >= autoText.length) {
				autoLeft -= dt;
				if (autoLeft <= 0)
					Sink();
			}
		}
		var left: Number = 0;
		for (var i: Number = 0; i < letters.length; i++) {
			var l: Object = letters[i];
			var c: MovieClip = l.c;
			if (!l.sink) {  // the ink comes up out of the paper: the bleed first, the stroke after
				l.t += dt;
				var a: Number = InkPhrase.Part(l.t, 0, 650);
				c._alpha = 100;
				InkPhrase.Bleed(c, 104 + 10 * (1 - a), 22 * InkPhrase.Part(l.t, 0, 250) - 12 * InkPhrase.Part(l.t, 250, 900));
				c.tf._alpha = 100 * a * a;
			} else {  // soaking back in: the bleed spreads and pales, the stroke goes with it
				l.gone += dt;
				var g: Number = InkPhrase.Part(l.gone, 0, 900);
				InkPhrase.Bleed(c, 108 + 22 * g, 10 + 14 * Math.sin(Math.PI * Math.min(1, g * 1.4)) - 10 * g);
				c.tf._alpha = 100 * (1 - InkPhrase.Part(l.gone, 100, 650));
				if (g < 1)
					left++;
			}
		}
		if (sinking && left == 0) {
			for (var j: Number = 0; j < letters.length; j++)
				letters[j].c.removeMovieClip();
			letters = [];
			sinking = false;
			gone = true;
		}
	}
}
