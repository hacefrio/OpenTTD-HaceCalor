/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file concessions_gui.cpp Window of the works that earn money from other companies. */

#include "stdafx.h"
#include "command_func.h"
#include "company_base.h"
#include "company_gui.h"
#include "concessions.h"
#include "gameplay_cmd.h"
#include "gfx_func.h"
#include "gui.h"
#include "rail_sharing.h"
#include "road_toll.h"
#include "road_cmd.h"
#include "station_base.h"
#include "station_func.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "town.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/concessions_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** The works of a company that others pay for. */
struct ConcessionsWindow : Window {
	std::vector<ConcessionRow> rows{}; ///< The works.
	std::vector<std::string> summary{}; ///< Lines above the list.
	Scrollbar *vscroll = nullptr;
	int selected = 0;
	int line_height = 0;

	ConcessionsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_CO_SCROLLBAR);
		this->FinishInitNested(number);
		this->owner = CompanyID(number);
		this->BuildRows();
	}

	void BuildRows()
	{
		const CompanyID company = CompanyID(this->window_number);
		const Company *c = Company::GetIfValid(company);
		if (c == nullptr) return;
		const ConcessionRow keep = this->Selected() != nullptr ? *this->Selected() : ConcessionRow{};
		const bool any = this->Selected() != nullptr;
		this->rows = CollectConcessions(company);
		this->selected = 0;
		for (size_t i = 0; any && i < this->rows.size(); i++) {
			const ConcessionRow &r = this->rows[i];
			if (r.kind == keep.kind && r.tile == keep.tile && r.station == keep.station) this->selected = static_cast<int>(i);
		}

		/* The totals. */
		auto total = [&](uint year, std::initializer_list<ExpensesType> types) {
			Money sum = 0;
			for (ExpensesType et : types) sum += c->yearly_expenses[year][et];
			return sum;
		};
		static constexpr auto REVENUE = {ExpensesType::TollRevenue, ExpensesType::TrackFeeRevenue, ExpensesType::StationFeeRevenue};
		static constexpr auto COSTS = {ExpensesType::TollCosts, ExpensesType::TrackFeeCosts, ExpensesType::StationFeeCosts};
		this->summary.clear();
		this->summary.push_back(GetString(STR_CONCESSIONS_EARNED, -total(0, REVENUE), -total(1, REVENUE)));
		this->summary.push_back(GetString(STR_CONCESSIONS_EARNED_KINDS, -total(0, {ExpensesType::TollRevenue}), -total(0, {ExpensesType::TrackFeeRevenue}), -total(0, {ExpensesType::StationFeeRevenue})));
		this->summary.push_back(GetString(STR_CONCESSIONS_PAID, total(0, COSTS), total(1, COSTS)));
		std::vector<std::pair<Money, CompanyID>> payers;
		for (const auto &[companies, a] : _infra_accounts) {
			if (companies.first == company && Company::IsValidID(companies.second)) payers.emplace_back(a.this_year + a.last_year, companies.second);
		}
		std::ranges::stable_sort(payers, std::greater{}, [](const auto &p) { return p.first; });
		if (payers.empty()) {
			this->summary.push_back(GetString(STR_CONCESSIONS_NO_CLIENTS));
		} else {
			std::string text;
			for (size_t i = 0; i < std::min<size_t>(3, payers.size()); i++) {
				const InfraAccount &a = _infra_accounts[{company, payers[i].second}];
				if (!text.empty()) text += ", ";
				text += GetString(STR_CONCESSIONS_CLIENT, payers[i].second, a.this_year + a.last_year);
			}
			this->summary.push_back(GetString(STR_CONCESSIONS_CLIENTS, text));
		}

		this->vscroll->SetCount(this->rows.size());
		this->UpdateButtons();
		this->SetDirty();
	}

	const ConcessionRow *Selected() const
	{
		return this->selected >= 0 && this->selected < static_cast<int>(this->rows.size()) ? &this->rows[this->selected] : nullptr;
	}

	static uint8_t MaxLevel(const ConcessionRow &r)
	{
		return r.kind == InfraKind::Track ? TRACK_FEE_MAX_LEVEL : r.kind == InfraKind::Toll ? TOLL_MAX_LEVEL : STATION_FEE_MAX_LEVEL;
	}

	void UpdateButtons()
	{
		const ConcessionRow *row = this->Selected();
		const bool mine = row != nullptr && this->window_number == _local_company;
		this->SetWidgetDisabledState(WID_CO_DOWN, !mine || row->level == 0);
		this->SetWidgetDisabledState(WID_CO_UP, !mine || row->level >= MaxLevel(*row));
		this->SetWidgetDisabledState(WID_CO_NORMAL, !mine);
		this->SetWidgetDisabledState(WID_CO_GOTO, row == nullptr || row->kind == InfraKind::Track);
		this->SetWidgetDisabledState(WID_CO_OPEN, row == nullptr);
	}

	/**
	 * Change the fee of a work. At a toll booth, that of everybody moves together.
	 * @param row The work.
	 * @param step How much, in tenths of the normal fee; 0 for the normal fee.
	 */
	void Change(const ConcessionRow &row, int step)
	{
		auto changed = [&](int level, int normal, int max) { return static_cast<uint8_t>(step == 0 ? normal : std::clamp(level + step, 0, max)); };
		switch (row.kind) {
			case InfraKind::Toll: {
				const TollBooth *tb = GetTollBooth(row.tile);
				if (tb == nullptr) return;
				const std::array<uint8_t, 3> levels{tb->fee_level, tb->bus_fee_level, tb->truck_fee_level};
				for (uint8_t k = 0; k < levels.size(); k++) {
					const uint8_t level = changed(levels[k], TOLL_NORMAL_LEVEL[k], TOLL_MAX_LEVEL);
					if (level != levels[k]) Command<Commands::SetTollFee>::Post(STR_ERROR_CAN_T_CHANGE_TOLL, row.tile, static_cast<TollFeeKind>(k), level);
				}
				break;
			}

			case InfraKind::Station:
				Command<Commands::SetStationFee>::Post(STR_ERROR_CAN_T_CHANGE_STATION_FEE, row.station, changed(row.level, STATION_FEE_NORMAL_LEVEL, STATION_FEE_MAX_LEVEL));
				break;

			case InfraKind::Track:
				Command<Commands::SetOpenTracks>::Post(STR_ERROR_CAN_T_CHANGE_OPEN_TRACKS, Company::Get(CompanyID(this->window_number))->open_tracks, changed(row.level, 10, TRACK_FEE_MAX_LEVEL));
				break;

			default: NOT_REACHED();
		}
	}

	std::string Name(const ConcessionRow &r) const
	{
		if (r.kind == InfraKind::Station) return GetString(STR_CONCESSIONS_STATION, r.station);
		if (r.kind == InfraKind::Track) return GetString(STR_CONCESSIONS_TRACKS);
		const Town *t = ClosestTownFromTile(TileOnLayer(r.tile, MAP_LAYER_SURFACE), UINT_MAX);
		return GetString(STR_CONCESSIONS_TOLL, t == nullptr ? TownID::Invalid() : t->index);
	}

	std::string Fee(const ConcessionRow &r) const
	{
		if (r.level == 0) return GetString(STR_CONCESSIONS_FREE);
		const Money fee = r.kind == InfraKind::Track ? GetTrackFee(r.level) : r.kind == InfraKind::Toll ? GetTollFee(r.level) : GetStationFee(r.level, VehicleType::Road);
		return GetString(STR_CONCESSIONS_MONEY, fee);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_CO_CAPTION) return GetString(STR_CONCESSIONS_CAPTION, this->window_number);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_CO_SUMMARY:
				size.height = GetCharacterHeight(FontSize::Normal) * 4 + WidgetDimensions::scaled.framerect.Vertical();
				break;

			case WID_CO_HEADER:
				size.height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				break;

			case WID_CO_LIST:
				this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				resize.height = fill.height = this->line_height;
				size.height = this->line_height * 10;
				size.width = std::max<uint>(size.width, ScaleGUITrad(600));
				break;

			case WID_CO_INFO:
				size.height = GetCharacterHeight(FontSize::Normal) * 3 + WidgetDimensions::scaled.framerect.Vertical();
				break;

			default: break;
		}
	}

	/** Draw one line of the table: the name to the left, the numbers to the right. */
	static void DrawColumns(Rect r, const std::string &name, const std::array<std::string, 5> &columns, TextColour colour)
	{
		static constexpr int WIDTHS[] = {60, 60, 85, 85, 85};
		for (size_t i = columns.size(); i-- > 0;) {
			const int width = ScaleGUITrad(WIDTHS[i]);
			DrawString(r.WithWidth(width, true), columns[i], colour, AlignmentH::End);
			r = r.Indent(width, true);
		}
		DrawString(r.Indent(ScaleGUITrad(6), true), name, colour);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_CO_SUMMARY: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				for (const std::string &line : this->summary) {
					DrawString(ir, line, TextColour::Black);
					ir.top += GetCharacterHeight(FontSize::Normal);
				}
				break;
			}

			case WID_CO_HEADER:
				DrawColumns(r.Shrink(WidgetDimensions::scaled.matrix), GetString(STR_CONCESSIONS_HEADER_NAME), {GetString(STR_CONCESSIONS_HEADER_FEE), GetString(STR_CONCESSIONS_HEADER_USES),
						GetString(STR_CONCESSIONS_HEADER_THIS_YEAR), GetString(STR_CONCESSIONS_HEADER_LAST_YEAR), GetString(STR_CONCESSIONS_HEADER_PAYBACK)}, TextColour::Black);
				break;

			case WID_CO_LIST: {
				if (this->rows.empty()) {
					DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), STR_CONCESSIONS_NONE, TextColour::Black);
					break;
				}
				Rect line = r.WithHeight(this->line_height);
				const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
				for (auto it = first; it != last; ++it) {
					const bool chosen = static_cast<int>(it - this->rows.begin()) == this->selected;
					if (chosen) GfxFillRect(line.Shrink(WidgetDimensions::scaled.bevel), PC_DARK_GREY);
					DrawColumns(line.Shrink(WidgetDimensions::scaled.matrix), this->Name(*it), {this->Fee(*it),
							it->kind == InfraKind::Track ? std::string{"-"} : GetString(STR_CONCESSIONS_NUMBER, it->uses_this_year),
							GetString(STR_CONCESSIONS_MONEY, it->income_this_year), GetString(STR_CONCESSIONS_MONEY, it->income_last_year),
							it->years < 0 ? std::string{"-"} : GetString(STR_CONCESSIONS_YEARS, it->years)}, chosen ? TextColour::White : TextColour::Black);
					line = line.Translate(0, this->line_height);
				}
				break;
			}

			case WID_CO_INFO: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				const ConcessionRow *row = this->Selected();
				if (row == nullptr) break;
				if (row->kind == InfraKind::Track) {
					DrawStringMultiLine(ir, STR_CONCESSIONS_INFO_TRACKS, TextColour::Black);
					break;
				}
				if (row->kind == InfraKind::Station) {
					ir.top = DrawStringMultiLine(ir, GetString(STR_CONCESSIONS_INFO_STATION, GetStationFee(row->level, VehicleType::Road), GetStationFee(row->level, VehicleType::Ship), GetStationFee(row->level, VehicleType::Aircraft)), TextColour::Black);
				} else if (const TollBooth *tb = GetTollBooth(row->tile); tb != nullptr) {
					ir.top = DrawStringMultiLine(ir, GetString(STR_CONCESSIONS_INFO_TOLL, GetTollFee(tb->fee_level), GetTollFee(tb->bus_fee_level), GetTollFee(tb->truck_fee_level)), TextColour::Black);
				}
				DrawStringMultiLine(ir, GetString(STR_CONCESSIONS_INFO_VALUE, row->value, row->uses_last_year), TextColour::Black);
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		if (widget == WID_CO_LIST) {
			auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_CO_LIST);
			if (it == this->rows.end()) return;
			this->selected = static_cast<int>(it - this->rows.begin());
			this->UpdateButtons();
			this->SetDirty();
			if (click_count > 1 && it->kind != InfraKind::Track) ScrollMainWindowToTile(it->tile);
			return;
		}
		if (this->Selected() == nullptr) return;
		const ConcessionRow row = *this->Selected();
		const bool mine = this->window_number == _local_company;
		const int step = IsCtrlPressed() ? 5 : 1;
		switch (widget) {
			case WID_CO_DOWN: if (mine) this->Change(row, -step); break;
			case WID_CO_UP: if (mine) this->Change(row, step); break;
			case WID_CO_NORMAL: if (mine) this->Change(row, 0); break;
			case WID_CO_GOTO: if (row.kind != InfraKind::Track) ScrollMainWindowToTile(row.tile); break;
			case WID_CO_OPEN:
				switch (row.kind) {
					case InfraKind::Toll: if (GetTollBooth(row.tile) != nullptr) ShowTollBoothWindow(row.tile); break;
					case InfraKind::Station: if (Station::IsValidID(row.station)) ShowStationViewWindow(row.station); break;
					default: ShowCompanyInfrastructure(CompanyID(this->window_number)); break;
				}
				break;
			default: break;
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->BuildRows();
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_CO_LIST);
	}

	/** Keep the numbers up to date. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(4), [this](auto) { this->BuildRows(); }};
};

static constexpr std::initializer_list<NWidgetPart> _nested_concessions_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_CO_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_CO_SUMMARY), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_PANEL, Colours::Grey, WID_CO_HEADER), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_CONCESSIONS_LIST_TOOLTIP), EndContainer(),
			NWidget(WWT_PANEL, Colours::Grey, WID_CO_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_CO_SCROLLBAR), EndContainer(),
		EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_CO_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_CO_INFO), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_CO_DOWN), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_DOWN, STR_CONCESSIONS_DOWN_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_CO_UP), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_UP, STR_CONCESSIONS_UP_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_CO_NORMAL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_TOLL_FEE_NORMAL, STR_CONCESSIONS_NORMAL_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_CO_GOTO), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_CONCESSIONS_GOTO, STR_CONCESSIONS_GOTO_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_CO_OPEN), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_CONCESSIONS_OPEN, STR_CONCESSIONS_OPEN_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _concessions_desc(
	WindowPosition::Automatic, "concessions", 640, 330,
	WindowClass::Concessions, WindowClass::None,
	{},
	_nested_concessions_widgets
);

/**
 * Show the works of a company that others pay for.
 * @param company The company.
 */
void ShowConcessionsWindow(CompanyID company)
{
	if (Company::IsValidID(company)) AllocateWindowDescFront<ConcessionsWindow>(_concessions_desc, company);
}
