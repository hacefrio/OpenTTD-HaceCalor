"use strict";
/* The page of the backoffice. Each section is an entry of SECTIONS: {show(main), update()}; add more there. */

let language = localStorage.getItem("language") || (navigator.language.startsWith("es") ? "es" : "en");
let status = {}, report = {}, section = null, timer = 0;

function t(key, ...values) {
	const text = (TEXTS[key] || [key, key])[language === "es" ? 0 : 1];
	return typeof text === "string" ? text.replace(/\{(\d)\}/g, (m, i) => values[i]) : text;
}
const errorText = e => TEXTS["e_" + e] ? t("e_" + e) : t("e_other", e);
const locale = () => language === "es" ? "es-CL" : "en-GB";
const number = v => Math.round(v).toLocaleString(locale());
const cash = v => (v < 0 ? "−" : "") + "£" + number(Math.abs(v));
function short(v) {
	const a = Math.abs(v), sign = v < 0 ? "−" : "";
	const cut = (n, unit) => sign + (a / n).toLocaleString(locale(), {maximumFractionDigits: a / n < 10 ? 1 : 0}) + unit;
	return a >= 1e12 ? cut(1e12, " B") : a >= 1e6 ? cut(1e6, " M") : a >= 1e4 ? cut(1e3, " k") : sign + number(a);
}
const fleet = c => c.trains + c.road + c.ships + c.aircraft;

/** Make an element. Texts are always set as text, never as HTML: names come from the players. */
function el(tag, properties, ...children) {
	const e = document.createElement(tag);
	for (const [k, v] of Object.entries(properties || {})) {
		if (k.startsWith("aria-") || k === "for") e.setAttribute(k, v); else e[k] = v;
	}
	e.append(...children.flat().filter(c => c !== null && c !== undefined));
	return e;
}
const card = (title, ...children) => el("section", {className: "card"}, title ? el("h2", {}, title) : null, ...children);
const quiet = text => el("p", {className: "quiet"}, text);
const dot = rgb => { const d = el("span", {className: "dot"}); d.style.background = "#" + rgb; return d; };

/** A table; columns are [title, number?], cells texts or elements. */
function table(columns, rows) {
	return el("div", {className: "scroll"}, el("table", {},
		el("thead", {}, el("tr", {}, columns.map(([c, n]) => el("th", {className: n ? "num" : ""}, c)))),
		el("tbody", {}, rows.map(r => el("tr", {}, r.map((c, i) => el("td", {className: columns[i][1] ? "num" : ""}, c)))))));
}
const amount = v => el("span", {className: v < 0 ? "neg" : ""}, cash(v));

function toast(text) {
	document.querySelector(".toast")?.remove();
	const e = el("div", {className: "toast", role: "status"}, text);
	document.body.append(e);
	setTimeout(() => e.remove(), 4000);
}

async function get(path) {
	const r = await fetch(path);
	if (r.status === 401) { showLogin(); throw new Error("login"); }
	if (!r.ok) throw new Error(r.status);
	return r.json();
}
async function post(path, data) {
	const r = await fetch(path, {method: "POST", headers: {"Content-Type": "application/json", "X-Backoffice": "1"}, body: JSON.stringify(data || {})});
	const answer = await r.json();
	if (r.status === 401) { showLogin(); throw new Error("login"); }
	return answer;
}
/** Give an order to the game and tell how it went. */
async function order(data, message) {
	let answer;
	try { answer = await post("/api/order", data); } catch (e) { answer = {ok: false, error: "offline"}; }
	toast(answer.ok ? message || t("done") : errorText(answer.error));
	refresh();
	return answer.ok;
}
function ask(text, action) {
	return new Promise(resolve => {
		const d = el("dialog", {}, el("p", {}, text), el("div", {className: "row"},
			el("button", {onclick: () => d.close()}, t("cancel")), el("button", {className: "main", onclick: () => d.close("yes")}, action)));
		d.addEventListener("close", () => { d.remove(); resolve(d.returnValue === "yes"); });
		document.body.append(d);
		d.showModal();
	});
}

function stateText() {
	if (!status.online) return t("offline");
	return status.paused_by_admin ? t("paused") : status.paused ? t("waiting") : t("running");
}

/* ---- Summary ---- */
const summary = {
	show(main) {
		this.box = el("div");
		main.append(this.box);
		this.update();
	},
	update() {
		const r = report.game === status.game ? report : {};
		const tile = (label, value) => el("div", {className: "card"}, el("div", {className: "tile-label"}, label), el("div", {className: "tile-value"}, value));
		const clients = status.clients || [], companies = [...r.companies || []].sort((a, b) => b.value - a.value);
		const old = this.box.querySelector(".scroll")?.scrollLeft || 0;
		this.box.replaceChildren(...[
			el("div", {className: "tiles"},
				tile(t("state"), stateText()), tile(t("date"), status.date || "–"),
				tile(t("players"), `${clients.length} / ${status.max_clients || "–"}`), tile(t("companies"), String(companies.length)),
				tile(t("population"), r.population === undefined ? "–" : number(r.population)), tile(t("towns"), r.town_count === undefined ? "–" : number(r.town_count)),
				tile(t("load"), status.online && status.load !== undefined ? number(status.load * 100) + " %" : "–"), tile(t("disk"), status.disk_free ? number(status.disk_free / 1e9) + " GB" : "–")),
			status.online && status.load > .95 ? el("div", {className: "note"}, t("load_note")) : null,
			card(t("companies"), companies.length ? table([[t("company")], [t("founded"), 1], [t("value"), 1], [t("money"), 1], [t("loan"), 1], [t("profit"), 1], [t("vehicles"), 1], [t("stations"), 1]],
				companies.map(c => [el("span", {}, dot(c.rgb), c.name), String(c.founded), amount(c.value), amount(c.money), amount(c.loan), amount(c.income - c.expenses), number(fleet(c)), number(c.stations)])) : quiet(t("no_companies"))),
			el("div", {className: "two"},
				card(t("players"), clients.length ? table([[t("player")], [t("company")]], clients.map(c => [c.name, c.company || t("spectator")])) : quiet(t("nobody"))),
				card(t("milestones"), (r.milestones || []).length ? table([[t("date")], [t("what")]], r.milestones.slice(-10).reverse().map(m => [m.date, m.text])) : quiet(t("no_milestones")))),
			el("p", {className: "quiet"}, el("br"), [status.name, status.map && `${t("map")} ${status.map.width} × ${status.map.height}`, status.version].filter(Boolean).join(" · "))].filter(Boolean));
		const scroll = this.box.querySelector(".scroll");
		if (scroll) scroll.scrollLeft = old;
	},
};

/* ---- Statistics ---- */
const CHARTS = [
	["value", c => c.value, cash], ["money", c => c.money - c.loan, cash], ["profit", c => c.income - c.expenses, cash],
	["vehicles", fleet, number], ["trains", c => c.trains, number], ["road", c => c.road, number],
];
const stats = {
	hidden: new Set(), known: new Set(), tables: new Set(), years: 0, history: [], month: null,
	async show(main) {
		this.body = el("div");
		const range = el("select", {onchange: e => { this.years = +e.target.value; this.draw(); }}, [0, 100, 25, 5].map(y => el("option", {value: y, selected: y === this.years}, y ? t("years", y) : t("all"))));
		this.legend = el("div", {className: "legend"});
		main.append(el("div", {className: "row"}, el("label", {}, t("range"), " ", range), this.legend), this.body);
		this.month = null;
		await this.update();
	},
	async update() {
		if (!report.game || this.month === report.month + report.game) return;
		this.month = report.month + report.game;
		this.history = await get("/api/history?game=" + encodeURIComponent(report.game));
		if (section === this) this.draw();
	},
	draw() {
		let rows = this.history;
		if (this.years && rows.length) {
			const from = +rows[rows.length - 1].month.split("-")[0] - this.years;
			rows = rows.filter(r => +r.month.split("-")[0] >= from);
		}
		/* At most as many points as can be seen. */
		const step = Math.ceil(rows.length / 700);
		if (step > 1) rows = rows.filter((r, i) => (rows.length - 1 - i) % step === 0);

		/* A company is known by its number and the year it was founded, as numbers are used again. */
		const companies = new Map();
		rows.forEach((r, i) => r.companies.forEach(c => {
			const key = c.id + "/" + c.founded;
			if (!companies.has(key)) companies.set(key, {key, at: Array(rows.length).fill(null)});
			const k = companies.get(key);
			Object.assign(k, {name: c.name, rgb: c.rgb, value: c.value});
			k.at[i] = c;
		}));
		/* The eight most valuable are shown; the others can be turned on. */
		const list = [...companies.values()].sort((a, b) => b.value - a.value);
		list.forEach((c, i) => { if (!this.known.has(c.key)) { this.known.add(c.key); if (i >= 8) this.hidden.add(c.key); } });
		this.legend.replaceChildren(...list.map(c => {
			const key = el("i");
			key.style.background = lineColour(c.rgb);
			return el("button", {"aria-pressed": !this.hidden.has(c.key), onclick: () => { this.hidden.has(c.key) ? this.hidden.delete(c.key) : this.hidden.add(c.key); this.draw(); }}, key, c.name);
		}));
		const shown = list.filter(c => !this.hidden.has(c.key)), x = rows.map(r => r.month);
		const grid = el("div", {className: "two"});
		const last = (columns, data) => data.length ? table(columns, data) : null;
		this.body.replaceChildren(grid, el("br"));
		for (const [key, value, format] of CHARTS) this.chart(grid, key, x, shown.map(c => ({name: c.name, rgb: c.rgb, values: c.at.map(v => v && value(v))})), format);
		const css = getComputedStyle(document.documentElement).getPropertyValue("--accent").trim().slice(1);
		this.chart(this.body, "world_population", x, [{name: t("population"), rgb: css, values: rows.map(r => r.population)}], number);
		const names = new Map((report.companies || []).map(c => [c.id, c]));
		this.body.append(
			card(t("lines"), last([[t("line")], [t("company")], [t("vehicles"), 1], [t("this_year"), 1], [t("last_year"), 1]],
				[...report.lines || []].sort((a, b) => b.this_year + b.last_year - a.this_year - a.last_year).slice(0, 20).map(l => [l.route, names.get(l.company)?.name || "", number(l.vehicles), amount(l.this_year), amount(l.last_year)])) || quiet(t("no_lines"))),
			card(t("biggest"), last([[t("town")], [t("rank")], [t("population"), 1]], (report.towns || []).slice(0, 20).map(w => [w.name, t("ranks")[w.rank] || "", number(w.population)])) || quiet("–")));
	},
	chart(parent, key, x, series, format) {
		const box = el("div", {className: "chart"}), asTable = this.tables.has(key);
		const toggle = el("button", {onclick: () => { asTable ? this.tables.delete(key) : this.tables.add(key); this.draw(); }}, asTable ? t("chart") : t("table"));
		parent.append(el("section", {className: "card"}, el("div", {className: "chart-head"}, el("h2", {}, t(key)), toggle), box));
		if (asTable) {
			const rows = x.map((m, i) => [m, ...series.map(s => s.values[i] === null ? "–" : format(s.values[i]))]).reverse();
			const view = table([[t("month")], ...series.map(s => [s.name, 1])], rows);
			view.classList.add("table-view");
			box.append(view);
		} else if (!drawLines(box, x, series, (v, brief) => brief ? short(v) : format(v))) {
			box.append(quiet(t("no_history")));
		}
	},
};

/* ---- Timelapse ---- */
const film = {
	frames: [], at: 0, playing: false, speed: 12, names: false, game: "", images: new Map(), view: {x: .5, y: .5, zoom: 1}, big: false, video: {},
	async show(main) {
		this.box = el("div");
		main.append(this.box);
		this.at = -1;
		await this.load();
	},
	leave() { this.playing = false; },
	async load() {
		this.games = await get("/api/games");
		if (!this.games.some(g => g.game === this.game)) this.game = this.games[0]?.game || "";
		this.frames = this.game ? await get("/api/frames?game=" + encodeURIComponent(this.game)) : [];
		this.video = await get("/api/video");
		if (section === this) this.build();
	},
	build() {
		const take = el("button", {onclick: async () => { if (await order({action: "picture"}, t("taken"))) setTimeout(() => section === this && this.reload(), 6000); }}, t("take"));
		if (!this.frames.length) { this.box.replaceChildren(card(null, quiet(t("no_frames")), take)); return; }
		if (this.at < 0 || this.at >= this.frames.length) this.at = this.frames.length - 1;
		this.canvas = el("canvas");
		this.date = el("div", {className: "date"});
		this.playButton = el("button", {className: "main", onclick: () => this.play(!this.playing)}, t("play"));
		this.bar = el("input", {type: "range", min: 0, max: this.frames.length - 1, value: this.at, "aria-label": t("date"), oninput: e => { this.play(false); this.go(+e.target.value); }});
		const speed = el("select", {"aria-label": t("speed"), onchange: e => { this.speed = +e.target.value; }}, [2, 6, 12, 24, 48].map(s => el("option", {value: s, selected: s === this.speed}, t("per_second", s))));
		const names = el("label", {}, el("input", {type: "checkbox", checked: this.names, onchange: e => { this.names = e.target.checked; this.draw(); }}), " ", t("names"));
		const games = this.games.length > 1 ? el("select", {"aria-label": t("game"), onchange: e => { this.game = e.target.value; this.at = -1; this.play(false); this.load(); }},
			this.games.map(g => el("option", {value: g.game, selected: g.game === this.game}, `${g.current ? t("this_game") : t("game")}: ${g.from} – ${g.to}`))) : null;
		this.videoBox = el("div", {className: "row"});
		this.box.replaceChildren(
			el("div", {className: "map"}, this.canvas, this.date),
			el("div", {className: "player"}, this.playButton, this.bar, speed),
			el("div", {className: "row"}, names, el("button", {onclick: () => { this.view = {x: .5, y: .5, zoom: 1}; this.draw(); }}, t("reset_view")), take, games),
			this.videoBox, quiet(t("map_help")));
		this.showVideo();
		this.controls();
		this.go(this.at);
	},
	async reload() {
		const end = this.at === this.frames.length - 1, frames = await get("/api/frames?game=" + encodeURIComponent(this.game));
		if (section !== this || !this.frames.length) return section === this && this.load();
		this.frames = frames;
		this.bar.max = frames.length - 1;
		if (end && !this.playing) this.go(frames.length - 1);
	},
	async update() {
		if (this.stamp !== report.date) { this.stamp = report.date; await this.reload(); }
		if (this.video.state === "working") { this.video = await get("/api/video"); if (section === this && this.videoBox) this.showVideo(); }
	},
	showVideo() {
		const v = this.video, make = el("button", {disabled: v.state === "working", onclick: async () => {
			const answer = await post("/api/video", {game: this.game, fps: this.speed});
			if (!answer.ok) toast(errorText(answer.error));
			this.video = await get("/api/video");
			this.showVideo();
		}}, v.state === "working" ? t("film_working") : t("film"));
		this.videoBox.replaceChildren(...(v.possible ? [make] : [el("span", {className: "quiet"}, t("film_none"))]),
			...(v.state === "ready" ? [el("a", {href: "/timelapse.mp4"}, `${t("film_get")} (${number(v.size / 1048576 + .5)} MB)`)] : []), ...(v.state === "failed" ? [t("film_failed")] : []));
	},
	image(i, big) {
		const f = this.frames[i], url = `/map/${f.id}${big ? "_big" : ""}.png`;
		let image = this.images.get(url);
		if (image) this.images.delete(url); else {
			image = new Image();
			image.onload = () => section === this && i === this.at && this.draw();
			image.src = url;
		}
		this.images.set(url, image);
		for (const k of this.images.keys()) { if (this.images.size <= 48) break; this.images.delete(k); }
		return image;
	},
	go(i) {
		this.at = i;
		this.bar.value = i;
		this.date.textContent = this.frames[i].date.slice(0, 7);
		this.image(i, false);
		if (this.playing) for (let j = i + 1; j < Math.min(i + 24, this.frames.length); j++) this.image(j, false);
		this.draw();
	},
	play(on) {
		if (on && this.at === this.frames.length - 1) this.go(0);
		this.playing = on;
		this.playButton.textContent = on ? t("stop") : t("play");
		if (!on) return;
		let next = performance.now() + 1000 / this.speed;
		const step = now => {
			if (!this.playing || section !== this) return;
			if (now >= next && this.image(this.at + 1 < this.frames.length ? this.at + 1 : this.at, false).complete) {
				next = Math.max(next + 1000 / this.speed, now - 100);
				if (this.at + 1 >= this.frames.length) return this.play(false);
				this.go(this.at + 1);
			}
			requestAnimationFrame(step);
		};
		requestAnimationFrame(step);
	},
	/* How the picture lies on the canvas. */
	place(image) {
		const c = this.canvas, fit = Math.min(c.width / image.naturalWidth, c.height / image.naturalHeight) * this.view.zoom;
		const w = image.naturalWidth * fit, h = image.naturalHeight * fit;
		return {x: c.width / 2 - this.view.x * w, y: c.height / 2 - this.view.y * h, w, h, fit};
	},
	draw() {
		const c = this.canvas, dpr = window.devicePixelRatio || 1;
		if (!c?.isConnected) return;
		const width = Math.round(c.clientWidth * dpr), height = Math.round(c.clientHeight * dpr);
		if (c.width !== width || c.height !== height) { c.width = width; c.height = height; }
		let image = this.image(this.at, false);
		if (!image.complete || !image.naturalWidth) return;
		if (!this.playing && this.view.zoom > 1.5 && this.frames[this.at].big) {
			const big = this.image(this.at, true);
			if (big.complete && big.naturalWidth) image = big;
		}
		const g = c.getContext("2d"), p = this.place(image);
		g.clearRect(0, 0, width, height);
		g.imageSmoothingEnabled = p.fit < 1;
		g.drawImage(image, p.x, p.y, p.w, p.h);
		if (!this.names || this.game !== report.game || !report.map) return;
		g.font = `600 ${12 * dpr}px system-ui, sans-serif`;
		g.textAlign = "center";
		g.lineWidth = 3 * dpr;
		g.strokeStyle = "rgba(0, 0, 0, .8)";
		g.fillStyle = "#fff";
		const taken = [];
		for (const w of report.towns) {
			const x = p.x + (w.x + .5) / report.map.width * p.w, y = p.y + (w.y + .5) / report.map.height * p.h;
			if (x < 0 || y < 0 || x > width || y > height) continue;
			const half = g.measureText(w.name).width / 2 + 4 * dpr;
			if (taken.some(b => Math.abs(b[0] - x) < b[2] + half && Math.abs(b[1] - y) < 15 * dpr)) continue;
			taken.push([x, y, half]);
			g.strokeText(w.name, x, y);
			g.fillText(w.name, x, y);
		}
	},
	controls() {
		const c = this.canvas, v = () => this.view, pointers = new Map();
		const keep = () => { v().x = Math.min(1, Math.max(0, v().x)); v().y = Math.min(1, Math.max(0, v().y)); };
		const zoom = (factor, x, y) => {
			const image = this.image(this.at, false), r = c.getBoundingClientRect();
			if (!image.naturalWidth) return;
			const cx = (x - r.left) / r.width * c.width, cy = (y - r.top) / r.height * c.height;
			const before = this.place(image), u = (cx - before.x) / before.w, w = (cy - before.y) / before.h;
			this.view.zoom = Math.min(40, Math.max(1, v().zoom * factor));
			const after = this.place(image);
			this.view.x = u - (cx - c.width / 2) / after.w;
			this.view.y = w - (cy - c.height / 2) / after.h;
			if (this.view.zoom === 1) this.view.x = this.view.y = .5;
			keep();
			this.draw();
		};
		c.addEventListener("wheel", e => { e.preventDefault(); zoom(Math.exp(-e.deltaY * .0015), e.clientX, e.clientY); }, {passive: false});
		c.addEventListener("pointerdown", e => { c.setPointerCapture(e.pointerId); pointers.set(e.pointerId, e); });
		for (const n of ["pointerup", "pointercancel"]) c.addEventListener(n, e => pointers.delete(e.pointerId));
		c.addEventListener("pointermove", e => {
			const before = pointers.get(e.pointerId), image = this.image(this.at, false);
			if (!before || !image.naturalWidth) return;
			const other = [...pointers.values()].find(p => p.pointerId !== e.pointerId);
			pointers.set(e.pointerId, e);
			if (other) return zoom(Math.hypot(e.clientX - other.clientX, e.clientY - other.clientY) / Math.max(1, Math.hypot(before.clientX - other.clientX, before.clientY - other.clientY)), (e.clientX + other.clientX) / 2, (e.clientY + other.clientY) / 2);
			const p = this.place(image), dpr = window.devicePixelRatio || 1;
			this.view.x -= (e.clientX - before.clientX) * dpr / p.w;
			this.view.y -= (e.clientY - before.clientY) * dpr / p.h;
			keep();
			this.draw();
		});
	},
};

/* ---- Options of the mod ---- */
const yearText = m => m === 0 ? t("frozen") : m === 12 ? t("normal") : m % 12 === 0 ? t("times", m / 12) : t("minutes", m);
/** An entry of the list of actions in plain words. */
function actionText(what) {
	const option = what.match(/^(\w+) = (\d+)$/);
	if (option) {
		const [, key, v] = option;
		return `${t("o_" + key)}: ${key === "year_length" ? yearText(+v) : key === "road_joining" ? t("joining")[v] || v : key === "rival_road_vehicles" ? (+v ? number(+v) : t("no_limit")) : key === "max_companies" || key === "max_clients" ? number(+v) : t(+v ? "on" : "off")}`;
	}
	const other = what.match(/^(\w+)(?:: (.*))?$/s);
	return !other ? what : TEXTS["a_" + other[1]] ? t("a_" + other[1], other[2]) : t(other[1]);
}
const options = {
	show(main) {
		this.controls = {};
		const row = (key, control) => {
			control.id = "o_" + key;
			control.addEventListener("change", async () => {
				control.disabled = true;
				const value = control.type === "checkbox" ? +control.checked : +control.value;
				const ok = await order({action: "option", name: key, value}, t("saved"));
				if (ok) status.options[key] = control.type === "checkbox" ? !!value : value;
				control.disabled = false;
				this.set();
			});
			this.controls[key] = control;
			return el("div", {className: "option"}, el("label", {for: control.id}, t("o_" + key)), control, el("p", {className: "quiet"}, t(`o_${key}_d`)));
		};
		const flag = key => row(key, el("input", {type: "checkbox", className: "switch", role: "switch"}));
		const choice = (key, values, text) => {
			const now = status.options?.[key];
			if (now !== undefined && !values.includes(now)) values = [...values, now];
			return row(key, el("select", {}, values.map(v => el("option", {value: v}, text(v)))));
		};
		main.append(quiet(t("options_note")), el("section", {className: "card"},
			choice("year_length", [12, 24, 48, 96, 240, 480, 1440, 0], yearText), flag("town_growth"), flag("town_stops"), choice("road_joining", [0, 1, 2], v => t("joining")[v]),
			flag("events"), flag("track_wear"), flag("alerts"), choice("rival_road_vehicles", [0, 50, 100, 200, 300, 500], v => v ? number(v) : t("no_limit"))),
			el("section", {className: "card"}, choice("max_companies", [5, 10, 15, 25, 40, 60, 80, 100], number), choice("max_clients", [5, 10, 15, 25, 50, 75, 100, 150, 200, 255], number)));
		this.set();
	},
	set() {
		for (const [key, c] of Object.entries(this.controls)) {
			if (document.activeElement === c && c.tagName === "SELECT") continue;
			const v = status.options?.[key];
			if (c.type === "checkbox") c.checked = !!v; else if (v !== undefined) c.value = v;
			c.disabled = !status.online;
		}
	},
	update() { this.set(); },
};

/* ---- Manage ---- */
const admin = {
	show(main) {
		this.pause = el("button", {onclick: () => order({action: status.paused_by_admin ? "unpause" : "pause"})});
		this.note = quiet(t("waiting_note"));
		const name = el("input", {type: "text", className: "grow", maxLength: 60, placeholder: t("save_name"), "aria-label": t("save_name")});
		const message = el("input", {type: "text", className: "grow", maxLength: 200, placeholder: t("message"), "aria-label": t("message")});
		const form = (input, button, send) => el("form", {className: "row", onsubmit: async e => { e.preventDefault(); if (input.value.trim() && await send(input.value.trim())) { input.value = ""; this.lists(); } }}, input, el("button", {}, button));
		this.players = el("div");
		this.saves = el("div");
		this.log = el("div");
		main.append(
			card(t("running_game"), el("div", {className: "row"}, this.state = el("strong"), this.pause,
				el("button", {className: "danger", onclick: async () => { if (await ask(t("newgame_ask"), t("newgame"))) { await order({action: "newgame"}, t("creating")); this.lists(); } }}, t("newgame"))), this.note,
				form(name, t("save"), v => order({action: "save", name: v})), form(message, t("send"), v => order({action: "say", text: v}))),
			card(t("players"), this.players), card(t("saves"), this.saves), card(t("log"), this.log));
		this.update();
		this.lists();
	},
	update() {
		this.state.textContent = stateText();
		this.pause.textContent = status.paused_by_admin ? t("unpause") : t("pause");
		this.pause.disabled = !status.online;
		this.note.hidden = !status.paused || status.paused_by_admin;
		const clients = status.clients || [], key = JSON.stringify(clients);
		if (key === this.shown && this.players.childElementCount) return;
		this.shown = key;
		const act = (c, action, className) => el("button", {className, onclick: async () => { if (await ask(t(action + "_ask", c.name), t(action))) { await order({action, client: c.id}); this.lists(); } }}, t(action));
		this.players.replaceChildren(clients.length ? table([[t("player")], [t("company")], [t("address")], ["", 1]],
			clients.map(c => [c.name, c.company || t("spectator"), c.address, el("span", {}, act(c, "kick", ""), " ", act(c, "ban", "danger"))])) : quiet(t("nobody")));
	},
	async lists() {
		const [saves, actions] = await Promise.all([get("/api/saves"), get("/api/actions")]);
		const time = s => new Date(s * 1000).toLocaleString(locale(), {dateStyle: "short", timeStyle: "short"});
		this.saves.replaceChildren(saves.length ? table([[t("save_name")], [t("saved_at")], [t("size"), 1], ["", 1]], saves.slice(0, 40).map(s => [
			s.kind === "autosave" ? el("span", {}, s.name, el("span", {className: "quiet"}, ` (${t("automatic")})`)) : s.name, time(s.time), `${(s.size / 1048576).toLocaleString(locale(), {maximumFractionDigits: 1})} MB`,
			el("button", {disabled: !s.usable, onclick: async () => { if (await ask(t("load_ask", s.name), t("go_back"))) { await order({action: "load", name: s.name, kind: s.kind}, t("loading")); this.lists(); } }}, t("go_back"))])) : quiet(t("no_saves")));
		this.log.replaceChildren(actions.length ? table([[t("when")], [t("who")], [t("what")]], actions.slice(0, 30).map(a => [time(a.time), a.user, actionText(a.what) + (a.result ? ` (${errorText(a.result)})` : "")])) : quiet(t("no_log")));
	},
};

const SECTIONS = {summary, stats, timelapse: film, options, admin};

/* ---- The page itself ---- */
async function refresh() {
	try {
		status = await get("/api/status");
		if (!report.game || status.game !== report.game || Date.now() - (refresh.last || 0) > 15000) {
			refresh.last = Date.now();
			report = await get("/api/report");
		}
	} catch (e) {
		if (e.message === "login") return;
		status.online = false;
	}
	const note = document.querySelector("#offline");
	if (!note) return;
	note.hidden = status.online;
	document.querySelector(".side .name").textContent = status.name || "OpenTTD";
	document.title = `${status.name || "OpenTTD"} – Backoffice`;
	try { await section?.update?.(); } catch (e) { if (e.message !== "login") console.error(e); }
}

function setLanguage() {
	language = language === "es" ? "en" : "es";
	localStorage.setItem("language", language);
}
const languageButton = then => el("button", {onclick: () => { setLanguage(); then(); }}, language === "es" ? "English" : "Español");

function route() {
	const id = SECTIONS[location.hash.slice(1)] ? location.hash.slice(1) : "summary";
	section?.leave?.();
	section = SECTIONS[id];
	for (const a of document.querySelectorAll(".side a")) a.hash.slice(1) === id ? a.setAttribute("aria-current", "page") : a.removeAttribute("aria-current");
	const content = document.querySelector("#content");
	content.replaceChildren(el("h1", {}, t(id)));
	Promise.resolve(section.show(content)).catch(e => { if (e.message !== "login") { console.error(e); toast(errorText("offline")); } });
}

async function showApp() {
	document.documentElement.lang = language;
	section = null;
	document.body.replaceChildren(el("div", {className: "app"},
		el("nav", {className: "side"}, el("div", {className: "name"}, status.name || "OpenTTD"), Object.keys(SECTIONS).map(s => el("a", {href: "#" + s}, t(s))),
			el("div", {className: "foot"}, languageButton(showApp), el("button", {onclick: async () => { await post("/api/logout"); showLogin(); }}, t("logout")))),
		el("main", {}, el("div", {id: "offline", className: "note", hidden: true}, t("offline_note")), el("div", {id: "content"}))));
	await refresh();
	if (!document.querySelector("#content")) return;
	route();
	clearInterval(timer);
	timer = setInterval(refresh, 3000);
}

function showLogin() {
	if (document.querySelector(".login")) return;
	clearInterval(timer);
	section?.leave?.();
	section = null;
	document.documentElement.lang = language;
	const user = el("input", {type: "text", autocomplete: "username", required: true}), password = el("input", {type: "password", autocomplete: "current-password", required: true}), error = el("p", {className: "neg", role: "alert"});
	document.body.replaceChildren(el("form", {className: "card login", onsubmit: async e => {
		e.preventDefault();
		error.textContent = "";
		try {
			const r = await fetch("/api/login", {method: "POST", headers: {"Content-Type": "application/json", "X-Backoffice": "1"}, body: JSON.stringify({user: user.value, password: password.value})});
			if (r.ok) return showApp();
			error.textContent = errorText((await r.json()).error);
		} catch (x) { error.textContent = errorText("offline"); }
	}}, el("h1", {}, "Backoffice"), el("label", {}, t("user"), user), el("label", {}, t("password"), password), error,
		el("div", {className: "row"}, el("button", {className: "main"}, t("login")), languageButton(() => { document.body.replaceChildren(); showLogin(); }))));
	user.focus();
}

window.addEventListener("hashchange", () => document.querySelector("#content") && route());
let resizing = 0;
window.addEventListener("resize", () => { clearTimeout(resizing); resizing = setTimeout(() => section?.draw?.(), 150); });
matchMedia("(prefers-color-scheme: dark)").addEventListener("change", () => section?.draw?.());
showApp();
