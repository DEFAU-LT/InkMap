// Ink Map: the blank note's cover, while the phrase is asked for. The pictures are in InkCover.swf
// (tools/cover/make_cover.py): the blot of ink in the middle as a flipbook (drops land, splash and soak
// out along the paper into the blot; its last frame the dry blot), the title on it, and a ribbon of small
// handwriting under it in parts (w0, w1...). The blot comes, the title comes up in it, the ribbon writes
// itself, and footsteps walk round the edges (InkCoverArt). Sink(): it all soaks
// into the paper, and the map comes.
class InkCover
{
	static var PAGE_W: Number = 1500;
	static var PAGE_H: Number = 1060;

	var mc: MovieClip;
	var lib: MovieClip;        // InkCover.swf
	var steps: MovieClip;
	var prints: Array;         // per trail, its print clips
	var k: Number = 1;         // the design page to the note
	var t: Number = 0;         // seconds since the pictures came
	var ready: Boolean = false;
	var sinking: Boolean = false;
	var sunk: Number = 0;      // seconds since it began to soak in
	var done: Boolean = false;
	var go: Boolean = true;    // false: waits (the note still opening)
	var born: Number;          // when made (getTimer): a cover whose pictures never come doesn't hold things up
	var receding: Number = -1; // seconds since the ink began to draw back (-1: not yet)

	function InkCover(parent: MovieClip, depth: Number, vw: Number)
	{
		born = getTimer();
		mc = parent.createEmptyMovieClip("cover", depth);
		k = Math.min(vw / InkCover.PAGE_W, 1080 / InkCover.PAGE_H);
		mc._xscale = mc._yscale = k * 100;
		mc._x = vw / 2 - InkCover.PAGE_W / 2 * k;
		mc._y = 540 - InkCover.PAGE_H / 2 * k;
		steps = mc.createEmptyMovieClip("steps", 1);
		prints = [];
		var trails: Array = InkCoverArt.TRAILS;
		var n: Number = 0;
		for (var j: Number = 0; j < trails.length; j++) {
			var list: Array = [];
			for (var i: Number = 0; i < trails[j].length; i++) {
				var p: Array = trails[j][i];
				list.push(InkCover.Print(steps, n++, p[0], p[1], p[2], p[3] == 1));
			}
			prints.push(list);
		}
		lib = mc.createEmptyMovieClip("lib", 2);
		var self: InkCover = this;
		var listener: Object = {};
		listener.onLoadInit = function(target: MovieClip): Void {
			self.Loaded();
		};
		var loader: MovieClipLoader = new MovieClipLoader();
		loader.addListener(listener);
		loader.loadClip("InkMap/InkCover.swf", lib);
	}

	function Loaded(): Void
	{
		lib["blot"].gotoAndStop(1);
		lib["dry"]._visible = false;
		ready = true;
		t = 0;
		Show(0);
	}

	// a boot print, its toe the way it walks
	static function Print(parent: MovieClip, n: Number, x: Number, y: Number, turn: Number, left: Boolean): MovieClip
	{
		var c: MovieClip = parent.createEmptyMovieClip("p" + n, n + 1);
		c._x = x;
		c._y = y;
		c._rotation = turn;
		var f: MovieClip = c.createEmptyMovieClip("f", 1);
		f._x = left ? -7 : 7;
		f._xscale = left ? -100 : 100;
		f.beginFill(0x8C2B2B, 100);
		f.moveTo(0, -15);
		f.curveTo(8, -14, 6, 0);
		f.curveTo(5, 4, 4, 5);
		f.lineTo(-3, 5);
		f.curveTo(-6, 0, -6, -6);
		f.curveTo(-6, -14, 0, -15);
		f.endFill();
		f.beginFill(0x8C2B2B, 100);
		f.moveTo(-4, 8);
		f.lineTo(4, 8);
		f.curveTo(4.5, 16, 0, 16);
		f.curveTo(-4.5, 16, -4, 8);
		f.endFill();
		c._alpha = 0;
		c._visible = false;
		return c;
	}

	function Sink(): Void
	{
		if (sinking)
			return;
		sinking = true;
		sunk = 0;
	}

	static function Part(t: Number, a: Number, b: Number): Number
	{
		return Math.max(0, Math.min(1, (t - a) / (b - a)));
	}

	static function Ease(t: Number): Number
	{
		return 1 - Math.pow(1 - t, 3);
	}

	// a clip's opacity; hidden outright at nothing, so it costs nothing to draw
	static function Fade(c: MovieClip, a: Number): Void
	{
		var shown: Boolean = a > 0.5;
		if (c._visible != shown)
			c._visible = shown;
		if (shown && c._alpha != a)
			c._alpha = a;
	}

	// the cover coming: the blot frame by frame, then the dry blot at full size over it, the title, the
	// ribbon written part after part, the steps; gone (soak 1) they fade with it
	function Show(away: Number): Void
	{
		var keep: Number = 1 - away;
		var blot: MovieClip = lib["blot"];
		var dur: Number = InkCoverArt.FLIP_N / InkCoverArt.FLIP_FPS;
		var f: Number = Math.min(InkCoverArt.FLIP_N + 1, Math.floor(t * InkCoverArt.FLIP_FPS) + 1);
		if (blot._currentframe != f)
			blot.gotoAndStop(f);
		InkCover.Fade(lib["dry"], 100 * InkCover.Part(t, dur, dur + 0.3));
		Words(keep);
		Steps(keep);
	}

	// going: the title, the writing and the steps fade first; the dry blot gives way to the flipbook and
	// it plays backwards, quicker: the ink draws back into the drops it came from, and they are gone
	// all of it there: the blot, its title, the whole ribbon of writing (a known phrase may write itself now)
	function Complete(): Boolean
	{
		var dur: Number = InkCoverArt.FLIP_N / InkCoverArt.FLIP_FPS;
		if (!ready)
			return getTimer() - born > 5000;  // InkCover.swf missing: no cover to wait for
		return t >= dur - 0.45 + InkCoverArt.PIECES * 0.09 + 0.2;
	}

	// the phrase has sunk into the paper: now the ink draws back
	function Recede(): Void
	{
		if (sinking && receding < 0)
			receding = 0;
	}

	function ShowGoing(s: Number): Boolean
	{
		var keep: Number = 1 - InkCover.Part(s, 0, 0.5);
		if (receding < 0 && s > 3)
			receding = 0;  // never told: go anyway
		Words(keep);  // (t stands still: what had not come yet doesn't)
		Steps(keep);
		if (receding < 0)
			return true;  // the ink waits for the phrase to sink
		s = receding;
		var dur: Number = InkCoverArt.FLIP_N / InkCoverArt.FLIP_FPS;
		InkCover.Fade(lib["dry"], 100 * InkCover.Part(t, dur, dur + 0.3) * (1 - InkCover.Part(s, 0, 0.15)));
		var blot: MovieClip = lib["blot"];
		var from: Number = Math.min(InkCoverArt.FLIP_N + 1, Math.floor(t * InkCoverArt.FLIP_FPS) + 1);
		var f: Number = from - Math.floor(s * InkCoverArt.FLIP_FPS * 1.6);
		if (f < 1)
			return false;
		if (blot._currentframe != f)
			blot.gotoAndStop(f);
		return true;
	}

	function Words(keep: Number): Void
	{
		var dur: Number = InkCoverArt.FLIP_N / InkCoverArt.FLIP_FPS;
		InkCover.Fade(lib["title"], 100 * keep * InkCover.Part(t, dur - 0.3, dur + 0.5));
		for (var i: Number = 0; i < InkCoverArt.PIECES; i++) {
			var w: MovieClip = lib["w" + i];
			if (w != undefined)
				InkCover.Fade(w, 100 * keep * InkCover.Part(t, dur - 0.8 + i * 0.09, dur - 0.45 + i * 0.09));
		}
	}

	// the steps: each trail walked again and again, the newest print darkest, the old ones fading
	function Steps(keep: Number): Void
	{
		for (var j: Number = 0; j < prints.length; j++) {
			var list: Array = prints[j];
			var span: Number = list.length + 9;
			var head: Number = (t - 0.8 - j * 0.9) * 2.6;
			if (head >= 0)
				head = head % span;
			for (var p: Number = 0; p < list.length; p++) {
				var d: Number = head - p;
				var a: Number = head < 0 || d < 0 ? 0 : (d < 1 ? d : Math.max(0, 1 - (d - 1) / 8));
				InkCover.Fade(list[p], 60 * a * keep);
			}
		}
	}

	function Frame(dt: Number): Void
	{
		if (!ready && sinking) {  // never loaded: nothing to soak away
			done = true;
			mc._visible = false;
			return;
		}
		if (!ready || done || (!go && !sinking))
			return;
		if (sinking) {
			sunk += dt / 1000;
			if (receding >= 0)
				receding += dt / 1000;
			if (!ShowGoing(sunk)) {
				done = true;
				mc._visible = false;
			}
			return;
		}
		t += dt / 1000;
		Show(0);
	}
}
