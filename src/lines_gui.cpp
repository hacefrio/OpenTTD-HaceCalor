/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file lines_gui.cpp The window listing the lines of a company. */

#include "stdafx.h"
#include "lines.h"
#include "order_base.h"
#include "network/network_type.h"
#include "order_cmd.h"
#include "vehicle_base.h"
#include "vehicle_gui.h"
#include "station_base.h"
#include "company_func.h"
#include "company_base.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "command_func.h"
#include "gfx_func.h"
#include "zoom_func.h"
#include "gui.h"
#include "strings_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "core/geometry_func.hpp"

#include "widgets/lines_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** One line in the list. */
struct LineRow {
	VehicleID first; ///< First vehicle of the line.
	uint vehicles; ///< Number of vehicles.
	Money profit_last_year; ///< Profit of all vehicles last year.
	Money profit_this_year; ///< Profit of all vehicles this year.
	uint32_t delivered; ///< Cargo moved last month.
	bool spread; ///< Vehicles kept at an even distance.
	bool auto_add; ///< Vehicles added automatically.
	uint16_t auto_added; ///< Vehicles added automatically so far.
	StationID from; ///< First station of the line.
	StationID to; ///< Last station of the line that is not the first one.
	uint stations; ///< Number of station orders.
};

/** The window listing the lines of a company: vehicles with shared orders, or a vehicle alone with its orders. */
struct LinesWindow : Window {
	std::vector<LineRow> rows{};
	Scrollbar *vscroll = nullptr;
	int selected = -1;
	uint line_height = 0;

	LinesWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_LN_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->owner = static_cast<Owner>(window_number);
		this->BuildRows();
	}

	CompanyID Company() const { return static_cast<CompanyID>(this->window_number); }

	void BuildRows()
	{
		VehicleID keep = (this->selected >= 0 && this->selected < static_cast<int>(this->rows.size())) ? this->rows[this->selected].first : VehicleID::Invalid();
		this->rows.clear();
		for (const OrderList *ol : OrderList::Iterate()) {
			const Vehicle *v = ol->GetFirstSharedVehicle();
			if (v == nullptr || v->owner != this->Company() || !v->IsPrimaryVehicle()) continue;
			LineRow row{};
			row.first = v->index;
			row.vehicles = ol->GetNumVehicles();
			for (const Vehicle *u = v; u != nullptr; u = u->NextShared()) {
				row.profit_last_year += u->profit_last_year;
				row.profit_this_year += u->profit_this_year;
			}
			row.delivered = ol->delivered_last_month;
			row.spread = ol->spread;
			row.auto_add = ol->auto_add;
			row.auto_added = ol->auto_added;
			row.from = StationID::Invalid();
			row.to = StationID::Invalid();
			for (VehicleOrderID i = 0; i < ol->GetNumOrders(); i++) {
				const Order *o = ol->GetOrderAt(i);
				if (!o->IsType(OT_GOTO_STATION)) continue;
				const StationID st = o->GetDestination().ToStationID();
				row.stations++;
				if (row.from == StationID::Invalid()) {
					row.from = st;
				} else if (st != row.from) {
					row.to = st;
				}
			}
			this->rows.push_back(row);
		}
		std::ranges::sort(this->rows, [](const LineRow &a, const LineRow &b) {
			const Vehicle *va = Vehicle::Get(a.first);
			const Vehicle *vb = Vehicle::Get(b.first);
			if (va->type != vb->type) return va->type < vb->type;
			return va->unitnumber < vb->unitnumber;
		});
		this->selected = -1;
		for (size_t i = 0; i < this->rows.size(); i++) {
			if (this->rows[i].first == keep) this->selected = static_cast<int>(i);
		}
		this->vscroll->SetCount(this->rows.size());
		this->UpdateButtons();
		this->SetDirty();
	}

	const LineRow *Selected() const
	{
		if (this->selected < 0 || this->selected >= static_cast<int>(this->rows.size())) return nullptr;
		return &this->rows[this->selected];
	}

	void UpdateButtons()
	{
		const LineRow *row = this->Selected();
		const bool mine = row != nullptr && this->Company() == _local_company;
		this->SetWidgetsDisabledState(!mine, WID_LN_SPREAD, WID_LN_AUTO_ADD);
		this->SetWidgetsDisabledState(row == nullptr, WID_LN_VEHICLES, WID_LN_ORDERS);
		this->SetWidgetLoweredState(WID_LN_SPREAD, row != nullptr && row->spread);
		this->SetWidgetLoweredState(WID_LN_AUTO_ADD, row != nullptr && row->auto_add);
	}

	std::string RowText(const LineRow &row) const
	{
		std::string route;
		if (row.from == StationID::Invalid()) {
			route = GetString(STR_LINES_NO_STATION);
		} else if (row.to == StationID::Invalid()) {
			route = GetString(STR_LINES_ONE_STATION, row.from);
		} else {
			route = GetString(STR_LINES_ROUTE, row.from, row.to, row.stations);
		}
		std::string flags;
		if (row.spread) flags += GetString(STR_LINES_FLAG_SPREAD);
		if (row.auto_add) flags += GetString(STR_LINES_FLAG_AUTO_ADD);
		return GetString(STR_LINES_ROW, row.first, route, row.vehicles, row.delivered, row.profit_last_year, flags);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_LN_CAPTION) return GetString(STR_LINES_CAPTION, this->Company(), this->rows.size());
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_LN_LIST:
				this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				resize.height = this->line_height;
				fill.height = this->line_height;
				size.height = this->line_height * 10;
				size.width = std::max<uint>(size.width, ScaleGUITrad(560));
				break;

			case WID_LN_INFO:
				size.height = GetCharacterHeight(FontSize::Normal) * 3 + WidgetDimensions::scaled.framerect.Vertical();
				break;

			default: break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_LN_LIST: {
				Rect line = r.WithHeight(this->line_height);
				const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
				for (auto it = first; it != last; ++it) {
					const int index = static_cast<int>(std::distance(this->rows.begin(), it));
					if (index == this->selected) GfxFillRect(line.Shrink(WidgetDimensions::scaled.bevel), PC_DARK_GREY);
					DrawString(line.Shrink(WidgetDimensions::scaled.matrix), this->RowText(*it), index == this->selected ? TextColour::White : TextColour::Black);
					line = line.Translate(0, this->line_height);
				}
				if (this->rows.empty()) DrawString(r.Shrink(WidgetDimensions::scaled.matrix), STR_LINES_NONE, TextColour::Black);
				break;
			}

			case WID_LN_INFO: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				const LineRow *row = this->Selected();
				if (row == nullptr) {
					DrawStringMultiLine(ir, STR_LINES_INFO_NONE, TextColour::Black);
					break;
				}
				const Vehicle *v = Vehicle::Get(row->first);
				const TimerGameTick::Ticks interval = GetLineInterval(v->orders);
				ir.top = DrawStringMultiLine(ir, GetString(STR_LINES_INFO_PROFIT, row->profit_this_year, row->profit_last_year, row->delivered), TextColour::Black);
				StringID spread;
				if (row->vehicles < 2) {
					spread = STR_LINES_INFO_SPREAD_ONE;
				} else if (interval <= 0) {
					spread = STR_LINES_INFO_SPREAD_UNKNOWN;
				} else {
					spread = STR_LINES_INFO_SPREAD;
				}
				ir.top = DrawStringMultiLine(ir, GetString(spread, interval / Ticks::DAY_TICKS, row->vehicles), TextColour::Black);
				DrawStringMultiLine(ir, GetString(row->auto_add ? STR_LINES_INFO_AUTO_ADD_ON : STR_LINES_INFO_AUTO_ADD_OFF, row->auto_added, LINE_AUTO_ADD_MAX, LINE_AUTO_ADD_WAITING), TextColour::Black);
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		const LineRow *row = this->Selected();
		switch (widget) {
			case WID_LN_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_LN_LIST);
				if (it == this->rows.end()) return;
				this->selected = static_cast<int>(std::distance(this->rows.begin(), it));
				if (click_count > 1) ShowVehicleListWindow(Vehicle::Get(it->first));
				this->UpdateButtons();
				this->SetDirty();
				break;
			}

			case WID_LN_SPREAD:
				if (row != nullptr) Command<Commands::SetLineOptions>::Post(STR_ERROR_CAN_T_CHANGE_LINE, row->first, !row->spread, row->auto_add);
				break;

			case WID_LN_AUTO_ADD:
				if (row != nullptr) Command<Commands::SetLineOptions>::Post(STR_ERROR_CAN_T_CHANGE_LINE, row->first, row->spread, !row->auto_add);
				break;

			case WID_LN_VEHICLES:
				if (row != nullptr) ShowVehicleListWindow(Vehicle::Get(row->first));
				break;

			case WID_LN_ORDERS:
				if (row != nullptr) ShowOrdersWindow(Vehicle::Get(row->first));
				break;

			default: break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_LN_LIST);
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->BuildRows();
	}

	/** Profits change all the time; rebuild the list now and then. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		this->BuildRows();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_lines_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_LN_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Grey, WID_LN_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_LN_SCROLLBAR), SetToolTip(STR_LINES_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_LN_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_LN_INFO), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_LN_SPREAD), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_SPREAD, STR_LINES_SPREAD_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_LN_AUTO_ADD), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_AUTO_ADD, STR_LINES_AUTO_ADD_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_VEHICLES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_VEHICLES, STR_LINES_VEHICLES_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_ORDERS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_ORDERS, STR_LINES_ORDERS_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _lines_desc(
	WindowPosition::Automatic, "lines_list", 600, 300,
	WindowClass::Lines, WindowClass::None,
	{},
	_nested_lines_widgets
);

/**
 * Show the lines of a company.
 * @param company The company.
 */
void ShowLinesWindow(CompanyID company)
{
	if (!Company::IsValidID(company)) return;
	AllocateWindowDescFront<LinesWindow>(_lines_desc, company);
}
