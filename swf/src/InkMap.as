// Ink Map: loaded into the HUD (_root.inkMap). The plugin calls Open(data), Tile(d), Drop(id),
// Space(d), Walkers(list, title), Close(), and from the cursor Pan, Zoom, Follow; it reads viewX, viewY,
// viewR and viewEpoch (what the map shows) to know which tiles to send.
// Open: a folded parchment comes up, the phrase writes itself on it, the seal breaks, the folds open,
// rings of script swirl out and the ink spreads from the middle; the pen draws the places in, then
// everyone walking about. Close: the closing phrase, the ink sinks back, the folds close, it goes.
// Designed on a 1920 x 1080 stage, fitted to the screen.
class InkMap
{
	static var SHEET_W: Number = 1800;
	static var SHEET_H: Number = 1010;

	var holder: MovieClip;
	var ui: MovieClip;
	var shade: MovieClip;
	var sheet: MovieClip;
	var flapL: MovieClip;
	var flapR: MovieClip;
	var middle: MovieClip;
	var ink: MovieClip;      // the map, in ink
	var spread: MovieClip;   // its mask: the ink spreading
	var port: MovieClip;     // the window onto the world
	var rings: MovieClip;    // the script swirling out as it opens
	var view: InkView;
	var steps: InkSteps;
	var titleTF: TextField;
	var titleText: String = "";
	var titleN: Number = 0;
	var phrase: TextField;
	var closing: TextField;
	var seal: MovieClip;

	var data: Object;
	var state: String = "hidden";  // hidden, opening, open, closing
	var t0: Number = 0;
	var last: Number = 0;
	var from: Object;              // the values the closing starts from
	var inkR: Number = 0;
	var hud: MovieClip;
	var hudWas: Boolean = true;
	var spreadAngles: Array;
	var masked: Boolean = false;   // the ink is seen through the spreading mask
	var note: Boolean = false;     // drawn on the note's own page (the book menu): no sheet, no folds
	var spun: Boolean = false;
	var written: InkPhrase;        // the blank note: the phrase as it is written
	var cover: InkCover;           // the blank note's cover: the blot, the title, the writing, the steps
	var settled: Boolean = true;   // the note has finished opening (the plugin says so): the cover may come
	var settleBy: Number = 0;      // or by then, whatever
	var pendingAuto: String = "";  // the known phrase, written once it has settled
	var asked: Boolean = false;    // the map waited for the phrase
	var vw: Number = 1920;         // the stage it is designed on: 1920 x 1080, or the note's shape, 1080 high

	static function main(mc: MovieClip): Void
	{
		var m: InkMap = new InkMap(mc);
	}

	function InkMap(mc: MovieClip)
	{
		holder = mc;
		var self: InkMap = this;
		mc.Open = function(d: Object): Void { self.Open(d); };
		mc.Walkers = function(list: Array, title: String): Void { self.Walkers(list, title); };
		mc.Tile = function(d: Object): Void { if (self.view != undefined) self.view.Tile(d); };
		mc.Drop = function(id: String): Void { if (self.view != undefined) self.view.Drop(id); };
		mc.Seen = function(id: String, s0: Number, s1: Number): Void { if (self.view != undefined) self.view.Seen(id, s0, s1); };
		mc.Typed = function(text: String): Void { self.Typed(text); };
		mc.Places = function(list: Array): Void { InkPins.Update(self.view, list); };
		mc.Wrong = function(): Void { self.Wrong(); };
		mc.Unseal = function(): Void { self.Unseal(); };
		mc.Settled = function(): Void { self.Settled(); };
		mc.Space = function(d: Object): Void { self.Space(d); };
		mc.Pan = function(dx: Number, dy: Number): Void { self.Pan(dx, dy); };
		mc.Zoom = function(steps: Number, x: Number, y: Number): Void { self.Zoom(steps, x, y); };
		mc.Follow = function(): Void { if (self.view != undefined) self.view.follow = true; };
		mc.Close = function(): Void { self.Close(); };
		mc.onEnterFrame = function(): Void { self.Frame(); };
		hud = mc._parent.HUDMovieBaseInstance;
		spreadAngles = [];
		InkDraw.Seed(5);
		for (var i: Number = 0; i < 48; i++)
			spreadAngles.push(InkDraw.Between(0.82, 1.18));
	}

	// --- building the sheet ----------------------------------------------------------------------------
	function Build(): Void
	{
		if (ui != undefined)
			ui.removeMovieClip();
		ui = holder.createEmptyMovieClip("ui", 1);
		cover = undefined;
		note = Number(data.note) == 1;
		Fit();
		if (note) {  // the note's shape: the map fills it
			InkPlace.MAP_W = vw - 70;
			InkPlace.MAP_H = 1080 - 150;
		} else {
			InkPlace.MAP_W = 1680;
			InkPlace.MAP_H = 840;
		}
		shade = ui.createEmptyMovieClip("shade", 1);
		shade._alpha = 0;
		if (!note)  // on the note nothing dims the world: not even drawn, so it can never flash up
			InkDraw.Box(shade, -2000, -2000, 5920, 5080, 0x000000, 100);
		sheet = ui.createEmptyMovieClip("sheet", 2);
		sheet._x = vw / 2;
		sheet._y = 540;
		var w: Number = InkMap.SHEET_W / 3, h: Number = InkMap.SHEET_H;
		var title: String = String(data.title);
		var s: Number = InkDraw.Hash(title);

		middle = sheet.createEmptyMovieClip("middle", 1);
		InkDraw.Paper(middle, -w / 2, -h / 2, w, h, s + 1);
		flapL = Flap("flapL", 2, -w / 2, -1, s + 2, false);
		flapR = Flap("flapR", 3, w / 2, 1, s + 3, true);
		if (note)  // the note is the paper; nothing dims the world behind it
			middle._visible = flapL._visible = flapR._visible = shade._visible = false;

		// the ink: the window onto the world (its tiles, then everyone walking), the frame and title over
		// it; all shown through the spreading mask
		ink = sheet.createEmptyMovieClip("ink", 10);
		port = ink.createEmptyMovieClip("port", 2);
		port._y = 30;
		var clip: MovieClip = ink.createEmptyMovieClip("clip", 3);
		InkDraw.Box(clip, -InkPlace.MAP_W / 2, -InkPlace.MAP_H / 2 + 30, InkPlace.MAP_W, InkPlace.MAP_H, 0, 100);
		port.setMask(clip);
		var frame: MovieClip = ink.createEmptyMovieClip("frame", 4);
		InkPlace.Frame(frame, title, String(data.sub));
		titleTF = TextField(frame["title"]);
		titleText = title;
		titleN = title.length;
		var base: Number = (InkPlace.MAP_H / 2) / Math.max(500, Number(data.radius));
		view = new InkView(port, 1, InkPlace.MAP_W, InkPlace.MAP_H, base, String(data.script), String(data.names));
		view.Reset(Number(data.x), Number(data.y));
		view.Player(Number(data.x), Number(data.y));
		if (Number(data.zoom) > 0)
			view.zoom = Number(data.zoom);
		view.zoom0 = view.zoom;
		view.scriptSize = 32 * base * 0.8;  // a little less than a ring: the writing stays inside its wall
		if (data.hand != undefined)
			view.handFont = String(data.hand);
		view.pen.fast = 4;
		steps = new InkSteps(port, 2, view, data.banners != undefined ? String(data.banners) : "$HandwrittenFont");
		Rings();
		Publish();
		closing = InkDraw.Text(ink, "closing", 20, "", "$HandwrittenFont", 24, InkDraw.INK, "center");
		closing._y = h / 2 - 52;
		spread = sheet.createEmptyMovieClip("spread", 11);
		spread._visible = false;  // only ever a mask
		masked = false;  // the drawing comes in a patch at a time (Reveal), as it goes when closing
		inkR = 0;
		DrawSpread();
		sheet._alpha = 0;
	}

	// a fold: its paper (inside) and its cover (outside, seen while folded). a_dir: -1 opens to the left
	function Flap(name: String, d: Number, fold: Number, dir: Number, s: Number, cover: Boolean): MovieClip
	{
		var w: Number = InkMap.SHEET_W / 3, h: Number = InkMap.SHEET_H;
		var f: MovieClip = sheet.createEmptyMovieClip(name, d);
		f._x = fold;
		var inside: MovieClip = f.createEmptyMovieClip("inside", 1);
		InkDraw.Paper(inside, dir < 0 ? -w : 0, -h / 2, w, h, s);
		var outside: MovieClip = f.createEmptyMovieClip("outside", 2);
		outside._xscale = -100;  // seen through the fold's own mirror: reads the right way
		InkDraw.Paper(outside, dir < 0 ? 0 : -w, -h / 2, w, h, s + 50);
		var shadow: MovieClip = f.createEmptyMovieClip("shadow", 3);
		InkDraw.Box(shadow, dir < 0 ? -w : 0, -h / 2, w, h, 0x3A2410, 100);
		shadow._alpha = 0;
		if (cover)
			Cover(outside, dir < 0 ? w / 2 : -w / 2);
		f._xscale = -100;  // folded
		f.inside._visible = false;
		return f;
	}

	// the outside of the folded map: the place's name, a rule, the seal, room for the phrase
	function Cover(mc: MovieClip, cx: Number): Void
	{
		var t: TextField = InkDraw.Text(mc, "title", 1, String(data.title), "$HandwrittenFont", 40, InkDraw.INK, "center");
		t._x = cx - t._width / 2;
		t._y = -300;
		mc.lineStyle(1, InkDraw.INK, 60);
		InkDraw.Seed(3);
		InkDraw.Line(mc, cx - 150, -235, cx + 150, -235);
		InkDraw.Line(mc, cx - 110, -228, cx + 110, -228);
		phrase = InkDraw.Text(mc, "phrase", 2, "", "$HandwrittenFont", 26, InkDraw.INK, "center");
		phrase.autoSize = false;
		phrase.multiline = true;
		phrase.wordWrap = true;
		phrase._width = 420;
		phrase._height = 160;
		phrase._x = cx - 210;
		phrase._y = 170;
		seal = mc.createEmptyMovieClip("seal", 3);
		seal._x = cx;
		seal._y = -20;
		var halves: Array = ["l", "r"];
		for (var i: Number = 0; i < 2; i++) {
			var half: MovieClip = seal.createEmptyMovieClip(halves[i], i + 1);
			var side: Number = i == 0 ? -1 : 1;
			half.lineStyle();
			half.beginGradientFill("radial", [0xB0281C, 0x7A140C], [100, 100], [0, 255], { matrixType: "box", x: -60, y: -60, w: 120, h: 120, r: 0 });
			half.moveTo(0, -58);
			for (var a: Number = 0; a <= 16; a++) {
				var ang: Number = -Math.PI / 2 + side * a / 16 * Math.PI;
				var rr: Number = 58 + (a % 3 == 0 ? 4 : 0);
				half.lineTo(Math.cos(ang) * rr * side * side, Math.sin(ang) * rr);
			}
			// the crack: a jagged line down the middle
			var jag: Array = [0, 4, -3, 5, -2, 3, 0];
			for (var j: Number = jag.length - 1; j >= 0; j--)
				half.lineTo(jag[j], -58 + j / (jag.length - 1) * 116);
			half.endFill();
			// the pressed mark: a ring and two small footprints
			half.lineStyle(3, 0x5E0E08, 70);
			InkDraw.Ellipse(half, 0, 0, 36, 36);
		}
		var mark: MovieClip = seal.createEmptyMovieClip("mark", 3);
		mark.lineStyle();
		mark.beginFill(0x5E0E08, 80);
		InkDraw.Ellipse(mark, -9, -6, 6, 10);
		InkDraw.Ellipse(mark, 9, 8, 6, 10);
		mark.endFill();
	}

	function Fit(): Void
	{
		var vr: Object = Stage["visibleRect"];
		var x: Number = 0, y: Number = 0, w: Number = Stage.width, h: Number = Stage.height;
		if (vr != undefined && vr.width > 0) {
			x = vr.x;
			y = vr.y;
			w = vr.width;
			h = vr.height;
		}
		var turn: Number = note ? Number(data.turn) : 0;
		if (isNaN(turn))
			turn = 0;
		var side: Boolean = Math.abs(Math.abs(turn) - 90) < 45;  // on its side: the page's width is the map's height
		var pw: Number = side ? h : w, ph: Number = side ? w : h;
		if (note) {
			vw = Math.max(600, 1080 * pw / Math.max(1, ph));
			holder.noteRect = x + "," + y + "," + w + "," + h;  // for the log
		} else {
			vw = 1920;
		}
		var k: Number = Math.min(pw / vw, ph / 1080);
		ui._xscale = ui._yscale = k * 100;
		// the note is turned on its side; the drawing turned with it, so it reads upright as it is held
		ui._rotation = turn;
		var a: Number = turn * Math.PI / 180;
		var mx: Number = vw * k / 2, my: Number = 540 * k;  // the middle of the drawing, before it is turned
		ui._x = x + w / 2 - (mx * Math.cos(a) - my * Math.sin(a));
		ui._y = y + h / 2 - (mx * Math.sin(a) + my * Math.cos(a));
	}

	function DrawSpread(): Void
	{
		spread.clear();
		if (inkR <= 0)
			return;
		spread.beginFill(0, 100);
		var n: Number = spreadAngles.length;
		for (var i: Number = 0; i <= n; i++) {
			var a: Number = i / n * Math.PI * 2;
			var r: Number = inkR * spreadAngles[i % n];
			if (i == 0)
				spread.moveTo(Math.cos(a) * r, Math.sin(a) * r);
			else
				spread.lineTo(Math.cos(a) * r, Math.sin(a) * r);
		}
		spread.endFill();
	}

	// rings of script, swirling out from the middle while the ink spreads
	function Rings(): Void
	{
		rings = ink.createEmptyMovieClip("rings", 5);
		rings._visible = false;  // the circles of script at the opening: left out
		rings._y = 30;
		InkDraw.Seed(17);
		var radii: Array = [120, 205, 295];
		for (var r: Number = 0; r < radii.length; r++) {
			var ring: MovieClip = rings.createEmptyMovieClip("r" + r, r + 1);
			var n: Number = Math.floor(radii[r] * 2 * Math.PI / 21);
			for (var i: Number = 0; i < n; i++) {
				var a: Number = i / n * Math.PI * 2;
				var letter: String = InkTile.LETTERS.charAt(Math.floor(InkDraw.R() * InkTile.LETTERS.length));
				var tf: TextField = InkDraw.Text(ring, "c" + i, i + 1, letter, String(data.script), 15, InkDraw.INK, "left");
				tf._rotation = a * 180 / Math.PI + 90;
				tf._x = Math.cos(a) * radii[r];
				tf._y = Math.sin(a) * radii[r];
			}
		}
		rings._alpha = 0;
	}

	// what the map shows, for the plugin
	function Publish(): Void
	{
		holder.viewX = view.cx;
		holder.viewY = view.cy;
		holder.viewR = view.Radius();
		holder.viewEpoch = view.epoch;
	}

	// a stage point from fractions of the screen, in the view's own pixels
	function Local(fx: Number, fy: Number): Object
	{
		var vr: Object = Stage["visibleRect"];
		var x: Number = 0, y: Number = 0, w: Number = Stage.width, h: Number = Stage.height;
		if (vr != undefined && vr.width > 0) {
			x = vr.x;
			y = vr.y;
			w = vr.width;
			h = vr.height;
		}
		var p: Object = { x: x + fx * w, y: y + fy * h };
		view.mc.globalToLocal(p);
		return p;
	}

	function Pan(dx: Number, dy: Number): Void
	{
		if (view == undefined || state == "closing")
			return;
		if (note) {  // on the note, held turned in 3D: the drag as seen, about the note's width a screen
			view.Pan(dx * InkPlace.MAP_W * 2, dy * InkPlace.MAP_W * 2);
			return;
		}
		var a: Object = Local(0, 0), b: Object = Local(dx, dy);
		view.Pan(b.x - a.x, b.y - a.y);
	}

	function Zoom(n: Number, fx: Number, fy: Number): Void
	{
		if (view == undefined || state == "closing")
			return;
		if (note) {  // at the middle
			view.ZoomAt(n, 0, 0);
			return;
		}
		var p: Object = Local(fx, fy);
		view.ZoomAt(n, p.x, p.y);
	}

	function Walkers(list: Array, title: String): Void
	{
		if (steps == undefined)
			return;
		steps.Walkers(list);
		if (Number(data.spin) == 1) {  // the map turns: the player's facing up
			for (var i: Number = 0; i < list.length; i++) {
				if (Number(list[i].k) == InkSteps.PLAYER && !isNaN(Number(list[i].h))) {
					view.spinTo = -Number(list[i].h) * 180 / Math.PI;
					if (!spun) {  // the first time: turned at once, not swung round
						spun = true;
						view.spin = view.spinTo;
					}
				}
			}
		}
		if (title != undefined && title != "" && title != titleText && state == "open") {
			titleText = title;
			titleN = 0;
			titleTF.text = "";
		}
	}

	// through a door: the drawing starts over there
	function Space(d: Object): Void
	{
		if (view == undefined)
			return;
		if (Number(d.zoom) > 0)
			view.zoom = Number(d.zoom);
		view.zoom0 = view.zoom;
		view.Reset(Number(d.x), Number(d.y));
		view.Player(Number(d.x), Number(d.y));
		view.follow = true;
		steps.Clear();
		Publish();
	}

	// --- the plugin's calls ---------------------------------------------------------------------------
	function Open(d: Object): Void
	{
		data = d;
		holder.done = false;
		spun = false;
		Build();
		if (Number(d.hideHud) == 1 && hud != undefined) {
			hudWas = hud._visible;
			hud._visible = false;
		}
		state = "opening";
		t0 = getTimer();
		last = t0;
		asked = Number(d.ask) == 1;
		var auto: String = d.auto != undefined ? String(d.auto) : "";
		asked = Number(d.ask) == 1 || auto != "";
		if (asked) {  // blank until the phrase is written: the map draws itself unseen meanwhile
			state = "ask";
			ink._visible = false;
			// the cover: a blot of ink in the middle; the phrase is written on it, under the title
			cover = new InkCover(ui, 59, vw);
			settled = !note;  // on the note: wait until it has turned and grown
			settleBy = getTimer() + 3000;
			cover.go = settled;
			var ck: Number = cover.k;
			written = new InkPhrase(ui, 60, vw / 2, 540 + 64 * ck, 520 * ck, String(d.hand), 40 * ck, 0xF5E7D1);
			// known already: the note writes it itself, once the cover has come (Frame)
			pendingAuto = auto;
		}
	}

	// the note has finished opening: the cover's ink comes, and a known phrase writes itself
	function Settled(): Void
	{
		if (settled)
			return;
		settled = true;
		if (cover != undefined)
			cover.go = true;
	}

	// the phrase as written so far (the plugin keeps it)
	function Typed(text: String): Void
	{
		if (written != undefined && state == "ask")
			written.Set(text);
	}

	// not the phrase: the words sink into the paper
	function Wrong(): Void
	{
		if (written != undefined)
			written.Wrong();
	}

	// the phrase written: it sinks into the paper, then the map comes
	function Unseal(): Void
	{
		if (state != "ask")
			return;
		written.Sink();
		if (cover != undefined)
			cover.Sink();
		state = "sealing";
	}

	function Close(): Void
	{
		if (state == "hidden" || state == "closing")
			return;
		from = { shade: shade._alpha, ink: inkR, left: flapL._xscale, right: flapR._xscale, alpha: sheet._alpha, wrote: state == "open" };
		steps.live = false;
		if (note && state == "ask" && written != undefined && written.autoText == "") {
			holder.done = true;  // closed before the phrase was written: it goes as a plain note does, cover and all
			return;
		}
		if (cover != undefined)
			cover.Sink();  // closed while the phrase wrote itself: the cover soaks away
		state = "closing";
		t0 = getTimer();
	}

	// --- the sequence ---------------------------------------------------------------------------------
	static function Ease(t: Number): Number
	{
		t = Math.max(0, Math.min(1, t));
		return t < 0.5 ? 2 * t * t : 1 - Math.pow(-2 * t + 2, 2) / 2;
	}

	static function Part(t: Number, a: Number, b: Number): Number
	{
		return Math.max(0, Math.min(1, (t - a) / (b - a)));
	}

	function SetFlap(f: MovieClip, v: Number): Void
	{
		// v: -100 folded ... 100 open; the inside shows once past the edge
		f._xscale = Math.abs(v) < 1 ? (v < 0 ? -1 : 1) : v;
		f.inside._visible = v > 0;
		f.outside._visible = v <= 0;
		f.shadow._alpha = 45 * (1 - Math.abs(v) / 100);
	}

	function Frame(): Void
	{
		var now: Number = getTimer();
		var dt: Number = now - last;
		last = now;
		if (state == "hidden")
			return;
		var t: Number = (now - t0) / 1000;
		if (!settled && now >= settleBy)
			Settled();  // never heard: go anyway
		if (cover != undefined) {
			if (cover.sinking && (written == undefined || written.gone))
				cover.Recede();  // the phrase has sunk: the ink draws back
			cover.Frame(dt);
			if (cover.done) {
				cover.mc.removeMovieClip();
				cover = undefined;
			}
		}
		// in turn: the blot comes, then its title and writing; only then does a known phrase write itself
		if (pendingAuto != "" && written != undefined && settled && (cover == undefined || cover.Complete())) {
			written.Auto(pendingAuto);
			pendingAuto = "";
		}
		if (written != undefined) {
			written.Frame(dt);
			if (state == "ask" && written.autoText != "" && written.sinking) {
				state = "sealing";  // the known phrase written by itself: sinking
				if (cover != undefined)
					cover.Sink();
			}
			if (state == "sealing" && written.gone) {  // sunk into the paper: now the ink draws back
				written.mc.removeMovieClip();
				written = undefined;
			}
		}
		if (state == "sealing" && written == undefined && cover == undefined) {  // the ink gone too: the map comes
			ink._visible = true;
			state = "opening";
			t0 = now;
			t = 0;
		}
		if (state == "opening")
			Opening(t);
		else if (state == "closing")
			Closing(t);
		if (state == "hidden")
			return;
		view.Frame(dt);
		ink["frame"]["compass"]._rotation = view.spin;  // north, wherever the map has turned
		steps.Frame(dt);
		Publish();
		if (titleN < titleText.length) {  // a new place's name writes itself in
			titleN += dt * 0.02;
			titleTF.text = titleText.substr(0, Math.floor(titleN));
		}
	}

	// a: 0 - 1 through the drawing's erasing (each tile at its own moment, its writing first, then its
	// lines, its names); b: 0 - 1 through the footsteps fading
	function Erase(a: Number, b: Number): Void
	{
		if (masked) {  // closed while still opening
			ink.setMask(null);
			masked = false;
			spread.clear();
		}
		var tiles: Object = view.tiles;
		for (var k: String in tiles) {
			var tile: MovieClip = tiles[k];
			if (tile.gone == undefined)
				tile.gone = Math.random() * 0.55;
			var p: Number = (a - tile.gone) / 0.45;
			tile.fill._alpha = 100 * (1 - InkMap.Part(p, 0, 0.5));
			tile.lines._alpha = tile.marks._alpha = 100 * (1 - InkMap.Part(p, 0.25, 0.85));
			tile.names._alpha = 100 * (1 - InkMap.Part(p, 0.5, 1));
		}
		ink.frame._alpha = 100 * (1 - InkMap.Part(a, 0.6, 1));
		if (written != undefined)  // closed before the phrase was done
			written.mc._alpha = 100 * (1 - a);
		if (a >= 0.3)
			steps.Roll();
		steps.prints._alpha = 100 * (1 - b);
	}

	// opening, the other way from Erase: each tile at its own moment, its names, then its lines, then
	// its writing; the frame first
	function Reveal(a: Number): Void
	{
		var tiles: Object = view.tiles;
		for (var k: String in tiles) {
			var tile: MovieClip = tiles[k];
			if (tile.come == undefined)
				tile.come = Math.random() * 0.55;
			var p: Number = (a - tile.come) / 0.45;
			tile.names._alpha = 100 * InkMap.Part(p, 0, 0.5);
			tile.lines._alpha = tile.marks._alpha = 100 * InkMap.Part(p, 0.15, 0.75);
			tile.fill._alpha = 100 * InkMap.Part(p, 0.5, 1);
		}
		ink.frame._alpha = 100 * InkMap.Part(a, 0, 0.4);
	}

	function Opening(t: Number): Void
	{
		var text: String = note ? "" : String(data.phrase);
		var write0: Number = note ? 0 : 0.7, write1: Number = write0 + text.length * 0.055;
		var crack: Number = note ? 0 : write1 + 0.45, flapR0: Number = note ? 0 : crack + 0.5, flapL0: Number = note ? 0 : flapR0 + 0.5;
		var ink0: Number = note ? (asked ? 0.2 : 0.5) : flapL0 + 0.75, ink1: Number = ink0 + 2.0;

		var a: Number = InkMap.Ease(InkMap.Part(t, 0, 0.6));
		sheet._alpha = a * 100;
		sheet._xscale = sheet._yscale = 88 + 12 * a;
		shade._alpha = 35 * a;
		phrase.text = text.substr(0, Math.floor(InkMap.Part(t, write0, write1) * text.length));
		// the seal breaks: the halves part and fall away
		var c: Number = InkMap.Ease(InkMap.Part(t, crack, crack + 0.55));
		seal.l._x = -26 * c;
		seal.r._x = 26 * c;
		seal.l._rotation = -14 * c;
		seal.r._rotation = 14 * c;
		seal.l._y = seal.r._y = 40 * c * c;
		seal.mark._alpha = 100 * (1 - c);
		seal._alpha = 100 * (1 - InkMap.Part(t, crack + 0.25, crack + 0.6));
		SetFlap(flapR, -100 + 200 * InkMap.Ease(InkMap.Part(t, flapR0, flapR0 + 0.7)));
		SetFlap(flapL, -100 + 200 * InkMap.Ease(InkMap.Part(t, flapL0, flapL0 + 0.7)));
		Reveal(InkMap.Part(t, ink0, ink1));
		var ringT: Number = InkMap.Part(t, ink0 - 0.3, ink1 + 0.5);
		rings._alpha = 85 * Math.sin(Math.PI * ringT);
		rings._xscale = rings._yscale = 60 + 90 * ringT;
		for (var r: Number = 0; r < 3; r++)
			rings["r" + r]._rotation = (r % 2 == 0 ? 1 : -1) * t * (30 + r * 12);
		if (t >= ink0 + 0.4)
			steps.live = true;
		if (t >= ink1 + 0.5) {
			Reveal(1);
			rings.removeMovieClip();
			view.pen.fast = 1;
			state = "open";
		}
	}

	function Closing(t: Number): Void
	{
		var text: String = from.wrote ? String(data.closePhrase) : "";
		var write1: Number = text.length * 0.045;
		// everything drawn sinks back into the paper, a patch at a time; the ribbons roll up; the
		// footsteps go last
		var ink0: Number = write1 + (text.length > 0 ? 0.4 : 0), ink1: Number = ink0 + (from.wrote ? 2.2 : 0.6);
		var step1: Number = ink1 + (from.wrote ? 0.8 : 0.2);
		var foldL0: Number = step1, foldR0: Number = foldL0 + 0.45, out0: Number = note ? step1 : foldR0 + 0.65, out1: Number = out0 + (note ? 0.2 : 0.5);
		closing.text = text.substr(0, Math.floor(InkMap.Part(t, 0, write1) * text.length));
		if (t >= ink0)
			Erase(InkMap.Part(t, ink0, ink1), InkMap.Part(t, ink1, step1));
		if (t >= step1 && !from.cleared) {
			steps.Clear();
			from.cleared = true;
		}
		SetFlap(flapL, from.left + (-100 - from.left) * InkMap.Ease(InkMap.Part(t, foldL0, foldL0 + 0.55)));
		SetFlap(flapR, from.right + (-100 - from.right) * InkMap.Ease(InkMap.Part(t, foldR0, foldR0 + 0.55)));
		var o: Number = InkMap.Ease(InkMap.Part(t, out0, out1));
		sheet._alpha = from.alpha * (1 - o);
		sheet._xscale = sheet._yscale = 100 - 10 * o;
		shade._alpha = from.shade * (1 - o);
		if (t >= out1) {
			ui.removeMovieClip();
			ui = undefined;
			view = undefined;
			steps = undefined;
			state = "hidden";
			if (hud != undefined && Number(data.hideHud) == 1)
				hud._visible = hudWas;
			holder.done = true;  // on the note: its menu may close now
		}
	}
}
