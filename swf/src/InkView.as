// Ink Map: the window onto the world. The tiles live in "world", drawn in content coordinates (world
// units x base, from an origin near where the map opened) and scaled by the zoom; the view follows the
// player unless dragged. The plugin reads viewX / viewY / viewR / viewEpoch (set by InkMap) to know which
// tiles to send; a new epoch: everything is sent again (the drawing started over).
class InkView
{
	static var MIN_ZOOM: Number = 0.3;
	static var MAX_ZOOM: Number = 12;

	var mc: MovieClip;
	var world: MovieClip;
	var layer: MovieClip;        // the tiles
	var fog: MovieClip;          // over them: the edge of what was seen
	var fogs: Object;
	var pins: MovieClip;         // the world map's places (InkPins)
	var tiles: Object;
	var pen: InkPen;
	var base: Number;            // content pixels per world unit
	var zoom: Number = 1;
	var cx: Number = 0;          // the middle of the view, world
	var cy: Number = 0;
	var ox: Number = 0;          // the drawing's origin, world
	var oy: Number = 0;
	var px: Number = 0;          // the player, world
	var py: Number = 0;
	var follow: Boolean = true;
	var w: Number;
	var h: Number;
	var epoch: Number = 0;
	var lodZoom: Number = -1;
	var scriptFont: String;
	var scriptSize: Number = 3;  // the walls' writing: a line of it to a ring (32 world units)
	var handFont: String = "$HandwrittenFont";
	var zoom0: Number = 1;       // the zoom it opened at (ribbons and prints are their full size there)
	var nameFont: String;
	var shimmer: Number = 0;
	var spin: Number = 0;        // the map turned (degrees, the way the screen turns): the player's facing up
	var spinTo: Number = 0;
	var spinNames: Number = 0;   // the names last turned upright for this

	function InkView(parent: MovieClip, depth: Number, vw: Number, vh: Number, b: Number, script: String, names: String)
	{
		mc = parent.createEmptyMovieClip("view", depth);
		w = vw;
		h = vh;
		base = b;
		pen = new InkPen();
		scriptFont = script;
		nameFont = names;
	}

	// start the drawing over around (x, y): a new space, or panned very far
	function Reset(x: Number, y: Number): Void
	{
		if (world != undefined)
			world.removeMovieClip();
		world = mc.createEmptyMovieClip("world", 1);
		layer = world.createEmptyMovieClip("layer", 1);
		fog = world.createEmptyMovieClip("fog", 2);
		pins = world.createEmptyMovieClip("pins", 3);
		tiles = {};
		fogs = {};
		pen.Clear();
		ox = x;
		oy = y;
		cx = x;
		cy = y;
		epoch++;
		lodZoom = -1;
		Apply();
	}

	function U(x: Number): Number
	{
		return (x - ox) * base;
	}

	function V(y: Number): Number
	{
		return -(y - oy) * base;
	}

	// world -> the view's own pixels (the middle of the map = 0, 0), turned with the map
	function MapX(x: Number, y: Number): Number
	{
		var a: Number = spin * Math.PI / 180;
		return (x - cx) * base * zoom * Math.cos(a) + (y - cy) * base * zoom * Math.sin(a);
	}

	function MapY(x: Number, y: Number): Number
	{
		var a: Number = spin * Math.PI / 180;
		return (x - cx) * base * zoom * Math.sin(a) - (y - cy) * base * zoom * Math.cos(a);
	}

	// the houses' names stay upright however the map is turned
	function NamesUp(t: MovieClip): Void
	{
		for (var k: String in t.names) {
			var c: MovieClip = t.names[k];
			if (typeof(c) == "movieclip")
				c._rotation = -spin;
		}
	}

	function Radius(): Number
	{
		return Math.sqrt(w * w + h * h) / 2 / (base * zoom);
	}

	function Tile(d: Object): Void
	{
		var id: String = String(d.id);
		var old: MovieClip = tiles[id];
		var depth: Number = old != undefined ? old.getDepth() : layer.getNextHighestDepth();
		if (old != undefined)
			old.removeMovieClip();
		var t: MovieClip = layer.createEmptyMovieClip("t" + depth, depth);
		tiles[id] = t;
		InkTile.Draw(t, d, this, Number(d.ink) == 1 && old == undefined);  // drawn before: replaced at once, not inked again
		NamesUp(t);
	}

	// the player has seen more: the tile's squares now shown (bits), the new ones inked in
	function Seen(id: String, s0: Number, s1: Number): Void
	{
		var t: MovieClip = tiles[id];
		if (t == undefined)
			return;
		InkTile.Show(t, this, s0, s1, true);
		NamesUp(t);
	}

	function Drop(id: String): Void
	{
		var t: MovieClip = tiles[id];
		if (t != undefined)
			t.removeMovieClip();
		delete tiles[id];
		if (fogs[id] != undefined)
			fogs[id].removeMovieClip();
		delete fogs[id];
	}

	function Player(x: Number, y: Number): Void
	{
		px = x;
		py = y;
	}

	function Frame(dt: Number): Void
	{
		if (follow) {
			var f: Number = Math.min(1, dt / 300);
			cx += (px - cx) * f;
			cy += (py - cy) * f;
		}
		if (Math.abs(cx - ox) > 60000 || Math.abs(cy - oy) > 60000) {
			var keepX: Number = cx, keepY: Number = cy;
			Reset(keepX, keepY);
		}
		Apply();
		if (zoom != lodZoom) {
			lodZoom = zoom;
			for (var k: String in tiles)
				Lod(tiles[k]);
		}
		pen.Frame(dt);
		shimmer += dt;
		if (shimmer > 260) {  // now and then a piece of the writing lifts, changes, and settles again
			shimmer = 0;
			InkTile.Shimmer();
		}
		InkTile.Float(dt);
		InkPins.Frame(this, dt);
		var turn: Number = spinTo - spin;  // the shorter way round
		while (turn > 180)
			turn -= 360;
		while (turn < -180)
			turn += 360;
		spin += turn * Math.min(1, dt / 250);
		if (Math.abs(spin - spinNames) > 0.5) {
			spinNames = spin;
			for (var n: String in tiles)
				NamesUp(tiles[n]);
		}
	}

	function Apply(): Void
	{
		var a: Number = spin * Math.PI / 180, c: Number = Math.cos(a), s: Number = Math.sin(a);
		var zx: Number = (cx - ox) * base * zoom, zy: Number = -(cy - oy) * base * zoom;
		world._xscale = world._yscale = zoom * 100;
		world._rotation = spin;
		world._x = -(zx * c - zy * s);
		world._y = -(zx * s + zy * c);
	}

	// what shows at this zoom: far out, plain lines; closer, the writing along them; names kept readable
	function Lod(t: MovieClip): Void
	{
		t.fill._visible = zoom * scriptSize >= 3.5;  // too small to read: left out
		t.marks._visible = zoom >= 0.45;
		var size: Number = Math.max(11, Math.min(19, InkTile.NAME_SIZE * zoom));
		var s: Number = size / (InkTile.NAME_SIZE * zoom) * 100;
		for (var k: String in t.names) {
			var c: MovieClip = t.names[k];
			if (typeof(c) == "movieclip")
				c._xscale = c._yscale = s;
		}
	}

	// the cursor: a drag of (dx, dy) view pixels; the wheel at (mx, my)
	function Pan(dx: Number, dy: Number): Void
	{
		var a: Number = spin * Math.PI / 180, c: Number = Math.cos(a), s: Number = Math.sin(a);
		var ux: Number = dx * c + dy * s, uy: Number = -dx * s + dy * c;  // the drag, in the map's own turn
		cx -= ux / (base * zoom);
		cy += uy / (base * zoom);
		follow = false;
	}

	function ZoomAt(steps: Number, mx: Number, my: Number): Void
	{
		if (follow) {
			mx = 0;
			my = 0;
		}
		var a: Number = spin * Math.PI / 180, c: Number = Math.cos(a), s: Number = Math.sin(a);
		var ux: Number = mx * c + my * s, uy: Number = -mx * s + my * c;
		mx = ux;
		my = uy;
		var wx: Number = cx + mx / (base * zoom), wy: Number = cy - my / (base * zoom);
		zoom = Math.max(InkView.MIN_ZOOM, Math.min(InkView.MAX_ZOOM, zoom * Math.pow(1.25, steps)));
		cx = wx - mx / (base * zoom);
		cy = wy + my / (base * zoom);
	}
}
