/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file game_stats_gui.cpp Windows with the statistics of a game: companies compared, income and costs, the underground, and the milestones. */

#include "stdafx.h"
#include "game_stats.h"
#include "lines.h"
#include "company_base.h"
#include "company_func.h"
#include "company_gui.h"
#include "vehicle_base.h"
#include "station_base.h"
#include "town.h"
#include "cargotype.h"
#include "gfx_func.h"
#include "zoom_func.h"
#include "gui.h"
#include "error.h"
#include "strings_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "viewport_func.h"
#include "dropdown_func.h"
#include "dropdown_type.h"
#include "timer/timer.h"
#include "timer/timer_window.h"

#include "widgets/game_stats_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** One row of a panel with bars. */
struct StatsBarRow {
	std::string label; ///< Text on the left; for a heading the whole row.
	std::string value; ///< Text on the right.
	int64_t amount = 0; ///< Length of the bar, compared with the other bars of its section.
	PixelColour colour = PC_GREEN; ///< Colour of the bar.
	enum class Kind : uint8_t { Heading, Bar, Text } kind = Kind::Bar; ///< What the row is.
};

/** What a panel with bars shows. */
enum class StatsPanelMode : uint8_t {
	Companies = 1, ///< The companies compared.
	Income = 2, ///< Where the money comes from and where it goes.
	Underground = 3, ///< The underground and elevated levels of the company.
};

/** Things the companies are compared on. */
enum class CompareMetric : uint8_t {
	Value, ///< Company value.
	Result, ///< Income minus costs of the last four quarters.
	Cargo, ///< Cargo delivered in the last four quarters.
	Passengers, ///< Passengers delivered in the last four quarters.
	Vehicles, ///< Vehicles.
	Lines, ///< Lines.
	Rail, ///< Pieces of rail.
	Road, ///< Pieces of road and tram.
	Stations, ///< Stations.
	Rating, ///< Performance rating.
	End, ///< End marker.
};

/** The colour of the bars of a company. */
static PixelColour CompanyBarColour(CompanyID c)
{
	const Company *co = Company::GetIfValid(c);
	return co == nullptr ? PC_GREY : GetColourGradient(co->colour, Shade::Lighter);
}

/** A window with rows of bars: companies compared, income and costs, or the underground. */
struct StatsPanelWindow : Window {
	std::vector<StatsBarRow> rows{}; ///< What is shown.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the rows.
	uint row_height = 0; ///< Height of a row.
	static inline CompareMetric metric = CompareMetric::Value; ///< What the companies are compared on.
	static inline bool last_year = false; ///< Income: show last year instead of this year.

	StatsPanelWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_SP_SCROLLBAR);
		this->FinishInitNested(number);
		this->Rebuild();
	}

	StatsPanelMode Mode() const { return static_cast<StatsPanelMode>(this->window_number); }

	/** Add a heading. */
	void Heading(std::string text)
	{
		this->rows.push_back({std::move(text), {}, 0, PC_WHITE, StatsBarRow::Kind::Heading});
	}

	/** Add a line of text. */
	void Text(std::string text)
	{
		this->rows.push_back({std::move(text), {}, 0, PC_WHITE, StatsBarRow::Kind::Text});
	}

	void BuildCompanies()
	{
		struct Entry {
			CompanyID company;
			int64_t amount;
			std::string value;
		};
		std::vector<Entry> entries;
		for (const Company *c : Company::Iterate()) {
			int64_t amount = 0;
			uint quarters = std::min<uint>(4, c->num_valid_stat_ent);
			switch (StatsPanelWindow::metric) {
				case CompareMetric::Value: amount = CalculateCompanyValue(c).base(); break;
				case CompareMetric::Result:
					for (uint q = 0; q < quarters; q++) amount += (c->old_economy[q].income + c->old_economy[q].expenses).base();
					break;
				case CompareMetric::Cargo:
					for (uint q = 0; q < quarters; q++) amount += c->old_economy[q].delivered_cargo.GetSum<uint>();
					break;
				case CompareMetric::Passengers:
					for (uint q = 0; q < quarters; q++) {
						for (const CargoSpec *cs : CargoSpec::Iterate()) {
							if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) amount += c->old_economy[q].delivered_cargo[cs->Index()];
						}
					}
					break;
				case CompareMetric::Vehicles:
					for (const Vehicle *v : Vehicle::Iterate()) {
						if (v->owner == c->index && v->IsPrimaryVehicle()) amount++;
					}
					break;
				case CompareMetric::Lines: amount = CollectLines(c->index).size(); break;
				case CompareMetric::Rail: amount = c->infrastructure.GetRailTotal(); break;
				case CompareMetric::Road: amount = c->infrastructure.GetRoadTotal() + c->infrastructure.GetTramTotal(); break;
				case CompareMetric::Stations:
					for (const Station *st : Station::Iterate()) {
						if (st->owner == c->index) amount++;
					}
					break;
				case CompareMetric::Rating: amount = c->old_economy[0].performance_history; break;
				default: break;
			}
			const bool money = StatsPanelWindow::metric == CompareMetric::Value || StatsPanelWindow::metric == CompareMetric::Result;
			entries.push_back({c->index, amount, money ? GetString(STR_JUST_CURRENCY_LONG, amount) : GetString(STR_JUST_COMMA, amount)});
		}
		std::ranges::sort(entries, [](const Entry &a, const Entry &b) { return a.amount > b.amount; });

		this->Heading(GetString(STR_STATS_COMPARE_METRIC_VALUE + to_underlying(StatsPanelWindow::metric)));
		uint rank = 1;
		for (const Entry &e : entries) {
			const StringID str = e.company == _local_company ? STR_STATS_COMPARE_ROW_YOU : STR_STATS_COMPARE_ROW;
			this->rows.push_back({GetString(str, rank++, e.company), e.value, std::max<int64_t>(0, e.amount), CompanyBarColour(e.company), StatsBarRow::Kind::Bar});
		}
		if (entries.empty()) this->Text(GetString(STR_STATS_NO_COMPANIES));
		const bool quarters = StatsPanelWindow::metric == CompareMetric::Result || StatsPanelWindow::metric == CompareMetric::Cargo || StatsPanelWindow::metric == CompareMetric::Passengers;
		if (quarters) this->Text(GetString(STR_STATS_COMPARE_QUARTERS));
	}

	void BuildIncome()
	{
		const Company *c = Company::GetIfValid(_local_company);
		if (c == nullptr) {
			this->Text(GetString(STR_STATS_NO_COMPANY));
			return;
		}
		const uint year = StatsPanelWindow::last_year ? 1 : 0;
		const auto &expenses = c->yearly_expenses[year];

		/* Income: revenue is stored as a negative cost. */
		static constexpr ExpensesType REVENUE[] = {ExpensesType::TrainRevenue, ExpensesType::RoadVehRevenue, ExpensesType::AircraftRevenue, ExpensesType::ShipRevenue,
				ExpensesType::TollRevenue, ExpensesType::TrackFeeRevenue, ExpensesType::StationFeeRevenue, ExpensesType::ContractRevenue};
		Money total_income = 0;
		for (ExpensesType et : REVENUE) total_income -= expenses[et];
		this->Heading(GetString(STR_STATS_INCOME_BY_VEHICLE, total_income));
		static constexpr PixelColour VEHICLE_COLOURS[] = {PC_LIGHT_BLUE, PC_ORANGE, PC_YELLOW, PC_DARK_BLUE, PC_GREEN, PC_GREEN, PC_GREEN, PC_WHITE};
		for (uint i = 0; i < std::size(REVENUE); i++) {
			const Money income = -expenses[REVENUE[i]];
			if (income == 0) continue;
			const int64_t percent = total_income > 0 ? (income * 100 / total_income).base() : 0;
			this->rows.push_back({GetString(STR_STATS_EXPENSE_CONSTRUCTION + to_underlying(REVENUE[i])), GetString(STR_STATS_MONEY_PERCENT, income, percent), income.base(), VEHICLE_COLOURS[i], StatsBarRow::Kind::Bar});
		}
		if (total_income == 0) this->Text(GetString(STR_STATS_NOTHING_YET));

		/* Income of each cargo. */
		this->Heading(GetString(STR_STATS_INCOME_BY_CARGO));
		auto it = _cargo_income.find(c->index);
		Money cargo_total = 0;
		if (it != _cargo_income.end()) {
			const auto &income = StatsPanelWindow::last_year ? it->second.last_year : it->second.this_year;
			for (const Money &m : income) cargo_total += m;
			std::vector<std::pair<Money, const CargoSpec *>> cargoes;
			for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
				if (income[cs->Index()] != 0) cargoes.emplace_back(income[cs->Index()], cs);
			}
			std::ranges::sort(cargoes, [](const auto &a, const auto &b) { return a.first > b.first; });
			for (const auto &[m, cs] : cargoes) {
				const int64_t percent = cargo_total > 0 ? (m * 100 / cargo_total).base() : 0;
				this->rows.push_back({GetString(cs->name), GetString(STR_STATS_MONEY_PERCENT, m, percent), m.base(), cs->legend_colour, StatsBarRow::Kind::Bar});
			}
		}
		if (cargo_total == 0) this->Text(GetString(STR_STATS_NOTHING_YET));

		/* Costs. */
		Money total_cost = 0;
		for (ExpensesType et : EnumRange(ExpensesType::End)) {
			if (std::ranges::find(REVENUE, et) == std::end(REVENUE) && expenses[et] > 0) total_cost += expenses[et];
		}
		this->Heading(GetString(STR_STATS_COSTS, total_cost));
		std::vector<std::pair<Money, ExpensesType>> costs;
		for (ExpensesType et : EnumRange(ExpensesType::End)) {
			if (std::ranges::find(REVENUE, et) == std::end(REVENUE) && expenses[et] > 0) costs.emplace_back(expenses[et], et);
		}
		std::ranges::sort(costs, [](const auto &a, const auto &b) { return a.first > b.first; });
		for (const auto &[m, et] : costs) {
			const int64_t percent = total_cost > 0 ? (m * 100 / total_cost).base() : 0;
			this->rows.push_back({GetString(STR_STATS_EXPENSE_CONSTRUCTION + to_underlying(et)), GetString(STR_STATS_MONEY_PERCENT, m, percent), m.base(), PC_RED, StatsBarRow::Kind::Bar});
		}
		if (costs.empty()) this->Text(GetString(STR_STATS_NOTHING_YET));
		const Money result = total_income - total_cost;
		this->Heading(GetString(result >= 0 ? STR_STATS_RESULT_PROFIT : STR_STATS_RESULT_LOSS, result >= 0 ? result : -result));
	}

	void BuildUnderground()
	{
		if (!Company::IsValidID(_local_company)) {
			this->Text(GetString(STR_STATS_NO_COMPANY));
			return;
		}
		const std::vector<LevelStats> levels = CollectLevelStats(_local_company);
		LevelStats total;
		for (const LevelStats &ls : levels) {
			total.rail += ls.rail;
			total.road += ls.road;
			total.station += ls.station;
			total.ramps += ls.ramps;
			total.depots += ls.depots;
			total.vehicles += ls.vehicles;
			total.upkeep += ls.upkeep;
		}
		this->Heading(GetString(STR_STATS_UNDERGROUND_TOTAL, levels.size(), total.upkeep));
		this->Text(GetString(STR_STATS_UNDERGROUND_DETAIL, total.rail, total.road, total.station, total.ramps, total.depots, total.vehicles));
		if (levels.empty()) {
			this->Text(GetString(STR_STATS_UNDERGROUND_NONE));
			return;
		}
		this->Heading(GetString(STR_STATS_UNDERGROUND_LEVELS));
		for (const LevelStats &ls : levels) {
			const uint pieces = ls.rail + ls.road + ls.station + ls.ramps + ls.depots;
			this->rows.push_back({GetString(STR_STATS_UNDERGROUND_LEVEL, ls.level), GetString(STR_STATS_UNDERGROUND_PIECES, pieces, ls.upkeep), pieces, ls.level < 0 ? PC_DARK_BLUE : PC_ORANGE, StatsBarRow::Kind::Bar});
			this->Text(GetString(STR_STATS_UNDERGROUND_DETAIL, ls.rail, ls.road, ls.station, ls.ramps, ls.depots, ls.vehicles));
		}
	}

	/** Gather what is shown again. */
	void Rebuild()
	{
		this->rows.clear();
		switch (this->Mode()) {
			case StatsPanelMode::Companies: this->BuildCompanies(); break;
			case StatsPanelMode::Income: this->BuildIncome(); break;
			case StatsPanelMode::Underground: this->BuildUnderground(); break;
		}
		this->vscroll->SetCount(this->rows.size());
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_SP_CAPTION:
				switch (this->Mode()) {
					case StatsPanelMode::Companies: return GetString(STR_STATS_COMPARE_CAPTION);
					case StatsPanelMode::Income: return GetString(STR_STATS_INCOME_CAPTION, _local_company);
					case StatsPanelMode::Underground: return GetString(STR_STATS_UNDERGROUND_CAPTION, _local_company);
				}
				break;

			case WID_SP_CHOICE:
				switch (this->Mode()) {
					case StatsPanelMode::Companies: return GetString(STR_STATS_COMPARE_METRIC_VALUE + to_underlying(StatsPanelWindow::metric));
					case StatsPanelMode::Income: return GetString(StatsPanelWindow::last_year ? STR_STATS_INCOME_LAST_YEAR : STR_STATS_INCOME_THIS_YEAR);
					case StatsPanelMode::Underground: return GetString(STR_STATS_REFRESH);
				}
				break;

			default: break;
		}
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_SP_PANEL) return;
		this->row_height = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(3);
		resize.height = this->row_height;
		fill.height = this->row_height;
		size.height = this->row_height * 16;
		size.width = std::max<uint>(size.width, ScaleGUITrad(520));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_SP_PANEL) return;
		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const bool rtl = _current_text_dir == TD_RTL;
		const int label_width = ir.Width() * 34 / 100;
		const int value_width = ir.Width() * 30 / 100;

		/* The longest bar of each section is the full width. */
		std::vector<int64_t> section_max(this->rows.size(), 1);
		int64_t max = 1;
		for (size_t j = 0; j < this->rows.size() && this->rows[j].kind != StatsBarRow::Kind::Heading; j++) {
			if (this->rows[j].kind == StatsBarRow::Kind::Bar) max = std::max(max, this->rows[j].amount);
		}
		for (size_t i = 0; i < this->rows.size(); i++) {
			if (this->rows[i].kind == StatsBarRow::Kind::Heading) {
				max = 1;
				for (size_t j = i + 1; j < this->rows.size() && this->rows[j].kind != StatsBarRow::Kind::Heading; j++) {
					if (this->rows[j].kind == StatsBarRow::Kind::Bar) max = std::max(max, this->rows[j].amount);
				}
			}
			section_max[i] = max;
		}

		Rect line = ir.WithHeight(this->row_height);
		const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const size_t index = std::distance(this->rows.begin(), it);
			const int text_y = line.top + (this->row_height - GetCharacterHeight(FontSize::Normal)) / 2;
			switch (it->kind) {
				case StatsBarRow::Kind::Heading:
					DrawString(line.left, line.right, text_y, it->label, TextColour::Gold);
					break;

				case StatsBarRow::Kind::Text:
					DrawString(line.left + ScaleGUITrad(8), line.right, text_y, it->label, TextColour::Black, AlignmentH::Start, false, FontSize::Small);
					break;

				case StatsBarRow::Kind::Bar: {
					const Rect label = line.WithWidth(label_width, rtl);
					const Rect value = line.WithWidth(value_width, !rtl);
					const Rect bar_area = line.Indent(label_width + ScaleGUITrad(4), rtl).Indent(value_width + ScaleGUITrad(4), !rtl).Shrink(0, ScaleGUITrad(2));
					DrawString(label.left, label.right, text_y, it->label, TextColour::Black);
					DrawString(value.left, value.right, text_y, it->value, TextColour::Black, AlignmentH::End);
					if (it->amount > 0 && bar_area.Width() > 0) {
						const int length = std::max<int>(1, static_cast<int>(bar_area.Width() * it->amount / section_max[index]));
						const Rect bar = bar_area.WithWidth(length, rtl);
						GfxFillRect(bar, PC_BLACK);
						GfxFillRect(bar.Shrink(WidgetDimensions::scaled.bevel), it->colour);
					}
					break;
				}
			}
			line = line.Translate(0, this->row_height);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget != WID_SP_CHOICE) return;
		switch (this->Mode()) {
			case StatsPanelMode::Companies: {
				DropDownList list;
				for (uint i = 0; i < to_underlying(CompareMetric::End); i++) list.push_back(MakeDropDownListStringItem(STR_STATS_COMPARE_METRIC_VALUE + i, i));
				ShowDropDownList(this, std::move(list), to_underlying(StatsPanelWindow::metric), WID_SP_CHOICE);
				break;
			}

			case StatsPanelMode::Income:
				StatsPanelWindow::last_year = !StatsPanelWindow::last_year;
				this->Rebuild();
				break;

			case StatsPanelMode::Underground:
				this->Rebuild();
				break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget != WID_SP_CHOICE) return;
		StatsPanelWindow::metric = static_cast<CompareMetric>(index);
		this->Rebuild();
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_SP_PANEL, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		/* The underground is counted again only on request: it looks at every tile. */
		if (this->Mode() != StatsPanelMode::Underground) this->Rebuild();
	}

	/** The numbers change all the time: look again every few seconds. */
	const IntervalTimer<TimerWindow> refresh = {std::chrono::seconds(5), [this](auto) {
		if (this->Mode() != StatsPanelMode::Underground) this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_stats_panel_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_SP_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_DROPDOWN, Colours::Brown, WID_SP_CHOICE), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_STATS_CHOICE_TOOLTIP),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_SP_PANEL), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_SP_SCROLLBAR), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_SP_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Brown),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _stats_panel_desc(
	WindowPosition::Automatic, "stats_panel", 0, 0,
	WindowClass::StatsPanel, WindowClass::None,
	{},
	_nested_stats_panel_widgets
);

/** Show one of the panels with bars. */
static void ShowStatsPanel(StatsPanelMode mode)
{
	AllocateWindowDescFront<StatsPanelWindow>(_stats_panel_desc, to_underlying(mode));
}

/** The milestones of the game, the newest first. */
struct MilestonesWindow : Window {
	std::vector<size_t> shown{}; ///< Index in #_milestones of each row.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the list.
	static inline bool mine_only = false; ///< Only the own company and the towns.

	MilestonesWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_MS_SCROLLBAR);
		this->FinishInitNested(number);
		this->SetWidgetLoweredState(WID_MS_MINE, MilestonesWindow::mine_only);
		this->Rebuild();
	}

	void Rebuild()
	{
		this->shown.clear();
		for (size_t i = _milestones.size(); i-- > 0;) {
			const Milestone &m = _milestones[i];
			if (MilestonesWindow::mine_only && m.company != CompanyID::Invalid() && m.company != _local_company) continue;
			this->shown.push_back(i);
		}
		this->vscroll->SetCount(this->shown.size());
		this->SetDirty();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		if (widget != WID_MS_LIST) return;
		resize.height = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		fill.height = resize.height;
		size.height = 14 * resize.height;
		size.width = std::max<uint>(size.width, ScaleGUITrad(480));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_MS_LIST) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const int row = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		if (this->shown.empty()) {
			DrawString(ir, STR_STATS_MILESTONES_NONE, TextColour::Black);
			return;
		}
		const bool rtl = _current_text_dir == TD_RTL;
		const int date_width = GetStringBoundingBox(GetString(STR_JUST_DATE_LONG, TimerGameCalendar::date)).width + ScaleGUITrad(8);
		const int icon_width = ScaleGUITrad(12);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->shown);
		for (auto it = first; it != last; ++it) {
			const Milestone &m = _milestones[*it];
			const Rect line = ir.WithHeight(row);
			DrawString(line.WithWidth(date_width, rtl), GetString(STR_JUST_DATE_LONG, m.date), TextColour::Black);
			Rect rest = line.Indent(date_width, rtl);
			if (Company::IsValidID(m.company)) {
				const Rect icon = rest.WithWidth(icon_width, rtl);
				DrawCompanyIcon(m.company, icon.left, line.top + (row - ScaleGUITrad(10)) / 2);
			}
			rest = rest.Indent(icon_width, rtl);
			const TextColour colour = m.kind == MilestoneKind::TownPopulation ? TextColour::DarkGreen : (m.company == _local_company ? TextColour::Black : TextColour::Grey);
			DrawString(rest, GetMilestoneText(m), colour);
			ir.top += row;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_MS_MINE:
				MilestonesWindow::mine_only = !MilestonesWindow::mine_only;
				this->SetWidgetLoweredState(WID_MS_MINE, MilestonesWindow::mine_only);
				this->Rebuild();
				break;

			case WID_MS_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->shown, pt.y, this, WID_MS_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->shown.end()) return;
				const Milestone &m = _milestones[*it];
				if (const Town *t = Town::GetIfValid(m.town); t != nullptr) ScrollMainWindowToTile(t->xy);
				break;
			}

			default: break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_MS_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_milestones_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_STATS_MILESTONES_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_TEXTBTN, Colours::Brown, WID_MS_MINE), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_STATS_MILESTONES_MINE, STR_STATS_MILESTONES_MINE_TOOLTIP),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_MS_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_MS_SCROLLBAR), SetToolTip(STR_STATS_MILESTONES_TOOLTIP), EndContainer(),
		NWidget(NWID_VERTICAL),
			NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_MS_SCROLLBAR),
			NWidget(WWT_RESIZEBOX, Colours::Brown),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _milestones_desc(
	WindowPosition::Automatic, "milestones", 0, 0,
	WindowClass::Milestones, WindowClass::None,
	{},
	_nested_milestones_widgets
);

/** Show the milestones of the game. */
static void ShowMilestonesWindow()
{
	AllocateWindowDescFront<MilestonesWindow>(_milestones_desc, 0);
}

/** The statistics of the game: a button for each window, and the export. */
struct StatisticsWindow : Window {
	StatisticsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_GS_LINES: ShowLineProfitGraph(); break;
			case WID_GS_COMPANIES: ShowStatsPanel(StatsPanelMode::Companies); break;
			case WID_GS_INCOME: ShowStatsPanel(StatsPanelMode::Income); break;
			case WID_GS_UNDERGROUND: ShowStatsPanel(StatsPanelMode::Underground); break;
			case WID_GS_MILESTONES: ShowMilestonesWindow(); break;
			case WID_GS_EXPORT: {
				const std::string dir = ExportStatistics();
				if (dir.empty()) {
					ShowErrorMessage(GetEncodedString(STR_STATS_EXPORT_FAILED), {}, WarningLevel::Error);
				} else {
					ShowErrorMessage(GetEncodedString(STR_STATS_EXPORT_DONE, dir), {}, WarningLevel::Info);
				}
				break;
			}
			default: break;
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_GS_INFO) return;
		size.width = std::max<uint>(size.width, ScaleGUITrad(300));
		size.height = GetStringHeight(STR_STATS_INFO, size.width - WidgetDimensions::scaled.framerect.Horizontal()) + WidgetDimensions::scaled.framerect.Vertical();
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_GS_INFO) DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), STR_STATS_INFO, TextColour::Black);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_statistics_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_STATS_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(NWID_VERTICAL), SetPadding(WidgetDimensions::unscaled.framerect), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_LINES), SetFill(1, 0), SetStringTip(STR_STATS_LINES, STR_STATS_LINES_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_COMPANIES), SetFill(1, 0), SetStringTip(STR_STATS_COMPANIES, STR_STATS_COMPANIES_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_INCOME), SetFill(1, 0), SetStringTip(STR_STATS_INCOME, STR_STATS_INCOME_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_UNDERGROUND), SetFill(1, 0), SetStringTip(STR_STATS_UNDERGROUND, STR_STATS_UNDERGROUND_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_MILESTONES), SetFill(1, 0), SetStringTip(STR_STATS_MILESTONES, STR_STATS_MILESTONES_BUTTON_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GS_EXPORT), SetFill(1, 0), SetStringTip(STR_STATS_EXPORT, STR_STATS_EXPORT_TOOLTIP),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GS_INFO), SetFill(1, 0),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _statistics_desc(
	WindowPosition::Automatic, "statistics", 0, 0,
	WindowClass::Statistics, WindowClass::None,
	{},
	_nested_statistics_widgets
);

/** Show the window with the statistics of the game. */
void ShowStatisticsWindow()
{
	AllocateWindowDescFront<StatisticsWindow>(_statistics_desc, 0);
}
