"use strict";
/* Line charts, with a crosshair that reads every line, and a table with the same numbers. */

const SVG = "http://www.w3.org/2000/svg";

function svg(tag, attributes, parent) {
	const e = document.createElementNS(SVG, tag);
	for (const k in attributes) e.setAttribute(k, attributes[k]);
	if (parent) parent.append(e);
	return e;
}

/** Colours of companies are those of the game; those that would vanish on the background are moved towards the ink. */
function lineColour(rgb) {
	const parse = h => [0, 2, 4].map(i => parseInt(h.slice(i, i + 2), 16));
	const css = getComputedStyle(document.documentElement);
	const light = c => c.map(v => (v /= 255) <= .04045 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4).reduce((s, v, i) => s + v * [.2126, .7152, .0722][i], 0);
	const surface = light(parse(css.getPropertyValue("--surface").trim().slice(1)));
	const ink = parse(css.getPropertyValue("--ink").trim().slice(1));
	let c = parse(rgb);
	for (let i = 0; i < 12; i++) {
		const l = light(c);
		if ((Math.max(l, surface) + .05) / (Math.min(l, surface) + .05) >= 3) break;
		c = c.map((v, j) => Math.round(v + (ink[j] - v) * .12));
	}
	return `rgb(${c.join()})`;
}

/** Round steps for an axis from low to high. */
function ticksOf(low, high, count) {
	const rough = (high - low) / count || 1, power = 10 ** Math.floor(Math.log10(rough));
	const step = [1, 2, 5, 10].map(m => m * power).find(s => s >= rough);
	const ticks = [];
	for (let v = Math.floor(low / step) * step; v < high + step * .999; v += step) ticks.push(Math.round(v / step) * step);
	return ticks;
}

/**
 * Draw lines.
 * @param box Element to fill.
 * @param x Labels ("year-month") of the points.
 * @param series [{name, rgb, values}], with null where there is no value.
 * @param format How to write a value, given (value, whether it has to be short).
 */
function drawLines(box, x, series, format) {
	box.replaceChildren();
	const width = Math.max(260, box.clientWidth), height = 250, left = 62, right = 14, top = 10, bottom = 24;
	const all = series.flatMap(s => s.values.filter(v => v !== null));
	if (x.length < 2 || !all.length) return false;
	const ticks = ticksOf(Math.min(0, ...minmax(all)), Math.max(...minmax(all), 1), 4);
	const low = ticks[0], high = ticks[ticks.length - 1];
	const when = x.map(m => { const p = m.split("-"); return +p[0] * 12 + +p[1] - 1; });
	const first = when[0], span = when[when.length - 1] - first || 1;
	const px = i => left + (when[i] - first) / span * (width - left - right);
	const py = v => top + (high - v) / (high - low) * (height - top - bottom);
	const root = svg("svg", {viewBox: `0 0 ${width} ${height}`, role: "img", tabindex: 0}, box);
	for (const v of ticks) {
		svg("line", {x1: left, x2: width - right, y1: py(v), y2: py(v), stroke: v === 0 ? "var(--axis)" : "var(--grid)"}, root);
		svg("text", {x: left - 8, y: py(v) + 4, "text-anchor": "end"}, root).textContent = format(v, true);
	}
	const labels = Math.max(2, Math.min(6, Math.floor(width / 110)));
	let previous = "";
	for (let i = 0; i < labels; i++) {
		const at = when.findIndex(w => w >= first + span * i / (labels - 1) - 1e-6);
		const text = span > 48 ? x[at].split("-")[0] : x[at];
		if (text === previous) continue;
		previous = text;
		svg("text", {x: px(at), y: height - 5, "text-anchor": i === 0 ? "start" : i === labels - 1 ? "end" : "middle"}, root).textContent = text;
	}
	for (const s of series) {
		let d = "", pen = false;
		s.values.forEach((v, i) => {
			if (v === null) { pen = false; return; }
			d += `${pen ? "L" : "M"}${px(i).toFixed(1)} ${py(v).toFixed(1)}`;
			pen = true;
		});
		svg("path", {d, fill: "none", stroke: lineColour(s.rgb), "stroke-width": 2, "stroke-linejoin": "round", "stroke-linecap": "round"}, root);
	}

	const cross = svg("line", {y1: top, y2: height - bottom, stroke: "var(--axis)", visibility: "hidden"}, root);
	const dots = series.map(s => svg("circle", {r: 4, fill: lineColour(s.rgb), stroke: "var(--surface)", "stroke-width": 2, visibility: "hidden"}, root));
	const tip = document.createElement("div");
	tip.className = "tip";
	tip.hidden = true;
	box.append(tip);
	let at = x.length - 1;
	const show = i => {
		at = Math.max(0, Math.min(x.length - 1, i));
		cross.setAttribute("x1", px(at));
		cross.setAttribute("x2", px(at));
		cross.setAttribute("visibility", "visible");
		tip.replaceChildren(Object.assign(document.createElement("div"), {textContent: x[at], className: "quiet"}));
		series.forEach((s, j) => dots[j].setAttribute("visibility", "hidden"));
		series.map((s, j) => [s, s.values[at], j]).filter(r => r[1] !== null).sort((a, b) => b[1] - a[1]).forEach(([s, v, j]) => {
			dots[j].setAttribute("cx", px(at));
			dots[j].setAttribute("cy", py(v));
			dots[j].setAttribute("visibility", "visible");
			const line = document.createElement("div"), key = document.createElement("i"), value = document.createElement("b");
			key.style.background = lineColour(s.rgb);
			value.textContent = format(v, false);
			line.append(key, value, s.name);
			tip.append(line);
		});
		tip.hidden = false;
		const scale = box.clientWidth / width, place = px(at) * scale;
		tip.style.left = (place + 14 + tip.offsetWidth > box.clientWidth ? Math.max(0, place - 14 - tip.offsetWidth) : place + 14) + "px";
	};
	const hide = () => {
		tip.hidden = true;
		for (const e of [cross, ...dots]) e.setAttribute("visibility", "hidden");
	};
	root.addEventListener("pointermove", e => {
		const r = root.getBoundingClientRect(), m = first + ((e.clientX - r.left) / r.width * width - left) / (width - left - right) * span;
		let best = 0;
		for (let i = 1; i < when.length; i++) if (Math.abs(when[i] - m) < Math.abs(when[best] - m)) best = i;
		show(best);
	});
	root.addEventListener("pointerleave", hide);
	root.addEventListener("focus", () => { if (root.matches(":focus-visible")) show(at); });
	root.addEventListener("blur", hide);
	root.addEventListener("keydown", e => {
		if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
		e.preventDefault();
		show(at + (e.key === "ArrowLeft" ? -1 : 1));
	});
	return true;
}

function minmax(values) {
	let low = Infinity, high = -Infinity;
	for (const v of values) { if (v < low) low = v; if (v > high) high = v; }
	return [low, high];
}
