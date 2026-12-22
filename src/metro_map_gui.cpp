/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file metro_map_gui.cpp The window with the metro map of a company. */

#include "stdafx.h"
#include "metro_map.h"
#include "lines.h"
#include "window_gui.h"
#include "window_func.h"
#include "gfx_func.h"
#include "palette_func.h"
#include "strings_func.h"
#include "company_base.h"
#include "station_base.h"
#include "station_func.h"
#include "map_func.h"
#include "viewport_func.h"
#include "zoom_func.h"
#include "core/backup_type.hpp"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "widgets/metro_map_widget.h"
#include "table/strings.h"
#include "settings_type.h"
#include <cmath>
#include <map>
#include <set>

#include "safeguards.h"

/** Colours of the lines, easy to tell apart on white. */
static constexpr std::array<PixelColour, 12> _metro_colours = {
	PC_RED, PC_DARK_BLUE, PC_GREEN, PC_ORANGE, PixelColour{0xAC}, PixelColour{0x98}, PC_VERY_DARK_BROWN, PC_YELLOW, PC_GRASS_LAND, PC_VERY_DARK_RED, PixelColour{0xA6}, PC_BLACK,
};

/** Exact place on the picture. */
struct MetroPoint {
	double x; ///< From left to right.
	double y; ///< From top to bottom.
};

/** The picture of the map, drawn once with soft edges and kept until something changes. */
class MetroPicture {
	std::vector<Colour> pixels; ///< The colours.
	std::vector<uint8_t> cover; ///< How much what is being drawn covers each pixel; 0 between two of them.
	std::vector<PixelColour> result; ///< The pixels in colours of the palette.

public:
	int width = 0; ///< Width of the picture.
	int height = 0; ///< Height of the picture.

	/** Start with white paper. */
	void Clear(int width, int height)
	{
		this->width = width;
		this->height = height;
		this->pixels.assign(static_cast<size_t>(width) * height, Colour(255, 255, 255));
		this->cover.assign(this->pixels.size(), 0);
	}

	/**
	 * Draw a line with round ends and corners. A line of one point is a disc.
	 * @param points The points it goes through.
	 * @param half Half of its width.
	 * @param colour The colour.
	 */
	void DrawPath(std::span<const MetroPoint> points, double half, Colour colour)
	{
		if (points.empty()) return;
		int left = this->width, top = this->height, right = -1, bottom = -1;
		for (size_t i = 0; i == 0 || i + 1 < points.size(); i++) {
			const MetroPoint a = points[i], b = points.size() == 1 ? a : points[i + 1];
			const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - half - 1))), x1 = std::min(this->width - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + half + 1)));
			const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - half - 1))), y1 = std::min(this->height - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + half + 1)));
			if (x0 > x1 || y0 > y1) continue;
			left = std::min(left, x0);
			right = std::max(right, x1);
			top = std::min(top, y0);
			bottom = std::max(bottom, y1);
			const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
			for (int y = y0; y <= y1; y++) {
				for (int x = x0; x <= x1; x++) {
					const double t = length2 == 0 ? 0 : std::clamp(((x - a.x) * dx + (y - a.y) * dy) / length2, 0.0, 1.0);
					const double distance = std::hypot(x - a.x - t * dx, y - a.y - t * dy);
					const double c = std::clamp(half + 0.5 - distance, 0.0, 1.0);
					uint8_t &was = this->cover[static_cast<size_t>(y) * this->width + x];
					was = std::max(was, static_cast<uint8_t>(c * 255));
				}
			}
		}
		for (int y = top; y <= bottom; y++) {
			for (int x = left; x <= right; x++) {
				const size_t i = static_cast<size_t>(y) * this->width + x;
				const uint c = this->cover[i];
				if (c == 0) continue;
				this->cover[i] = 0;
				Colour &p = this->pixels[i];
				auto mix = [c](uint8_t from, uint8_t to) { return static_cast<uint8_t>((from * (255 - c) + to * c) / 255); };
				p = Colour(mix(p.r, colour.r), mix(p.g, colour.g), mix(p.b, colour.b));
			}
		}
	}

	/** Turn it into colours of the palette. */
	void Finish()
	{
		this->result.clear();
		this->result.reserve(this->pixels.size());
		for (const Colour &c : this->pixels) {
			this->result.push_back(c.r == 255 && c.g == 255 && c.b == 255 ? PC_WHITE : PixelColour{GetNearestColourIndex(c)});
		}
	}

	/** Count the pixels in a box that are not white. */
	uint CountDrawn(const Rect &box) const
	{
		uint count = 0;
		for (int y = std::max(0, box.top); y <= std::min(this->height - 1, box.bottom); y++) {
			for (int x = std::max(0, box.left); x <= std::min(this->width - 1, box.right); x++) {
				if (this->result[static_cast<size_t>(y) * this->width + x].p != PC_WHITE.p) count++;
			}
		}
		return count;
	}

	/** Draw it at the upper left corner. */
	void Draw() const
	{
		GfxFillRect(0, 0, this->width - 1, this->height - 1, PC_WHITE);
		const int first = std::max(0, _cur_dpi->top), last = std::min(this->height, _cur_dpi->top + _cur_dpi->height);
		for (int y = first; y < last; y++) {
			const PixelColour *row = &this->result[static_cast<size_t>(y) * this->width];
			for (int x = 0; x < this->width;) {
				int end = x + 1;
				while (end < this->width && row[end].p == row[x].p) end++;
				if (row[x].p != PC_WHITE.p) GfxFillRect(x, y, end - 1, y, row[x]);
				x = end;
			}
		}
	}
};

/** The metro map of a company. */
struct MetroMapWindow : Window {
	static constexpr double MAX_ZOOM = 20.0; ///< How far the wheel zooms in.

	MetroMap raw{}; ///< The stops and lines, before their layout.
	MetroMap map{}; ///< What is shown.
	mutable MetroPicture picture{}; ///< The lines and stops, drawn.
	mutable bool redraw = true; ///< The picture has to be drawn again.
	double zoom = 1.0; ///< 1 when the whole map is in view.
	double centre_x = 0.5; ///< Part of the map in the middle of the view, from left to right.
	double centre_y = 0.5; ///< Part of the map in the middle of the view, from top to bottom.
	std::vector<std::string> stop_names{}; ///< Names of the stops of the map.
	MetroMapFilter filter{}; ///< Which lines are shown.
	bool schematic = true; ///< Tidy diagram, or the real positions.
	bool names = true; ///< Show the station names.
	VehicleID selected = VehicleID::Invalid(); ///< First vehicle of the line that stands out.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the lines.

	MetroMapWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_MM_SCROLLBAR);
		this->FinishInitNested(number);
		this->owner = this->window_number;
		this->Rebuild();
	}

	/**
	 * Make the map again.
	 * @param only_changes Draw it only when something is different.
	 */
	void Rebuild(bool only_changes = false)
	{
		MetroMap new_map = CollectMetroMap(static_cast<CompanyID>(this->window_number), this->filter);
		std::vector<std::string> new_names;
		for (const MetroStop &s : new_map.stops) new_names.push_back(StopName(s));
		if (only_changes && new_map == this->raw && new_names == this->stop_names) return;
		/* The layout takes some time: keep it while only the numbers of vehicles change. */
		const bool same = only_changes && new_map.stops == this->raw.stops && std::ranges::equal(new_map.lines, this->raw.lines, {}, &MetroLine::edges, &MetroLine::edges);
		this->raw = std::move(new_map);
		if (same) {
			this->map.lines = this->raw.lines;
		} else {
			this->map = this->raw;
			LayOutMetroMap(this->map, this->schematic);
		}
		this->redraw = true;
		this->stop_names = std::move(new_names);
		if (std::ranges::find(this->map.lines, this->selected, &MetroLine::first) == this->map.lines.end()) this->selected = VehicleID::Invalid();
		this->vscroll->SetCount(this->map.lines.size());
		this->SetWidgetLoweredState(WID_MM_SCHEMATIC, this->schematic);
		this->SetWidgetLoweredState(WID_MM_TRAINS, this->filter.trains);
		this->SetWidgetLoweredState(WID_MM_ROAD, this->filter.road);
		this->SetWidgetLoweredState(WID_MM_OTHER, this->filter.other);
		this->SetWidgetLoweredState(WID_MM_NAMES, this->names);
		this->SetDirty();
	}

	static PixelColour LineColour(size_t index)
	{
		return _metro_colours[index % _metro_colours.size()];
	}

	static int LineWidth()
	{
		return ScaleGUITrad(4);
	}

	static int LegendRowHeight()
	{
		return GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(4);
	}

	/** Pixels for each unit of the map. */
	double GetScale(const Rect &r) const
	{
		const Rect in = r.Shrink(ScaleGUITrad(64), ScaleGUITrad(24));
		/* The same scale both ways, so the map keeps its shape. */
		const double scale = std::min(static_cast<double>(in.Width()) / std::max(1, this->map.width), static_cast<double>(in.Height()) / std::max(1, this->map.height));
		/* A small network does not have to fill a large window. */
		return (this->schematic ? std::min<double>(scale, ScaleGUITrad(36)) : scale) * this->zoom;
	}

	/** Place of a point of the map on the widget. */
	MetroPoint Place(const Rect &r, double x, double y) const
	{
		const double scale = this->GetScale(r);
		return {r.left + r.Width() / 2.0 + (x - this->map.left - this->map.width * this->centre_x) * scale,
				r.top + r.Height() / 2.0 + (y - this->map.top - this->map.height * this->centre_y) * scale};
	}

	/** Place of a stop on the map widget. */
	Point StopPosition(const Rect &r, const MetroStop &s) const
	{
		const MetroPoint p = this->Place(r, s.x, s.y);
		return {static_cast<int>(std::lround(p.x)), static_cast<int>(std::lround(p.y))};
	}

	/** Width of the lines on the map: thinner when there is little room. */
	double GetMapLineWidth(const Rect &r) const
	{
		if (!this->schematic) return ScaleGUITrad(4);
		return std::clamp<double>(this->GetScale(r) * 0.4, ScaleGUITrad(2), ScaleGUITrad(5));
	}

	/**
	 * Round the corners of a line.
	 * @param points The points of the line.
	 * @param radius How far before a corner it starts to bend.
	 * @return The points of the round line.
	 */
	static std::vector<MetroPoint> RoundCorners(const std::vector<MetroPoint> &points, double radius)
	{
		if (points.size() < 3) return points;
		std::vector<MetroPoint> round{points.front()};
		for (size_t i = 1; i + 1 < points.size(); i++) {
			const MetroPoint a = points[i - 1], p = points[i], b = points[i + 1];
			const double la = std::hypot(a.x - p.x, a.y - p.y), lb = std::hypot(b.x - p.x, b.y - p.y);
			if (la < 0.1 || lb < 0.1) continue;
			const double ra = std::min(radius, la / 2) / la, rb = std::min(radius, lb / 2) / lb;
			const MetroPoint s{p.x + (a.x - p.x) * ra, p.y + (a.y - p.y) * ra}, e{p.x + (b.x - p.x) * rb, p.y + (b.y - p.y) * rb};
			for (int k = 0; k <= 6; k++) {
				const double t = k / 6.0, u = 1 - t;
				round.push_back({u * u * s.x + 2 * u * t * p.x + t * t * e.x, u * u * s.y + 2 * u * t * p.y + t * t * e.y});
			}
		}
		round.push_back(points.back());
		return round;
	}

	/** A piece of the map that some lines share. */
	struct Track {
		std::set<size_t> lines; ///< The lines over it.
		Point from; ///< The end from where the lines are numbered, left to right.
	};

	/** Draw the lines and the stops, side by side where lines share the way. */
	void DrawPicture(const Rect &r) const
	{
		this->picture.Clear(r.Width(), r.Height());
		const double width = this->GetMapLineWidth(r), spacing = width + ScaleGUITrad(1);

		auto key = [](Point a, Point b) {
			const std::pair<int, int> x{a.x, a.y}, y{b.x, b.y};
			return std::pair{std::min(x, y), std::max(x, y)};
		};
		std::map<std::pair<uint, uint>, std::vector<size_t>> users;
		for (size_t i = 0; i < this->map.lines.size(); i++) {
			for (const auto &edge : this->map.lines[i].edges) users[edge].push_back(i);
		}
		std::map<std::pair<std::pair<int, int>, std::pair<int, int>>, Track> tracks;
		for (const MetroPath &path : this->map.paths) {
			for (size_t i = 0; i + 1 < path.nodes.size(); i++) {
				auto [it, added] = tracks.try_emplace(key(path.nodes[i], path.nodes[i + 1]));
				if (added) it->second.from = path.nodes[i];
				for (size_t line : users[path.edge]) it->second.lines.insert(line);
			}
		}

		/* How far each line is beside the middle of a path, and where that brings its corners. */
		auto beside = [&](const MetroPath &path, size_t line) {
			std::vector<MetroPoint> points;
			MetroPoint last_dir{};
			double last_off = 0;
			for (size_t i = 0; i + 1 < path.nodes.size(); i++) {
				const Point na = path.nodes[i], nb = path.nodes[i + 1];
				const Track &track = tracks.at(key(na, nb));
				const double rank = static_cast<double>(std::distance(track.lines.begin(), track.lines.find(line)));
				double off = (rank - (track.lines.size() - 1) / 2.0) * spacing;
				if (track.from.x != na.x || track.from.y != na.y) off = -off;
				const MetroPoint a = this->Place(r, na.x, na.y), b = this->Place(r, nb.x, nb.y);
				const double length = std::max(0.001, std::hypot(b.x - a.x, b.y - a.y));
				const MetroPoint dir{(b.x - a.x) / length, (b.y - a.y) / length};
				/* To the right of the way it goes is (-y, x). */
				const MetroPoint here{a.x - dir.y * off, a.y + dir.x * off};
				if (i == 0) {
					points.push_back(here);
				} else {
					const double cross = last_dir.x * dir.y - last_dir.y * dir.x;
					const MetroPoint before{a.x - last_dir.y * last_off, a.y + last_dir.x * last_off};
					if (std::abs(cross) > 0.05) {
						const double t = ((here.x - before.x) * dir.y - (here.y - before.y) * dir.x) / cross;
						points.push_back({before.x + last_dir.x * t, before.y + last_dir.y * t});
					} else if (std::abs(off - last_off) > 0.1) {
						/* Other lines join or leave: move aside, not at once. */
						const double slide = std::min(length * 0.45, std::abs(off - last_off));
						points.push_back({before.x - last_dir.x * slide, before.y - last_dir.y * slide});
						points.push_back({here.x + dir.x * slide, here.y + dir.y * slide});
					}
				}
				if (i + 2 == path.nodes.size()) points.push_back({b.x - dir.y * off, b.y + dir.x * off});
				last_dir = dir;
				last_off = off;
			}
			return RoundCorners(points, std::max(spacing, this->GetScale(r) * (this->schematic ? 0.6 : 0)));
		};

		/* The selected line last, so it is on top. */
		for (const bool on_top : {false, true}) {
			for (const MetroPath &path : this->map.paths) {
				std::vector<std::pair<size_t, std::vector<MetroPoint>>> drawn;
				for (size_t line : users[path.edge]) {
					if ((this->map.lines[line].first == this->selected) == on_top) drawn.emplace_back(line, beside(path, line));
				}
				/* A white edge tells lines that cross apart. */
				for (const auto &[line, points] : drawn) this->picture.DrawPath(points, width / 2 + ScaleGUITrad(1), Colour(255, 255, 255));
				for (const auto &[line, points] : drawn) {
					const bool faded = this->selected != VehicleID::Invalid() && !on_top;
					this->picture.DrawPath(points, width / 2, faded ? Colour(214, 214, 214) : _cur_palette.palette[LineColour(line).p]);
				}
			}
		}

		for (const MetroStop &s : this->map.stops) {
			const MetroPoint at = this->Place(r, s.x, s.y);
			const double radius = this->StopRadius(r, s);
			const std::array<MetroPoint, 1> point{at};
			this->picture.DrawPath(point, radius, Colour(20, 20, 20));
			this->picture.DrawPath(point, radius - std::max(1.5, ScaleGUITrad(3) / 2.0), Colour(255, 255, 255));
			/* Stations joined by a walkway have a dot inside. */
			if (s.joined != StationID::Invalid()) this->picture.DrawPath(point, radius / 3, Colour(20, 20, 20));
		}
		this->picture.Finish();
	}

	/** Name of a stop, with its level when it is not on the ground. */
	static std::string StopName(const MetroStop &s)
	{
		const Station *st = Station::GetIfValid(s.station);
		if (st == nullptr) return {};
		const uint layer = GetTileLayer(st->xy);
		if (layer == MAP_LAYER_SURFACE) return GetString(STR_METRO_STOP, st->index);
		return GetString(STR_METRO_STOP_LEVEL, st->index, GetLayerLevel(layer));
	}

	void DrawMap(const Rect &r) const
	{
		if (this->map.lines.empty()) {
			GfxFillRect(r, PC_WHITE);
			DrawStringMultiLine(r.Shrink(ScaleGUITrad(20)), STR_METRO_EMPTY, TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle});
			return;
		}

		if (this->redraw || this->picture.width != r.Width() || this->picture.height != r.Height()) {
			this->DrawPicture(r);
			this->redraw = false;
		}
		this->picture.Draw();

		std::vector<Point> at;
		std::vector<Rect> taken;
		for (const MetroStop &s : this->map.stops) {
			const Point p = this->StopPosition(r, s);
			const int radius = static_cast<int>(std::ceil(this->StopRadius(r, s)));
			at.push_back(p);
			taken.push_back({p.x - radius, p.y - radius, p.x + radius, p.y + radius});
		}
		if (!this->names) return;

		/* Names where they cover no other name or stop, and as little of the lines as possible; the busiest stops first. Without a free place there is no name. */
		std::vector<size_t> order(at.size());
		for (size_t i = 0; i < order.size(); i++) order[i] = i;
		std::ranges::stable_sort(order, [&](size_t a, size_t b) { return this->map.stops[a].lines > this->map.stops[b].lines; });
		const int width = static_cast<int>(std::ceil(this->GetMapLineWidth(r)));
		for (size_t i : order) {
			const std::string &name = this->stop_names[i];
			const Dimension d = GetStringBoundingBox(name, FontSize::Small);
			const int w = d.width, h = d.height;
			const int gap = static_cast<int>(std::ceil(this->StopRadius(r, this->map.stops[i]))) + ScaleGUITrad(2);
			const Point p = at[i];
			if (p.x < r.left || p.x > r.right || p.y < r.top || p.y > r.bottom) continue;
			const int clear = width / 2 + ScaleGUITrad(2); // Beside a line and not on it.
			const int middle = std::max(r.left, std::min(p.x - w / 2, r.right - w)); // Not over the edge.
			uint best_covered = UINT_MAX;
			Rect best{};
			for (const Point &corner : {
					Point{p.x + gap, p.y - h / 2}, Point{p.x - gap - w, p.y - h / 2},
					Point{p.x + gap, p.y - h - clear}, Point{p.x + gap, p.y + clear},
					Point{middle, p.y + gap}, Point{middle, p.y - gap - h},
					Point{p.x - gap - w, p.y - h - clear}, Point{p.x - gap - w, p.y + clear},
					Point{middle, p.y + gap + h}, Point{middle, p.y - gap - 2 * h}}) {
				const Rect box{corner.x, corner.y, corner.x + w, corner.y + h};
				if (box.left < r.left || box.right > r.right || box.top < r.top || box.bottom > r.bottom) continue;
				if (std::ranges::any_of(taken, [&](const Rect &t) { return box.left <= t.right && box.right >= t.left && box.top <= t.bottom && box.bottom >= t.top; })) continue;
				const uint covered = this->picture.CountDrawn(box);
				if (covered >= best_covered) continue;
				best_covered = covered;
				best = box;
			}
			if (best_covered == UINT_MAX) continue;
			/* On a line, some white below keeps it readable. */
			if (best_covered > 0) GfxFillRect(best.left - 1, best.top, best.right + 1, best.bottom, PC_WHITE);
			DrawString(best.left, best.right, best.top, name, TextColour::Black, AlignmentH::Start, false, FontSize::Small);
			taken.push_back(best);
		}
	}

	/** Radius of a stop: larger where several lines stop. */
	double StopRadius(const Rect &r, const MetroStop &s) const
	{
		const double width = this->GetMapLineWidth(r);
		return s.lines > 1 || s.joined != StationID::Invalid() ? width * 0.5 + width : width * 0.5 + width * 0.6;
	}

	/** The stop at a point of the map widget, or \c nullptr. */
	const MetroStop *GetStopAt(Point pt) const
	{
		const Rect r = this->GetWidget<NWidgetBase>(WID_MM_MAP)->GetCurrentRect().Shrink(WidgetDimensions::scaled.bevel);
		const Rect in{0, 0, r.Width() - 1, r.Height() - 1};
		for (const MetroStop &s : this->map.stops) {
			const Point p = this->StopPosition(in, s);
			const int reach = static_cast<int>(this->StopRadius(in, s)) + ScaleGUITrad(3);
			if (abs(p.x - (pt.x - r.left)) <= reach && abs(p.y - (pt.y - r.top)) <= reach) return &s;
		}
		return nullptr;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_MM_CAPTION) return GetString(STR_METRO_CAPTION, static_cast<CompanyID>(this->window_number));
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_MM_MAP:
				size.width = std::max<uint>(size.width, ScaleGUITrad(300));
				size.height = std::max<uint>(size.height, ScaleGUITrad(240));
				break;
			case WID_MM_LEGEND:
				size.width = std::max<uint>(size.width, ScaleGUITrad(250));
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_MM_MAP) {
			DrawPixelInfo tmp_dpi;
			const Rect in = r.Shrink(WidgetDimensions::scaled.bevel);
			if (!FillDrawPixelInfo(&tmp_dpi, in)) return;
			AutoRestoreBackup dpi_backup(_cur_dpi, &tmp_dpi);
			this->DrawMap({0, 0, in.Width() - 1, in.Height() - 1});
			return;
		}
		if (widget != WID_MM_LEGEND) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const int row = LegendRowHeight();
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->map.lines);
		for (auto it = first; it != last; ++it) {
			const Rect line = ir.WithHeight(row);
			const bool is_selected = it->first == this->selected;
			if (is_selected) GfxFillRect(line, PC_DARK_GREY);
			const int swatch = ScaleGUITrad(12);
			const int middle = line.top + row / 2;
			GfxFillRect(line.left + ScaleGUITrad(2), middle - LineWidth() / 2, line.left + ScaleGUITrad(2) + swatch, middle + LineWidth() / 2, LineColour(std::distance(this->map.lines.begin(), it)));
			DrawString(line.Indent(swatch + ScaleGUITrad(6), false).CentreToHeight(GetCharacterHeight(FontSize::Normal)), GetString(STR_METRO_LINE, it->vehicles, it->name), is_selected ? TextColour::White : TextColour::Black);
			ir.top += row;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_MM_MAP: {
				if (const MetroStop *s = this->GetStopAt(pt); s != nullptr) {
					const Station *st = Station::GetIfValid(s->station);
					if (st == nullptr) return;
					if (GetTileLayer(st->xy) != _view_layer) SetViewLayer(GetTileLayer(st->xy));
					ScrollMainWindowToTile(st->xy);
					if (click_count > 1) ShowStationViewWindow(st->index);
					return;
				}
				/* Beside the stations: no line stands out any more. */
				this->selected = VehicleID::Invalid();
				this->redraw = true;
				this->SetDirty();
				return;
			}

			case WID_MM_LEGEND: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->map.lines, pt.y, this, WID_MM_LEGEND, WidgetDimensions::scaled.framerect.top, LegendRowHeight());
				if (it == this->map.lines.end()) return;
				this->selected = it->first == this->selected ? VehicleID::Invalid() : it->first;
				this->redraw = true;
				this->SetDirty();
				return;
			}

			case WID_MM_SCHEMATIC:
				this->schematic = !this->schematic;
				this->SetZoom(1.0, 0.5, 0.5);
				break;

			case WID_MM_TRAINS: this->filter.trains = !this->filter.trains; break;
			case WID_MM_ROAD: this->filter.road = !this->filter.road; break;
			case WID_MM_OTHER: this->filter.other = !this->filter.other; break;
			case WID_MM_NAMES: this->names = !this->names; break;
			default: return;
		}
		this->Rebuild();
	}

	/** Change what part of the map is in view. */
	void SetZoom(double zoom, double x, double y)
	{
		this->zoom = std::clamp(zoom, 1.0, MAX_ZOOM);
		/* All of it in view: in the middle. */
		this->centre_x = this->zoom == 1.0 ? 0.5 : std::clamp(x, 0.0, 1.0);
		this->centre_y = this->zoom == 1.0 ? 0.5 : std::clamp(y, 0.0, 1.0);
		this->redraw = true;
		this->SetWidgetDirty(WID_MM_MAP);
	}

	void OnMouseWheel(int wheel, WidgetID widget) override
	{
		if (widget != WID_MM_MAP) return;
		const Rect r = this->GetWidget<NWidgetBase>(WID_MM_MAP)->GetCurrentRect().Shrink(WidgetDimensions::scaled.bevel);
		const double scale = this->GetScale(r.Translate(-r.left, -r.top));
		const double zoom = std::clamp(wheel < 0 ? this->zoom * 1.3 : this->zoom / 1.3, 1.0, MAX_ZOOM);
		/* What is below the mouse stays there. */
		const double dx = (_cursor.pos.x - this->left - r.left - r.Width() / 2.0) * (1 / scale - this->zoom / (scale * zoom));
		const double dy = (_cursor.pos.y - this->top - r.top - r.Height() / 2.0) * (1 / scale - this->zoom / (scale * zoom));
		this->SetZoom(zoom < 1.05 ? 1.0 : zoom, this->centre_x + dx / std::max(1, this->map.width), this->centre_y + dy / std::max(1, this->map.height));
	}

	bool OnRightClick([[maybe_unused]] Point pt, WidgetID widget) override
	{
		if (widget != WID_MM_MAP || _scrolling_viewport || this->zoom == 1.0) return false;
		_scrolling_viewport = true;
		return true;
	}

	void OnScroll(Point delta) override
	{
		if (_settings_client.gui.scroll_mode == ViewportScrollMode::ViewportRMBFixed || _settings_client.gui.scroll_mode == ViewportScrollMode::MapRMBFixed) _cursor.fix_at = true;
		const Rect r = this->GetWidget<NWidgetBase>(WID_MM_MAP)->GetCurrentRect().Shrink(WidgetDimensions::scaled.bevel);
		const double scale = this->GetScale(r);
		this->SetZoom(this->zoom, this->centre_x + delta.x / scale / std::max(1, this->map.width), this->centre_y + delta.y / scale / std::max(1, this->map.height));
	}

	/** On a stop: its name and its lines. The explanation of the map would cover it. */
	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_MM_MAP) return false;
		const MetroStop *s = this->GetStopAt(pt);
		if (s == nullptr) return this->map.lines.empty() ? false : true;
		const uint index = static_cast<uint>(s - this->map.stops.data());
		std::string text = this->stop_names[index];
		for (const MetroLine &line : this->map.lines) {
			if (std::ranges::any_of(line.edges, [index](const auto &e) { return e.first == index || e.second == index; })) text += "\n" + GetString(STR_METRO_LINE, line.vehicles, line.name);
		}
		GuiShowTooltips(this, GetEncodedString(STR_METRO_STOP_TOOLTIP, text), close_cond);
		return true;
	}

	void OnResize() override
	{
		const int height = this->GetWidget<NWidgetBase>(WID_MM_LEGEND)->current_y - WidgetDimensions::scaled.framerect.Vertical();
		this->vscroll->SetCapacity(std::max(1, height / LegendRowHeight()));
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** Lines and stations change while playing. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(4), [this](auto) {
		this->Rebuild(true);
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_metro_map_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_MM_CAPTION), SetStringTip(STR_METRO_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_MM_MAP), SetFill(1, 1), SetResize(1, 1), EndContainer(),
		NWidget(WWT_PANEL, Colours::Brown, WID_MM_LEGEND), SetFill(0, 1), SetResize(0, 1), SetScrollbar(WID_MM_SCROLLBAR), SetToolTip(STR_METRO_LEGEND_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_MM_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_MM_SCHEMATIC), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_METRO_SCHEMATIC, STR_METRO_SCHEMATIC_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_MM_NAMES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_METRO_NAMES, STR_METRO_NAMES_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_MM_TRAINS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_METRO_TRAINS, STR_METRO_TRAINS_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_MM_ROAD), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_METRO_ROAD, STR_METRO_ROAD_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_MM_OTHER), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_METRO_OTHER, STR_METRO_OTHER_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _metro_map_desc(
	WindowPosition::Automatic, "metro_map", 900, 560,
	WindowClass::MetroMap, WindowClass::None,
	{},
	_nested_metro_map_widgets
);

/**
 * Show the metro map of a company.
 * @param company The company.
 */
void ShowMetroMapWindow(CompanyID company)
{
	if (!Company::IsValidID(company)) return;
	AllocateWindowDescFront<MetroMapWindow>(_metro_map_desc, company);
}
