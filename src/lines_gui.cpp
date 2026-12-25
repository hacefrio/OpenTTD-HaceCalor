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
#include "cargotype.h"
#include "road_toll.h"
#include "news_func.h"
#include "vehicle_func.h"
#include "timer/timer_game_economy.h"
#include "game_stats.h"

#include "widgets/lines_widget.h"

#include "table/strings.h"

#include "gameplay_cmd.h"
#include "textbuf_gui.h"
#include "core/string_consumer.hpp"

#include "safeguards.h"

/**
 * Collect the lines of a company: each order list with vehicles of the company.
 * @param company The company.
 * @return The lines, in no particular order.
 */
std::vector<LineRow> CollectLines(CompanyID company)
{
	std::vector<LineRow> rows;
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *v = ol->GetFirstSharedVehicle();
		if (v == nullptr || v->owner != company || !v->IsPrimaryVehicle()) continue;
		LineRow row{};
		row.first = v->index;
		row.vehicles = ol->GetNumVehicles();
		for (const Vehicle *u = v; u != nullptr; u = u->NextShared()) {
			row.profit_last_year += u->GetDisplayProfitLastYear();
			row.profit_this_year += u->GetDisplayProfitThisYear();
			if (u->profit_last_year < 0) row.losing++;
		}
		row.delivered = ol->delivered_last_month;
		row.spread = ol->spread;
		row.auto_add = ol->auto_add;
		row.auto_added = ol->auto_added;
		row.target_interval = ol->target_interval;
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
		rows.push_back(row);
	}
	return rows;
}

/**
 * The stations a line goes between, as text.
 * @param row The line.
 * @return The text.
 */
std::string GetLineRouteText(const LineRow &row)
{
	if (row.from == StationID::Invalid()) return GetString(STR_LINES_NO_STATION);
	if (row.to == StationID::Invalid()) return GetString(STR_LINES_ONE_STATION, row.from);
	return GetString(STR_LINES_ROUTE, row.from, row.to, row.stations);
}

/**
 * The first vehicle of a line, when it is still there. A list of lines can be a moment old, and the number of
 * a sold vehicle is used again, also by things that are no vehicles of a company, like smoke.
 * @param row The line.
 * @return The vehicle, which has orders, or \c nullptr when the line is gone.
 */
const Vehicle *GetLineVehicle(const LineRow &row)
{
	const Vehicle *v = Vehicle::GetIfValid(row.first);
	return v != nullptr && v->IsPrimaryVehicle() && v->orders != nullptr ? v : nullptr;
}

/** The window listing the lines of a company: vehicles with shared orders, or a vehicle alone with its orders. */
struct LinesWindow : Window {
	std::vector<LineRow> rows{};
	Scrollbar *vscroll = nullptr;
	int selected = -1;
	VehicleID query_vehicle = VehicleID::Invalid(); ///< The line whose frequency is asked.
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
		this->rows = CollectLines(this->Company());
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
		const LineRow &row = this->rows[this->selected];
		return GetLineVehicle(row) != nullptr ? &row : nullptr;
	}

	void UpdateButtons()
	{
		const LineRow *row = this->Selected();
		const bool mine = row != nullptr && this->Company() == _local_company;
		this->SetWidgetsDisabledState(!mine, WID_LN_SPREAD, WID_LN_AUTO_ADD, WID_LN_FREQUENCY);
		this->SetWidgetLoweredState(WID_LN_FREQUENCY, row != nullptr && row->target_interval > 0);
		this->SetWidgetsDisabledState(row == nullptr, WID_LN_VEHICLES, WID_LN_ORDERS, WID_LN_GRAPH);
		this->SetWidgetLoweredState(WID_LN_SPREAD, row != nullptr && row->spread);
		this->SetWidgetLoweredState(WID_LN_AUTO_ADD, row != nullptr && row->auto_add);
	}

	std::string RowText(const LineRow &row) const
	{
		const std::string route = GetLineRouteText(row);
		std::string flags;
		if (row.spread) flags += GetString(STR_LINES_FLAG_SPREAD);
		if (row.auto_add) flags += GetString(STR_LINES_FLAG_AUTO_ADD);
		if (row.target_interval > 0) flags += GetString(STR_LINES_FLAG_FREQUENCY, row.target_interval);
		if (const Vehicle *v = GetLineVehicle(row); v != nullptr && std::ranges::any_of(v->orders->GetOrders(), &Order::HasDepartures)) flags += GetString(STR_LINES_FLAG_DEPARTURES);
		if (const Vehicle *v = GetLineVehicle(row); v != nullptr && v->orders->fare > 0) flags += GetString(STR_LINES_FLAG_FARE, v->orders->fare);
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
				size.height = GetCharacterHeight(FontSize::Normal) * 4 + WidgetDimensions::scaled.framerect.Vertical();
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
				ir.top = DrawStringMultiLine(ir, GetString(STR_LINES_INFO_PROFIT, row->profit_this_year, row->profit_last_year, row->delivered, GetLineLoadLastMonth(v->orders->index)), TextColour::Black);
				StringID spread;
				if (row->vehicles < 2) {
					spread = STR_LINES_INFO_SPREAD_ONE;
				} else if (interval <= 0) {
					spread = STR_LINES_INFO_SPREAD_UNKNOWN;
				} else {
					spread = STR_LINES_INFO_SPREAD;
				}
				ir.top = DrawStringMultiLine(ir, GetString(spread, interval / Ticks::DAY_TICKS, row->vehicles), TextColour::Black);
				ir.top = DrawStringMultiLine(ir, GetString(row->auto_add ? STR_LINES_INFO_AUTO_ADD_ON : STR_LINES_INFO_AUTO_ADD_OFF, row->auto_added, LINE_AUTO_ADD_MAX, LINE_AUTO_ADD_WAITING), TextColour::Black);
				if (row->target_interval == 0) {
					DrawStringMultiLine(ir, STR_LINES_INFO_FREQUENCY_OFF, TextColour::Black);
				} else {
					const uint target = GetLineTargetVehicles(v->orders);
					if (target == 0) {
						DrawStringMultiLine(ir, GetString(STR_LINES_INFO_FREQUENCY_UNKNOWN, row->target_interval), TextColour::Black);
					} else {
						DrawStringMultiLine(ir, GetString(STR_LINES_INFO_FREQUENCY_ON, row->target_interval, target, row->vehicles), TextColour::Black);
					}
				}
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
				if (const Vehicle *v = GetLineVehicle(*it); click_count > 1 && v != nullptr) ShowVehicleListWindow(v);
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

			case WID_LN_FREQUENCY:
				if (row != nullptr) {
					this->query_vehicle = row->first;
					ShowQueryString(GetString(STR_JUST_INT, row->target_interval), STR_LINES_FREQUENCY_QUERY, 4, this, CS_NUMERAL, QueryStringFlag::EnableDefault);
				}
				break;

			case WID_LN_VEHICLES:
				if (row != nullptr) ShowVehicleListWindow(Vehicle::Get(row->first));
				break;

			case WID_LN_GRAPH:
				if (row != nullptr) ShowLineProfitGraph(Vehicle::Get(row->first)->orders->index);
				break;

			case WID_LN_WAITING:
				ShowLineWaitingWindow(this->Company());
				break;

			case WID_LN_ORDERS:
				if (row != nullptr) ShowOrdersWindow(Vehicle::Get(row->first));
				break;

			default: break;
		}
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value() || this->query_vehicle == VehicleID::Invalid()) return;
		const uint days = str->empty() ? 0 : ParseInteger<uint>(*str).value_or(0);
		Command<Commands::SetLineTargetInterval>::Post(STR_ERROR_CAN_T_CHANGE_LINE, this->query_vehicle, static_cast<uint16_t>(std::min<uint>(days, LINE_TARGET_MAX_DAYS)));
		this->query_vehicle = VehicleID::Invalid();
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
			NWidget(WWT_TEXTBTN, Colours::Grey, WID_LN_FREQUENCY), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_FREQUENCY, STR_LINES_FREQUENCY_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_VEHICLES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_VEHICLES, STR_LINES_VEHICLES_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_ORDERS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_ORDERS, STR_LINES_ORDERS_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_WAITING), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_WAITING, STR_LINES_WAITING_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_LN_GRAPH), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_LINES_GRAPH, STR_LINES_GRAPH_TOOLTIP),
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

/**
 * What a company did last year: money, vehicles, cargo and its lines.
 * @param company The company.
 * @return The report.
 */
AnnualReport MakeAnnualReport(CompanyID company)
{
	AnnualReport report;
	const Company *c = Company::GetIfValid(company);
	if (c == nullptr) return report;

	/* Costs are positive and income negative in the expenses. */
	for (const Money &m : c->yearly_expenses[1]) report.result -= m;

	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->owner != company || !v->IsPrimaryVehicle()) continue;
		report.vehicles++;
		report.vehicle_profit += v->GetDisplayProfitLastYear();
		if (v->economy_age > VEHICLE_PROFIT_MIN_AGE && v->profit_last_year < 0) report.losing++;
	}

	/* The last four full quarters. */
	const uint quarters = std::min<uint>(4, c->num_valid_stat_ent);
	for (uint q = 0; q < quarters; q++) {
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			const uint amount = c->old_economy[q].delivered_cargo[cs->Index()];
			if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) {
				report.passengers += amount;
			} else {
				report.other_cargo += amount;
			}
		}
	}

	for (const auto &[tile, tb] : _toll_booths) {
		if (tb.owner == company) report.tolls += tb.vehicle_income_last_year + tb.car_income_last_year;
	}
	report.track_fees = c->track_fees_last_year;
	report.station_fees = -c->yearly_expenses[1][ExpensesType::StationFeeRevenue];

	report.lines = CollectLines(company);
	std::ranges::sort(report.lines, [](const LineRow &a, const LineRow &b) {
		if (a.profit_last_year != b.profit_last_year) return a.profit_last_year > b.profit_last_year;
		return a.first < b.first;
	});
	return report;
}

/** The annual report of a company: last year in a few lines, its best and worst lines, and advice. */
struct AnnualReportWindow : Window {
	std::vector<std::pair<std::string, TextColour>> text{};
	uint text_lines = 17; ///< Lines the report has room for.

	AnnualReportWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
		this->owner = static_cast<Owner>(window_number);
		this->Rebuild();
	}

	CompanyID Company() const { return static_cast<CompanyID>(this->window_number); }

	/** Up to three lines of the report, as text. */
	void AddLines(auto first, auto last)
	{
		uint count = 0;
		for (auto it = first; it != last && count < 3; ++it, ++count) {
			this->text.emplace_back(GetString(STR_REPORT_LINE, it->first, GetLineRouteText(*it), it->vehicles, it->profit_last_year), it->profit_last_year < 0 ? TextColour::Red : TextColour::Black);
		}
	}

	void Rebuild()
	{
		const AnnualReport r = MakeAnnualReport(this->Company());
		this->text.clear();
		this->text.emplace_back(GetString(STR_REPORT_RESULT, r.result), r.result < 0 ? TextColour::Red : TextColour::Black);
		this->text.emplace_back(GetString(STR_REPORT_VEHICLES, r.vehicles, r.vehicle_profit, r.losing), TextColour::Black);
		this->text.emplace_back(GetString(STR_REPORT_CARGO, r.passengers, r.other_cargo), TextColour::Black);
		this->text.emplace_back(GetString(STR_REPORT_TOLLS, r.tolls, r.track_fees, r.station_fees), TextColour::Black);
		this->text.emplace_back(std::string{}, TextColour::Black);

		this->text.emplace_back(GetString(STR_REPORT_BEST), TextColour::Black);
		if (r.lines.empty()) {
			this->text.emplace_back(GetString(STR_REPORT_NO_LINES), TextColour::Black);
		} else {
			this->AddLines(r.lines.begin(), r.lines.end());
		}
		if (r.lines.size() > 3) {
			this->text.emplace_back(GetString(STR_REPORT_WORST), TextColour::Black);
			const size_t worst = std::min<size_t>(3, r.lines.size() - 3);
			this->AddLines(r.lines.rbegin(), r.lines.rbegin() + static_cast<std::ptrdiff_t>(worst));
		}
		this->text.emplace_back(std::string{}, TextColour::Black);

		this->text.emplace_back(GetString(STR_REPORT_ADVICE), TextColour::Black);
		uint advice = 0;
		for (auto it = r.lines.rbegin(); it != r.lines.rend() && advice < 2; ++it) {
			if (it->profit_last_year >= 0) break;
			this->text.emplace_back(GetString(STR_REPORT_ADVICE_LOSING, it->first, -it->profit_last_year), TextColour::Orange);
			advice++;
		}
		for (const LineRow &row : r.lines) {
			if (advice >= 4) break;
			const Vehicle *v = Vehicle::Get(row.first);
			if (!row.auto_add && row.profit_last_year > 0 && LineNeedsVehicle(v->orders)) {
				this->text.emplace_back(GetString(STR_REPORT_ADVICE_AUTO_ADD, row.first), TextColour::Orange);
				advice++;
			} else if (!row.spread && row.vehicles >= 3) {
				this->text.emplace_back(GetString(STR_REPORT_ADVICE_SPREAD, row.first, row.vehicles), TextColour::Orange);
				advice++;
			}
		}
		if (advice == 0) this->text.emplace_back(GetString(r.lines.empty() ? STR_REPORT_ADVICE_NO_LINES : STR_REPORT_ADVICE_NONE), TextColour::Green);
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_AR_CAPTION) return GetString(STR_REPORT_CAPTION, this->Company(), TimerGameEconomy::year - 1);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_AR_REPORT) return;
		size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) * this->text_lines + WidgetDimensions::scaled.framerect.Vertical());
		size.width = std::max<uint>(size.width, ScaleGUITrad(520));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_AR_REPORT) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		for (const auto &[line, colour] : this->text) {
			if (ir.top + GetCharacterHeight(FontSize::Normal) > ir.bottom + 1) break;
			if (!line.empty()) DrawString(ir, line, colour);
			ir.top += GetCharacterHeight(FontSize::Normal);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_AR_LINES) ShowLinesWindow(this->Company());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->Rebuild();
	}

	/** Lines come and go; rebuild the report now and then. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(5), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_annual_report_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_AR_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_AR_REPORT), SetFill(1, 1), SetResize(1, 1), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_AR_LINES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_REPORT_SHOW_LINES, STR_REPORT_SHOW_LINES_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _annual_report_desc(
	WindowPosition::Automatic, "annual_report", 540, 280,
	WindowClass::AnnualReport, WindowClass::None,
	{},
	_nested_annual_report_widgets
);

/**
 * Show the annual report of a company.
 * @param company The company.
 */
void ShowAnnualReport(CompanyID company)
{
	if (!Company::IsValidID(company)) return;
	AllocateWindowDescFront<AnnualReportWindow>(_annual_report_desc, company);
}

/** On the second day of the year, when all of last year is counted, tell the player how the year went. */
static const IntervalTimer<TimerGameEconomy> _annual_report_daily({TimerGameEconomy::Trigger::Day, TimerGameEconomy::Priority::None}, [](auto)
{
	if (TimerGameEconomy::month != 0 || TimerGameEconomy::ConvertDateToYMD(TimerGameEconomy::date).day != 2) return;
	InvalidateWindowClassesData(WindowClass::AnnualReport);
	if (!Company::IsValidID(_local_company)) return;

	const AnnualReport r = MakeAnnualReport(_local_company);
	if (r.vehicles == 0) return;
	if (r.lines.empty()) {
		AddNewsItem(GetEncodedString(STR_NEWS_ANNUAL_REPORT_NO_LINES, TimerGameEconomy::year - 1, _local_company, r.result, r.passengers),
				NewsType::CompanyInfo, NewsStyle::Normal, {});
	} else {
		const LineRow &best = r.lines.front();
		AddNewsItem(GetEncodedString(STR_NEWS_ANNUAL_REPORT, TimerGameEconomy::year - 1, _local_company, r.result, r.passengers, best.first, best.profit_last_year),
				NewsType::CompanyInfo, NewsStyle::Normal, {}, best.first);
	}
});
