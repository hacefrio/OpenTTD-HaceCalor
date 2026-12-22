/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file chart.cpp Drawing of charts. Knows nothing about the game: it gets points, colours and texts. */

#include "stdafx.h"
#include "chart.h"
#include "gfx_func.h"
#include "palette_func.h"
#include "strings_func.h"
#include "window_gui.h"
#include "zoom_func.h"
#include "core/geometry_func.hpp"
#include <cmath>

#include "table/strings.h"

#include "safeguards.h"

/**
 * Round the distance between grid lines up to 1, 2, 2.5 or 5 times a power of ten.
 * @param step The least distance.
 * @return The round one, at least 1.
 */
double GetNiceChartStep(double step)
{
	if (step <= 1) return 1;
	const double power = std::pow(10.0, std::floor(std::log10(step)));
	for (double f : {1.0, 2.0, 2.5, 5.0}) {
		if (f == 2.5 && power < 10) continue; // Only whole numbers.
		if (f * power >= step) return f * power;
	}
	return 10 * power;
}

/**
 * Points of a smooth curve through the given points. It never goes above or below two
 * neighbouring values, so it does not show highs or lows that aren't there (Fritsch-Carlson).
 * @param points The points, evenly ordered along x.
 * @return Points close together on the curve.
 */
std::vector<Point> SmoothChartCurve(std::span<const Point> points)
{
	const size_t n = points.size();
	if (n < 3) return {points.begin(), points.end()};

	std::vector<double> slope(n - 1), tangent(n);
	for (size_t i = 0; i + 1 < n; i++) slope[i] = static_cast<double>(points[i + 1].y - points[i].y) / (points[i + 1].x - points[i].x);
	tangent[0] = slope[0];
	tangent[n - 1] = slope[n - 2];
	for (size_t i = 1; i + 1 < n; i++) tangent[i] = slope[i - 1] * slope[i] <= 0 ? 0 : (slope[i - 1] + slope[i]) / 2;
	for (size_t i = 0; i + 1 < n; i++) {
		if (slope[i] == 0) {
			tangent[i] = tangent[i + 1] = 0;
			continue;
		}
		const double a = tangent[i] / slope[i], b = tangent[i + 1] / slope[i];
		const double s = a * a + b * b;
		if (s <= 9) continue;
		tangent[i] = 3 / std::sqrt(s) * a * slope[i];
		tangent[i + 1] = 3 / std::sqrt(s) * b * slope[i];
	}

	std::vector<Point> curve;
	for (size_t i = 0; i + 1 < n; i++) {
		const double h = points[i + 1].x - points[i].x;
		const int steps = std::max(1, static_cast<int>(std::abs(h)) / 3);
		for (int j = 0; j < steps; j++) {
			const double t = static_cast<double>(j) / steps, t2 = t * t, t3 = t2 * t;
			const double y = (2 * t3 - 3 * t2 + 1) * points[i].y + (t3 - 2 * t2 + t) * h * tangent[i] + (3 * t2 - 2 * t3) * points[i + 1].y + (t3 - t2) * h * tangent[i + 1];
			curve.emplace_back(static_cast<int>(std::lround(points[i].x + t * h)), static_cast<int>(std::lround(y)));
		}
	}
	curve.push_back(points[n - 1]);
	return curve;
}

/**
 * Draw a line through points.
 * @param points The points.
 * @param colour Its colour.
 * @param width Its width in pixels.
 * @param dash Length of the dashes in pixels, or 0 for a whole line. They go on from one point to the next.
 */
void DrawChartCurve(std::span<const Point> points, PixelColour colour, int width, int dash)
{
	double run = 0; // Length drawn so far, for the dashes.
	for (size_t i = 1; i < points.size(); i++) {
		const Point a = points[i - 1], b = points[i];
		if (dash <= 0) {
			GfxDrawLine(a.x, a.y, b.x, b.y, colour, width);
			continue;
		}
		const double length = std::hypot(b.x - a.x, b.y - a.y);
		for (double at = 0; at < length;) {
			const double phase = std::fmod(run + at, 2.0 * dash);
			const bool on = phase < dash;
			const double end = std::min(length, at + std::max(0.5, (on ? dash : 2.0 * dash) - phase));
			auto on_line = [&](double d) { return Point{static_cast<int>(std::lround(a.x + (b.x - a.x) * d / length)), static_cast<int>(std::lround(a.y + (b.y - a.y) * d / length))}; };
			if (on) {
				const Point p = on_line(at), q = on_line(end);
				GfxDrawLine(p.x, p.y, q.x, q.y, colour, width);
			}
			at = end;
		}
		run += length;
	}
}

/**
 * Fill the area between a curve and the zero line with a lighter pattern. It covers areas drawn before.
 * @param points The curve.
 * @param zero_y Height of the zero line on the screen.
 * @param colour The colour.
 * @param background Colour below the pattern.
 */
void DrawChartArea(std::span<const Point> points, int zero_y, PixelColour colour, PixelColour background)
{
	if (points.size() < 2) return;
	std::vector<Point> shape(points.begin(), points.end());
	shape.emplace_back(points.back().x, zero_y);
	shape.emplace_back(points.front().x, zero_y);
	GfxFillPolygon(shape, background);
	GfxFillPolygon(shape, colour, FillRectMode::Checker);
}

/**
 * Draw one bar from the zero line.
 * @param left Its left side.
 * @param right Its right side.
 * @param y Its end.
 * @param zero_y Height of the zero line on the screen.
 * @param colour The colour.
 * @param faint Whether to draw it half transparent.
 */
void DrawChartBar(int left, int right, int y, int zero_y, PixelColour colour, bool faint)
{
	GfxFillRect(left, std::min(y, zero_y), std::max(left, right), std::max(y, zero_y), colour, faint ? FillRectMode::Checker : FillRectMode::Opaque);
}

/**
 * Draw a pie with its key beside it: the biggest parts, and the rest together.
 * @param r Where to draw it.
 * @param rows The parts. Those that aren't above zero are left out.
 * @param others Name for the rest.
 * @param gap Colour of the gaps between the parts.
 */
void DrawChartPie(const Rect &r, std::vector<ChartRow> rows, const std::string &others, PixelColour gap)
{
	static constexpr size_t MAX_PARTS = 9;
	std::erase_if(rows, [](const ChartRow &row) { return row.value <= 0; });
	if (rows.empty()) {
		DrawStringMultiLine(r.Shrink(ScaleGUITrad(10)), GetString(STR_CHART_PIE_EMPTY), TextColour::White, {AlignmentH::Centre, AlignmentV::Middle});
		return;
	}
	std::ranges::stable_sort(rows, std::greater{}, &ChartRow::value);
	double total = 0;
	for (const ChartRow &row : rows) total += row.value;
	if (rows.size() > MAX_PARTS) {
		ChartRow rest{GREY_SCALE(9), others, 0, {}};
		for (size_t i = MAX_PARTS - 1; i < rows.size(); i++) rest.value += rows[i].value;
		rows.resize(MAX_PARTS - 1);
		rows.push_back(rest);
	}

	const int radius = std::max(10, std::min(r.Height() / 2 - ScaleGUITrad(8), r.Width() / 4 - ScaleGUITrad(8)));
	const Point centre{r.left + r.Width() / 4, r.top + r.Height() / 2};
	auto at = [&](double part, double distance) {
		const double angle = part * 2 * M_PI - M_PI / 2;
		return Point{centre.x + static_cast<int>(std::lround(std::cos(angle) * distance)), centre.y + static_cast<int>(std::lround(std::sin(angle) * distance))};
	};
	double from = 0;
	for (const ChartRow &row : rows) {
		const double to = from + row.value / total;
		std::vector<Point> shape;
		if (rows.size() > 1) shape.push_back(centre);
		const int steps = std::max(2, static_cast<int>((to - from) * 120));
		for (int i = 0; i <= steps; i++) shape.push_back(at(from + (to - from) * i / steps, radius));
		GfxFillPolygon(shape, row.colour);
		from = to;
	}
	if (rows.size() > 1) {
		from = 0;
		for (const ChartRow &row : rows) {
			const Point edge = at(from, radius + 1);
			GfxDrawLine(centre.x, centre.y, edge.x, edge.y, gap, ScaleGUITrad(1));
			from += row.value / total;
		}
	}

	const int line = GetCharacterHeight(FontSize::Small) + ScaleGUITrad(3);
	const int blob = GetCharacterHeight(FontSize::Small);
	Rect key = r.Shrink(ScaleGUITrad(8));
	key.left = r.left + r.Width() / 2 + ScaleGUITrad(6);
	key.top = std::max(r.top, centre.y - line * static_cast<int>(rows.size()) / 2);
	uint value_width = 0, name_width = 0;
	std::vector<std::string> values;
	for (const ChartRow &row : rows) {
		const int percent = static_cast<int>(std::lround(100 * row.value / total));
		std::string share = percent == 0 ? "<1%" : GetString(STR_CONFIG_SETTING_PERCENTAGE, percent);
		values.push_back(row.text.empty() ? share : fmt::format("{}  {}", row.text, share));
		value_width = std::max(value_width, GetStringBoundingBox(values.back(), FontSize::Small).width);
		name_width = std::max(name_width, GetStringBoundingBox(row.name, FontSize::Small).width);
	}
	key.right = std::min<int>(key.right, key.left + blob + name_width + value_width + ScaleGUITrad(24));
	const bool rtl = _current_text_dir == TD_RTL;
	for (size_t i = 0; i < rows.size() && key.top + line <= r.bottom; i++) {
		Rect mark = key.WithWidth(blob, rtl).WithHeight(blob);
		GfxFillRect(mark, rows[i].colour);
		const Rect text = key.Indent(blob + ScaleGUITrad(4), rtl);
		DrawString(text.Indent(value_width + ScaleGUITrad(6), !rtl), rows[i].name, TextColour::White, AlignmentH::Start, false, FontSize::Small);
		DrawString(text, values[i], TextColour::White, AlignmentH::End, false, FontSize::Small);
		key.top += line;
	}
}

/**
 * Draw the box with the values below the mouse.
 * @param bounds The graph; the box stays within it.
 * @param x Where the mouse is; the box goes beside it.
 * @param title First line.
 * @param rows The values.
 * @param more Last line, or empty for none.
 */
void DrawChartTooltip(const Rect &bounds, int x, const std::string &title, std::span<const ChartRow> rows, const std::string &more)
{
	const int line = GetCharacterHeight(FontSize::Small) + ScaleGUITrad(1);
	const int pad = ScaleGUITrad(4), space = ScaleGUITrad(8);
	const int blob = GetCharacterHeight(FontSize::Small) * 2 / 3;
	uint names = 0, values = 0;
	for (const ChartRow &row : rows) {
		names = std::max(names, GetStringBoundingBox(row.name, FontSize::Small).width);
		values = std::max(values, GetStringBoundingBox(row.text, FontSize::Small).width);
	}
	int width = blob + pad + names + space + values;
	width = std::max<int>(width, GetStringBoundingBox(title, FontSize::Small).width);
	if (!more.empty()) width = std::max<int>(width, GetStringBoundingBox(more, FontSize::Small).width);
	width += 2 * pad;
	const int height = line * static_cast<int>(1 + rows.size() + (more.empty() ? 0 : 1)) + 2 * pad;

	Rect box;
	box.left = x + space;
	if (box.left + width > bounds.right) box.left = std::max(bounds.left, x - space - width);
	box.right = box.left + width;
	box.top = bounds.top + pad;
	box.bottom = box.top + height;

	GfxFillRect(box, GREY_SCALE(10));
	GfxFillRect(box.Shrink(WidgetDimensions::scaled.bevel), PC_BLACK);
	Rect inner = box.Shrink(pad);
	DrawString(inner, title, TextColour::Yellow, AlignmentH::Start, false, FontSize::Small);
	inner.top += line;
	const bool rtl = _current_text_dir == TD_RTL;
	for (const ChartRow &row : rows) {
		const Rect mark = inner.WithWidth(blob, rtl).WithHeight(blob).Translate(0, (line - blob) / 2);
		GfxFillRect(mark, row.colour);
		const Rect text = inner.Indent(blob + pad, rtl);
		DrawString(text.Indent(values + space / 2, !rtl), row.name, TextColour::White, AlignmentH::Start, false, FontSize::Small);
		DrawString(text, row.text, TextColour::White, AlignmentH::End, false, FontSize::Small);
		inner.top += line;
	}
	if (!more.empty()) DrawString(inner, more, TextColour::Silver, AlignmentH::Start, false, FontSize::Small);
}
