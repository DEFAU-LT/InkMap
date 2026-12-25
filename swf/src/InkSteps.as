// Ink Map: everyone walking about. Walkers(list) gives where each one is now, in the world (a few times
// a second); every frame they move there smoothly and leave a print every stride. A print seeps in: a
// blot spreads into the paper and fades while the foot darkens. Only the last three steps stay, each
// fainter than the one after it. Above each walker, their name on a ribbon (InkBanner) that unrolls,
// ripples and trails them a little. Drawn in the
// view's own pixels (not zoomed): InkView.MapX / MapY place them.
class InkSteps
{
	// kinds (Scan::Walker)
	static var PERSON: Number = 0;
	static var PLAYER: Number = 1;
	static var GUARD: Number = 2;
	static var HOSTILE: Number = 3;
	static var ANIMAL: Number = 4;

	static var TRAIL: Array = [100, 60, 28];  // the newest step, then the ones before it
	static var SEEP_MS: Number = 900;
	static var SIZE: Number = 1.7;  // prints, times their drawn size

	var mc: MovieClip;
	var prints: MovieClip;
	var banners: MovieClip;
	var lib: MovieClip;       // InkRibbons.swf, loaded into banners: the ribbons live in it
	var ready: Boolean = false;
	var gen: Number = 0;
	var view: InkView;
	var font: String;
	var walkers: Object;  // id -> walker
	var depth: Number = 1;
	var live: Boolean = false;

	function InkSteps(parent: MovieClip, d: Number, v: InkView, f: String)
	{
		mc = parent.createEmptyMovieClip("steps", d);
		view = v;
		font = f;
		Clear();
	}

	static function Colour(kind: Number): Number
	{
		if (kind == InkSteps.PLAYER)
			return 0x7A1A0E;
		if (kind == InkSteps.GUARD)
			return InkDraw.INK_BLUE;
		if (kind == InkSteps.HOSTILE)
			return InkDraw.INK_RED;
		return InkDraw.INK_DARK;
	}

	function Clear(): Void
	{
		prints.removeMovieClip();
		banners.removeMovieClip();
		prints = mc.createEmptyMovieClip("prints", 1);
		banners = mc.createEmptyMovieClip("banners", 2);
		lib = banners.createEmptyMovieClip("lib", 1);
		walkers = {};
		ready = false;
		gen++;
		var self: InkSteps = this;
		var mine: Number = gen;
		var listener: Object = {};
		listener.onLoadInit = function(target: MovieClip): Void {
			if (mine == self.gen)
				self.ready = true;
		};
		var loader: MovieClipLoader = new MovieClipLoader();
		loader.addListener(listener);
		loader.loadClip("InkMap/InkRibbons.swf", lib);
	}

	// closing: every ribbon rolls up; the prints stay
	function Roll(): Void
	{
		for (var k: String in walkers) {
			if (walkers[k].banner != undefined)
				walkers[k].banner.target = 0;
		}
	}

	function Walkers(list: Array): Void
	{
		var seen: Object = {};
		for (var i: Number = 0; i < list.length; i++) {
			var o: Object = list[i];
			var kind: Number = Number(o.k);
			if (kind == InkSteps.PLAYER)
				view.Player(Number(o.x), Number(o.y));
			if (!live)
				continue;
			var key: String = "w" + o.id;
			seen[key] = true;
			var w: Object = walkers[key];
			if (w == undefined) {
				w = { x: Number(o.x), y: Number(o.y), tx: Number(o.x), ty: Number(o.y), lx: Number(o.x), ly: Number(o.y),
					hx: 0, hy: 1, face: Number(o.h), side: 1, kind: kind, still: 0, trail: [], phase: i * 1.7 };
				walkers[key] = w;
				w.name = String(o.n);
				w.key = key;
				Stand(w);
			}
			w.tx = Number(o.x);
			w.ty = Number(o.y);
			w.face = Number(o.h);  // where it is looking: its feet when it stands
			w.kind = kind;
			w.sneak = Number(o.s) == 1;
			w.gone = false;
			if (w.banner != undefined)
				w.banner.target = 1;
		}
		for (var k: String in walkers) {
			if (!seen[k])
				walkers[k].gone = true;
		}
	}

	// every frame: move, print, seep, fade
	function Frame(dt: Number): Void
	{
		var now: Number = getTimer();
		var zs: Number = Math.max(0.35, Math.min(1.3, view.zoom / view.zoom0));
		for (var k: String in walkers) {
			var w: Object = walkers[k];
			if (w.gone) {
				if (w.banner != undefined)
					w.banner.target = 0;  // it rolls up
				for (var g: Number = 0; g < w.trail.length; g++)
					w.trail[g].target = 0;
				if (w.banner == undefined || InkBanner.Draw(w.banner, now, dt)) {
					if (w.banner != undefined)
						w.banner.removeMovieClip();
					for (var q: Number = 0; q < w.trail.length; q++)
						w.trail[q].removeMovieClip();
					delete walkers[k];
					continue;
				}
			} else {
				var f: Number = Math.min(1, dt / 160);
				w.x += (w.tx - w.x) * f;
				w.y += (w.ty - w.y) * f;
				var dx: Number = w.x - w.lx, dy: Number = w.y - w.ly;
				var stride: Number = w.kind == InkSteps.ANIMAL ? 50 : 72;
				if (dx * dx + dy * dy >= stride * stride) {
					var d: Number = Math.sqrt(dx * dx + dy * dy);
					w.hx = dx / d;
					w.hy = dy / d;
					Print(w);
					w.lx = w.x;
					w.ly = w.y;
					w.still = 0;
				} else {
					w.still += dt;
					if (w.still > 1800) {
						Stand(w);  // standing: both feet, again now and then
						w.still = -4000;
					}
				}
			}
			if (!w.gone && w.banner == undefined && ready)
				w.banner = InkBanner.Make(lib, w.key, depth++, w.name, InkSteps.Colour(w.kind), font, w.kind == InkSteps.PLAYER);
			if (!w.gone && w.banner != undefined)
				InkBanner.Draw(w.banner, now, dt);
			// the ribbon trails its walker a little
			var bx: Number = view.MapX(w.x, w.y), by: Number = view.MapY(w.x, w.y);
			if (w.bx == undefined) {
				w.bx = bx;
				w.by = by;
			}
			var lag: Number = Math.min(1, dt / 120);
			w.bx += (bx - w.bx) * lag;
			w.by += (by - w.by) * lag;
			w.banner._x = w.bx;
			w.banner._y = w.by;
			w.banner._xscale = w.banner._yscale = 100 * zs;  // smaller as the map zooms out
			w.banner._rotation = Math.max(-6, Math.min(6, (bx - w.bx) * 0.8));  // leans as it is pulled along
			for (var i: Number = w.trail.length - 1; i >= 0; i--) {
				var p: MovieClip = w.trail[i];
				p._x = view.MapX(p.wx, p.wy);
				p._xscale = p._yscale = 100 * zs;
				p._y = view.MapY(p.wx, p.wy);
				p._rotation = view.spin;  // the prints turn with the map
				var age: Number = now - p.born;
				var s: Number = Math.min(1, age / InkSteps.SEEP_MS);
				p.blot._xscale = p.blot._yscale = 40 + 130 * s;
				p.blot._alpha = 100 * (1 - s);
				p.foot._xscale = p.foot._yscale = (65 + 35 * Math.min(1, age / 260)) * InkSteps.SIZE;
				var to: Number = p.target;
				p._alpha += (to - p._alpha) * Math.min(1, dt / 220);
				if (to == 0 && p._alpha < 2) {
					p.removeMovieClip();
					w.trail.splice(i, 1);
				}
			}
		}
	}

	function Stand(w: Object): Void
	{
		if (!isNaN(w.face)) {
			w.hx = Math.sin(w.face);
			w.hy = Math.cos(w.face);
		}
		Print(w);
		Print(w);
	}

	// one print, turned the way they walk; left and right feet in turn
	function Print(w: Object): Void
	{
		w.side = -w.side;
		var p: MovieClip = prints.createEmptyMovieClip("p" + depth, depth++);
		var off: Number = w.kind == InkSteps.ANIMAL ? 6 : 9;  // world units either side of the path
		p.wx = w.x - w.hy * off * w.side;
		p.wy = w.y + w.hx * off * w.side;
		var c: Number = InkSteps.Colour(w.kind);
		var blot: MovieClip = p.createEmptyMovieClip("blot", 1);
		blot.lineStyle();
		blot.beginGradientFill("radial", [c, c], [45, 0], [0, 255], { matrixType: "box", x: -5 * InkSteps.SIZE, y: -5 * InkSteps.SIZE, w: 10 * InkSteps.SIZE, h: 10 * InkSteps.SIZE, r: 0 });
		InkDraw.Ellipse(blot, 0, 0, 5 * InkSteps.SIZE, 5 * InkSteps.SIZE);
		blot.endFill();
		var foot: MovieClip = p.createEmptyMovieClip("foot", 2);
		foot._xscale = foot._yscale = 100 * InkSteps.SIZE;
		foot._rotation = Math.atan2(-w.hy, w.hx) * 180 / Math.PI + 90;  // drawn pointing up
		foot.lineStyle();
		if (w.kind == InkSteps.ANIMAL) {
			foot.beginFill(c, 100);
			InkDraw.Ellipse(foot, 0, 0.8, 1.5, 1.3);
			foot.endFill();
			for (var i: Number = 0; i < 3; i++) {
				foot.beginFill(c, 100);
				InkDraw.Ellipse(foot, -1.4 + i * 1.4, -1.6 + (i == 1 ? -0.4 : 0), 0.55, 0.65);
				foot.endFill();
			}
		} else {
			// a boot: the sole, and the heel behind it
			foot.beginFill(c, 100);
			InkDraw.Ellipse(foot, 0, -1.4, 1.5, 2.3);
			foot.endFill();
			foot.beginFill(c, 100);
			InkDraw.Ellipse(foot, 0, 2.4, 1.1, 1.1);
			foot.endFill();
		}
		p.full = w.sneak ? 45 : 100;
		p._alpha = 0;
		p.born = getTimer();
		w.trail.push(p);
		var n: Number = w.trail.length;
		for (var k: Number = 0; k < n; k++) {
			var r: Number = n - 1 - k;
			w.trail[k].target = r < InkSteps.TRAIL.length ? InkSteps.TRAIL[r] * w.trail[k].full / 100 : 0;
		}
	}
}
