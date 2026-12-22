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
#include <map>

#include "safeguards.h"

/** Colours of the lines, easy to tell apart on white. */
static constexpr std::array<PixelColour, 12> _metro_colours = {
	PC_RED, PC_DARK_BLUE, PC_GREEN, PC_ORANGE, PixelColour{0xAC}, PixelColour{0x98}, PC_VERY_DARK_BROWN, PC_YELLOW, PC_GRASS_LAND, PC_VERY_DARK_RED, PixelColour{0xA6}, PC_BLACK,
};

/** The metro map of a company. */
struct MetroMapWindow : Window {
	MetroMap map{}; ///< What is shown.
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
		MetroMap new_map = BuildMetroMap(static_cast<CompanyID>(this->window_number), this->filter, this->schematic);
		std::vector<std::string> new_names;
		for (const MetroStop &s : new_map.stops) new_names.push_back(StopName(s));
		if (only_changes && new_map == this->map && new_names == this->stop_names) return;
		this->map = std::move(new_map);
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

	/** Place of a stop on the map widget. */
	Point StopPosition(const Rect &r, const MetroStop &s) const
	{
		const Rect in = r.Shrink(ScaleGUITrad(24), ScaleGUITrad(20));
		const int w = std::max(1, this->map.width), h = std::max(1, this->map.height);
		/* The same scale both ways, so the map keeps its shape. */
		const double scale = std::min(static_cast<double>(in.Width()) / w, static_cast<double>(in.Height()) / h);
		const int left = in.left + static_cast<int>((in.Width() - this->map.width * scale) / 2);
		const int top = in.top + static_cast<int>((in.Height() - this->map.height * scale) / 2);
		return {left + static_cast<int>(s.x * scale), top + static_cast<int>(s.y * scale)};
	}

	/** Draw a filled circle. */
	static void DrawDisc(int cx, int cy, int radius, PixelColour colour)
	{
		for (int y = -radius; y <= radius; y++) {
			int x = 0;
			while ((x + 1) * (x + 1) + y * y <= radius * radius + radius / 2) x++;
			GfxFillRect(cx - x, cy + y, cx + x, cy + y, colour);
		}
	}

	/** Draw a piece of a line, and round its ends. */
	static void DrawPiece(Point a, Point b, PixelColour colour)
	{
		if (a.x == b.x && a.y == b.y) return;
		if (a.x == b.x || a.y == b.y) {
			const int half = LineWidth() / 2;
			GfxFillRect(std::min(a.x, b.x) - (a.x == b.x ? half : 0), std::min(a.y, b.y) - (a.y == b.y ? half : 0),
					std::max(a.x, b.x) + (a.x == b.x ? LineWidth() - half - 1 : 0), std::max(a.y, b.y) + (a.y == b.y ? LineWidth() - half - 1 : 0), colour);
		} else {
			GfxDrawLine(a.x, a.y, b.x, b.y, colour, LineWidth());
		}
		DrawDisc(a.x, a.y, LineWidth() / 2, colour);
		DrawDisc(b.x, b.y, LineWidth() / 2, colour);
	}

	/** Draw the way between two stops, straight and with one diagonal in the middle, as on a metro map. */
	static void DrawEdge(Point a, Point b, PixelColour colour)
	{
		const int dx = b.x - a.x, dy = b.y - a.y;
		const int diagonal = std::min(abs(dx), abs(dy));
		const int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
		Point p = a;
		if (abs(dx) >= abs(dy)) {
			p.x += sx * (abs(dx) - diagonal) / 2;
		} else {
			p.y += sy * (abs(dy) - diagonal) / 2;
		}
		const Point q{p.x + sx * diagonal, p.y + sy * diagonal};
		DrawPiece(a, p, colour);
		DrawPiece(p, q, colour);
		DrawPiece(q, b, colour);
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
		GfxFillRect(r, PC_WHITE);
		if (this->map.lines.empty()) {
			DrawStringMultiLine(r.Shrink(ScaleGUITrad(20)), STR_METRO_EMPTY, TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle});
			return;
		}

		std::vector<Point> at;
		for (const MetroStop &s : this->map.stops) at.push_back(this->StopPosition(r, s));

		/* Lines sharing the way between two stops run side by side. */
		std::map<std::pair<uint, uint>, std::vector<size_t>> shared;
		for (size_t i = 0; i < this->map.lines.size(); i++) {
			for (const auto &edge : this->map.lines[i].edges) shared[edge].push_back(i);
		}
		/* The selected line last, so it is on top. */
		for (const bool on_top : {false, true}) {
			for (const auto &[edge, lines] : shared) {
				for (size_t k = 0; k < lines.size(); k++) {
					const bool is_selected = this->map.lines[lines[k]].first == this->selected;
					if (is_selected != on_top) continue;
					Point a = at[edge.first], b = at[edge.second];
					const int offset = (2 * static_cast<int>(k) - static_cast<int>(lines.size()) + 1) * (LineWidth() + 1) / 2;
					if (abs(b.x - a.x) >= abs(b.y - a.y)) {
						a.y += offset;
						b.y += offset;
					} else {
						a.x += offset;
						b.x += offset;
					}
					const bool faded = this->selected != VehicleID::Invalid() && !is_selected;
					DrawEdge(a, b, faded ? PixelColour{0x0C} : LineColour(lines[k]));
				}
			}
		}

		std::vector<Rect> taken;
		for (size_t i = 0; i < at.size(); i++) {
			const int radius = StopRadius(this->map.stops[i]);
			DrawDisc(at[i].x, at[i].y, radius, PC_BLACK);
			DrawDisc(at[i].x, at[i].y, radius - std::max(1, ScaleGUITrad(1)), PC_WHITE);
			/* Stations joined by a walkway have a dot inside. */
			if (this->map.stops[i].joined != StationID::Invalid()) DrawDisc(at[i].x, at[i].y, std::max(1, radius / 3), PC_BLACK);
			taken.push_back({at[i].x - radius, at[i].y - radius, at[i].x + radius, at[i].y + radius});
		}
		if (!this->names) return;

		/* Names where they cover no other name or stop, the busiest stops first; without a free place there is no name. */
		std::vector<size_t> order(at.size());
		for (size_t i = 0; i < order.size(); i++) order[i] = i;
		std::ranges::stable_sort(order, [&](size_t a, size_t b) { return this->map.stops[a].lines > this->map.stops[b].lines; });
		for (size_t i : order) {
			const std::string &name = this->stop_names[i];
			const Dimension d = GetStringBoundingBox(name, FontSize::Small);
			const int w = d.width, h = d.height;
			const int gap = StopRadius(this->map.stops[i]) + ScaleGUITrad(2);
			const Point p = at[i];
			const int clear = LineWidth() / 2 + ScaleGUITrad(2); // Beside a line and not on it.
			for (const Point &corner : {
					Point{p.x + gap, p.y - h - clear}, Point{p.x + gap, p.y + clear},
					Point{p.x - w / 2, p.y + gap}, Point{p.x - w / 2, p.y - gap - h},
					Point{p.x - gap - w, p.y - h - clear}, Point{p.x - gap - w, p.y + clear}}) {
				const Rect box{corner.x, corner.y, corner.x + w, corner.y + h};
				if (box.left < r.left || box.right > r.right || box.top < r.top || box.bottom > r.bottom) continue;
				if (std::ranges::any_of(taken, [&](const Rect &t) { return box.left <= t.right && box.right >= t.left && box.top <= t.bottom && box.bottom >= t.top; })) continue;
				DrawString(box.left, box.right, box.top, name, TextColour::Black, AlignmentH::Start, false, FontSize::Small);
				taken.push_back(box);
				break;
			}
		}
	}

	static int StopRadius(const MetroStop &s)
	{
		return ScaleGUITrad(s.lines > 1 || s.joined != StationID::Invalid() ? 6 : 4);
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
				size.width = std::max<uint>(size.width, ScaleGUITrad(190));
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
				const Rect r = this->GetWidget<NWidgetBase>(WID_MM_MAP)->GetCurrentRect().Shrink(WidgetDimensions::scaled.bevel);
				const Rect in{0, 0, r.Width() - 1, r.Height() - 1};
				for (const MetroStop &s : this->map.stops) {
					const Point p = this->StopPosition(in, s);
					const int reach = StopRadius(s) + ScaleGUITrad(3);
					if (abs(p.x - (pt.x - r.left)) > reach || abs(p.y - (pt.y - r.top)) > reach) continue;
					const Station *st = Station::GetIfValid(s.station);
					if (st == nullptr) return;
					if (GetTileLayer(st->xy) != _view_layer) SetViewLayer(GetTileLayer(st->xy));
					ScrollMainWindowToTile(st->xy);
					if (click_count > 1) ShowStationViewWindow(st->index);
					return;
				}
				/* Beside the stations: no line stands out any more. */
				this->selected = VehicleID::Invalid();
				this->SetDirty();
				return;
			}

			case WID_MM_LEGEND: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->map.lines, pt.y, this, WID_MM_LEGEND, WidgetDimensions::scaled.framerect.top, LegendRowHeight());
				if (it == this->map.lines.end()) return;
				this->selected = it->first == this->selected ? VehicleID::Invalid() : it->first;
				this->SetDirty();
				return;
			}

			case WID_MM_SCHEMATIC: this->schematic = !this->schematic; break;
			case WID_MM_TRAINS: this->filter.trains = !this->filter.trains; break;
			case WID_MM_ROAD: this->filter.road = !this->filter.road; break;
			case WID_MM_OTHER: this->filter.other = !this->filter.other; break;
			case WID_MM_NAMES: this->names = !this->names; break;
			default: return;
		}
		this->Rebuild();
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
		NWidget(WWT_PANEL, Colours::Brown, WID_MM_MAP), SetFill(1, 1), SetResize(1, 1), SetToolTip(STR_METRO_MAP_TOOLTIP), EndContainer(),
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
	WindowPosition::Automatic, "metro_map", 640, 380,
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
