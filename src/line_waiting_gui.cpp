/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file line_waiting_gui.cpp How many passengers wait for each line, and at which of its stops. */

#include "stdafx.h"
#include "lines.h"
#include "cargotype.h"
#include "cargopacket.h"
#include "company_base.h"
#include "company_func.h"
#include "gfx_func.h"
#include "gui.h"
#include "map_func.h"
#include "order_base.h"
#include "station_base.h"
#include "station_func.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "vehicle_base.h"
#include "vehicle_gui.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/line_waiting_widget.h"

#include "table/strings.h"

#include <map>
#include <set>
#include <tuple>

#include "safeguards.h"

/** Cargo at a station that can be loaded, by the station where it wants to go next; invalid for any. */
using WaitingByNext = std::map<StationID, uint>;

/**
 * Count what waits for each line of a company, at each of its stops.
 * With cargo distribution people wait for a certain next station: they count only for lines that go there next.
 * People who take any vehicle count for each line that stops there.
 * Vehicles that go the same way are one line, also when each has its own orders.
 * @param company The company.
 * @param passengers_only Whether to count only passengers, or all that the vehicles of the line carry.
 * @return The lines that carry it, those with the most waiting first.
 */
std::vector<LineWaiting> CollectLineWaiting(CompanyID company, bool passengers_only)
{
	std::vector<LineWaiting> lines;
	std::map<std::pair<StationID, CargoType>, WaitingByNext> waiting;
	std::map<StationID, uint> lines_at;
	std::map<std::tuple<VehicleType, std::set<CargoType>, std::map<StationID, std::set<StationID>>>, size_t> same;

	for (const LineRow &row : CollectLines(company)) {
		const Vehicle *first = Vehicle::GetIfValid(row.first);
		if (first == nullptr || first->orders == nullptr) continue;
		LineWaiting line;
		line.row = row;
		std::set<CargoType> cargoes;
		for (const Vehicle *u = first; u != nullptr; u = u->Next()) {
			if (u->cargo_cap == 0 || !IsValidCargoType(u->cargo_type)) continue;
			if (passengers_only && !IsCargoInClass(u->cargo_type, CargoClass::Passengers)) continue;
			cargoes.insert(u->cargo_type);
			line.capacity += u->cargo_cap;
		}
		if (cargoes.empty()) continue;

		/* The stops in order; one visited twice, as on the way back, is shown once and has two next stations. */
		std::vector<StationID> visits;
		for (const Order &o : first->orders->GetOrders()) {
			if (o.IsType(OT_GOTO_STATION) && Station::IsValidID(o.GetDestination().ToStationID())) visits.push_back(o.GetDestination().ToStationID());
		}
		std::map<StationID, std::set<StationID>> next;
		for (size_t i = 0; i < visits.size(); i++) {
			if (!next.contains(visits[i])) line.stops.push_back({visits[i]});
			next[visits[i]].insert(visits[(i + 1) % visits.size()]);
		}
		if (auto [it, added] = same.try_emplace({first->type, cargoes, next}, lines.size()); !added) {
			LineWaiting &other = lines[it->second];
			other.row.vehicles += row.vehicles;
			other.merged = true;
			continue;
		}

		for (LineStopWaiting &stop : line.stops) {
			lines_at[stop.station]++;
			const Station *st = Station::Get(stop.station);
			for (CargoType c : cargoes) {
				auto [it, added] = waiting.try_emplace({stop.station, c});
				if (added && st->goods[c].HasData()) {
					for (const auto &[to, packets] : *st->goods[c].GetData().cargo.Packets()) {
						for (const CargoPacket *p : packets) it->second[to] += p->Count();
					}
				}
				for (const auto &[to, count] : it->second) {
					if (to == StationID::Invalid() || next[stop.station].contains(to)) stop.waiting += count;
				}
			}
			line.waiting += stop.waiting;
		}
		lines.push_back(std::move(line));
	}
	for (LineWaiting &line : lines) {
		for (LineStopWaiting &stop : line.stops) stop.lines = lines_at[stop.station];
	}
	std::ranges::sort(lines, [](const LineWaiting &a, const LineWaiting &b) {
		if (a.waiting != b.waiting) return a.waiting > b.waiting;
		return a.row.first < b.row.first;
	});
	return lines;
}

/** The window: on the left the lines, the one with the most waiting first; on the right the stops of one of them. */
struct LineWaitingWindow : Window {
	std::vector<LineWaiting> lines{}; ///< The lines.
	std::vector<LineStopWaiting> stops{}; ///< The stops of the selected line.
	Scrollbar *lines_scroll = nullptr; ///< Scrollbar of the lines.
	Scrollbar *stops_scroll = nullptr; ///< Scrollbar of the stops.
	VehicleID selected = VehicleID::Invalid(); ///< First vehicle of the selected line.
	OrderListID selected_orders = OrderListID::Invalid(); ///< Orders of the selected line: they stay when its first vehicle is sold.
	bool passengers_only = true; ///< Count only passengers.

	LineWaitingWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->lines_scroll = this->GetScrollbar(WID_LW_LINES_SCROLLBAR);
		this->stops_scroll = this->GetScrollbar(WID_LW_STOPS_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->owner = static_cast<Owner>(window_number);
		this->Rebuild();
	}

	CompanyID Company() const { return static_cast<CompanyID>(this->window_number); }

	static int RowHeight() { return GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(8); }

	/** Count again. */
	void Rebuild()
	{
		this->lines = CollectLineWaiting(this->Company(), this->passengers_only);
		auto it = std::ranges::find_if(this->lines, [this](const LineWaiting &l) { return Vehicle::Get(l.row.first)->orders->index == this->selected_orders; });
		if (it == this->lines.end()) it = this->lines.begin();
		if (it == this->lines.end()) {
			this->selected = VehicleID::Invalid();
			this->selected_orders = OrderListID::Invalid();
			this->stops.clear();
		} else {
			this->selected = it->row.first;
			this->selected_orders = Vehicle::Get(it->row.first)->orders->index;
			this->stops = it->stops;
		}
		this->lines_scroll->SetCount(this->lines.size());
		this->stops_scroll->SetCount(this->stops.size());
		this->SetWidgetLoweredState(WID_LW_PASSENGERS, this->passengers_only);
		this->SetWidgetsDisabledState(this->Selected() == nullptr, WID_LW_VEHICLES, WID_LW_ORDERS);
		this->SetDirty();
	}

	/** The selected line, when it is still there. */
	const LineWaiting *Selected() const
	{
		auto it = std::ranges::find_if(this->lines, [this](const LineWaiting &l) { return l.row.first == this->selected; });
		return it != this->lines.end() && GetLineVehicle(it->row) != nullptr ? &*it : nullptr;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_LW_CAPTION) return GetString(STR_LINE_WAITING_CAPTION, this->Company());
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_LW_LINES:
			case WID_LW_STOPS:
				size.width = std::max<uint>(size.width, ScaleGUITrad(widget == WID_LW_LINES ? 330 : 290));
				size.height = RowHeight() * 10;
				fill.height = resize.height = RowHeight();
				break;

			case WID_LW_SUMMARY:
			case WID_LW_STOPS_TITLE:
				size.height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical();
				break;

			default: break;
		}
	}

	/**
	 * Colour for what waits: how many vehicles of the line would be needed to take it at once.
	 * @param waiting What waits.
	 * @param capacity What a vehicle takes.
	 * @return Green, orange or red.
	 */
	static PixelColour WaitingColour(uint waiting, uint capacity)
	{
		if (waiting > 2 * capacity) return PC_RED;
		if (waiting > capacity) return PC_ORANGE;
		return PC_GREEN;
	}

	/** Open the list of the vehicles of the selected line; with orders of their own, of all that stop at its first stop. */
	void ShowVehicles() const
	{
		const LineWaiting *line = this->Selected();
		if (line == nullptr) return;
		const Vehicle *v = Vehicle::Get(line->row.first);
		if (line->merged && !line->stops.empty()) {
			ShowVehicleListWindow(v->owner, v->type, line->stops.front().station);
		} else {
			ShowVehicleListWindow(v);
		}
	}

	/** Draw a bar with its number at the end of a row. */
	static void DrawBar(const Rect &row, uint waiting, uint most, uint capacity)
	{
		const int number = GetStringBoundingBox(GetString(STR_JUST_COMMA, 88888)).width;
		const int length = ScaleGUITrad(70);
		const Rect bar = row.WithWidth(length + number, true).WithWidth(length, false).Shrink(0, ScaleGUITrad(3));
		GfxFillRect(bar, PC_DARK_GREY);
		if (waiting > 0 && most > 0) GfxFillRect(bar.WithWidth(std::max<int>(1, static_cast<int>(static_cast<uint64_t>(bar.Width()) * waiting / most)), false), WaitingColour(waiting, capacity));
		DrawString(row.CentreToHeight(GetCharacterHeight(FontSize::Normal)), GetString(STR_JUST_COMMA, waiting), TextColour::Black, AlignmentH::End);
	}

	/** The part of a row before the bar. */
	static Rect TextPart(const Rect &row)
	{
		return row.Indent(ScaleGUITrad(76) + GetStringBoundingBox(GetString(STR_JUST_COMMA, 88888)).width, true).CentreToHeight(GetCharacterHeight(FontSize::Normal));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_LW_SUMMARY: {
				const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				if (this->lines.empty()) {
					DrawString(ir, STR_LINE_WAITING_NONE, TextColour::Black);
				} else if (const LineWaiting &l = this->lines.front(); l.waiting == 0) {
					DrawString(ir, STR_LINE_WAITING_NOBODY, TextColour::Black);
				} else if (GetLineVehicle(l.row) != nullptr) {
					DrawString(ir, GetString(STR_LINE_WAITING_MOST, l.row.first, GetLineRouteText(l.row), l.waiting), TextColour::Black);
				}
				break;
			}

			case WID_LW_STOPS_TITLE: {
				const LineWaiting *line = this->Selected();
				if (line != nullptr) DrawString(r.Shrink(WidgetDimensions::scaled.framerect), GetString(STR_LINE_WAITING_STOPS_TITLE, line->row.first, line->row.vehicles, line->capacity), TextColour::Black);
				break;
			}

			case WID_LW_LINES: {
				Rect row = r.WithHeight(RowHeight());
				const uint most = this->lines.empty() ? 0 : this->lines.front().waiting;
				const auto [first, last] = this->lines_scroll->GetVisibleRangeIterators(this->lines);
				for (auto it = first; it != last; ++it, row = row.Translate(0, RowHeight())) {
					if (GetLineVehicle(it->row) == nullptr) continue;
					const bool is_selected = it->row.first == this->selected;
					if (is_selected) GfxFillRect(row.Shrink(WidgetDimensions::scaled.bevel), PC_GREY);
					const Rect ir = row.Shrink(WidgetDimensions::scaled.framerect.left, 0);
					DrawString(TextPart(ir), GetString(STR_LINE_WAITING_LINE, it->row.first, GetLineRouteText(it->row)), is_selected ? TextColour::White : TextColour::Black);
					DrawBar(ir, it->waiting, most, it->capacity * it->row.vehicles);
				}
				break;
			}

			case WID_LW_STOPS: {
				const LineWaiting *line = this->Selected();
				if (line == nullptr) break;
				Rect row = r.WithHeight(RowHeight());
				uint most = 0;
				for (const LineStopWaiting &s : this->stops) most = std::max(most, s.waiting);
				const int x = r.left + ScaleGUITrad(12);
				const int radius = ScaleGUITrad(4);
				const auto [first, last] = this->stops_scroll->GetVisibleRangeIterators(this->stops);
				for (auto it = first; it != last; ++it, row = row.Translate(0, RowHeight())) {
					/* The stops hang on the line, as on the map inside a bus. */
					const int y = row.top + RowHeight() / 2;
					GfxFillRect(x - ScaleGUITrad(1), it == this->stops.begin() ? y : row.top, x + ScaleGUITrad(1), it + 1 == this->stops.end() ? y : row.bottom, PC_DARK_BLUE);
					GfxFillRect(x - radius, y - radius, x + radius, y + radius, PC_DARK_BLUE);
					GfxFillRect(x - radius / 2, y - radius / 2, x + radius / 2, y + radius / 2, PC_WHITE);
					if (!Station::IsValidID(it->station)) continue;
					const Rect ir = row.Shrink(WidgetDimensions::scaled.framerect.left, 0);
					DrawString(TextPart(ir).Indent(ScaleGUITrad(20), false), it->lines > 1 ? GetString(STR_LINE_WAITING_STOP_SHARED, it->station, it->lines) : GetString(STR_LINE_WAITING_STOP, it->station), TextColour::Black);
					DrawBar(ir, it->waiting, most, line->capacity);
				}
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_LW_LINES: {
				auto it = this->lines_scroll->GetScrolledItemFromWidget(this->lines, pt.y, this, WID_LW_LINES, 0, RowHeight());
				if (it == this->lines.end()) return;
				const Vehicle *v = GetLineVehicle(it->row);
				if (v == nullptr) return;
				this->selected_orders = v->orders->index;
				this->stops_scroll->SetPosition(0);
				this->Rebuild();
				if (click_count > 1) this->ShowVehicles();
				break;
			}

			case WID_LW_STOPS: {
				auto it = this->stops_scroll->GetScrolledItemFromWidget(this->stops, pt.y, this, WID_LW_STOPS, 0, RowHeight());
				if (it == this->stops.end()) return;
				const Station *st = Station::GetIfValid(it->station);
				if (st == nullptr) return;
				if (GetTileLayer(st->xy) != _view_layer) SetViewLayer(GetTileLayer(st->xy));
				ScrollMainWindowToTile(st->xy);
				if (click_count > 1) ShowStationViewWindow(st->index);
				break;
			}

			case WID_LW_PASSENGERS:
				this->passengers_only = !this->passengers_only;
				this->Rebuild();
				break;

			case WID_LW_VEHICLES:
				this->ShowVehicles();
				break;

			case WID_LW_ORDERS:
				if (const LineWaiting *line = this->Selected(); line != nullptr) ShowOrdersWindow(Vehicle::Get(line->row.first));
				break;

			case WID_LW_OPTIONS:
				ShowLinesWindow(this->Company());
				break;

			default: break;
		}
	}

	void OnResize() override
	{
		this->lines_scroll->SetCapacityFromWidget(this, WID_LW_LINES);
		this->stops_scroll->SetCapacityFromWidget(this, WID_LW_STOPS);
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** People come and go all the time. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(2), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_line_waiting_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_LW_CAPTION), SetStringTip(STR_LINE_WAITING_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_PANEL, Colours::Grey, WID_LW_SUMMARY), SetFill(1, 0), SetResize(1, 0), EndContainer(),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_PANEL, Colours::Grey, WID_LW_LINES), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_LW_LINES_SCROLLBAR), SetToolTip(STR_LINE_WAITING_LINES_TOOLTIP), EndContainer(),
				NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LW_LINES_SCROLLBAR),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_PANEL, Colours::Grey, WID_LW_STOPS_TITLE), SetFill(1, 0), SetResize(1, 0), EndContainer(),
			NWidget(NWID_HORIZONTAL),
				NWidget(WWT_PANEL, Colours::Grey, WID_LW_STOPS), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_LW_STOPS_SCROLLBAR), SetToolTip(STR_LINE_WAITING_STOPS_TOOLTIP), EndContainer(),
				NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LW_STOPS_SCROLLBAR),
			EndContainer(),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_LW_PASSENGERS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINE_WAITING_PASSENGERS, STR_LINE_WAITING_PASSENGERS_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LW_VEHICLES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_VEHICLES, STR_LINES_VEHICLES_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LW_ORDERS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_ORDERS, STR_LINES_ORDERS_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LW_OPTIONS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINE_WAITING_OPTIONS, STR_LINE_WAITING_OPTIONS_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _line_waiting_desc(
	WindowPosition::Automatic, "line_waiting", 700, 300,
	WindowClass::LineWaiting, WindowClass::None,
	{},
	_nested_line_waiting_widgets
);

/**
 * Show what waits for each line of a company.
 * @param company The company.
 */
void ShowLineWaitingWindow(CompanyID company)
{
	if (!Company::IsValidID(company)) return;
	AllocateWindowDescFront<LineWaitingWindow>(_line_waiting_desc, company);
}
