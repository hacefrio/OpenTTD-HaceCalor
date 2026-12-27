/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file graph_gui.cpp GUI that shows performance graphs. */

#include "stdafx.h"
#include <ranges>
#include "misc/history_func.hpp"
#include "graph_gui.h"
#include "chart.h"
#include "dropdown_func.h"
#include "core/math_func.hpp"
#include "string_func.h"
#include <cmath>
#include "road_toll.h"
#include "window_gui.h"
#include "company_base.h"
#include "company_gui.h"
#include "economy_func.h"
#include "cargotype.h"
#include "strings_func.h"
#include "window_func.h"
#include "sound_func.h"
#include "gfx_func.h"
#include "core/geometry_func.hpp"
#include "currency_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "timer/timer_game_tick.h"
#include "timer/timer_game_economy.h"
#include "zoom_func.h"
#include "industry.h"
#include "town.h"
#include "viewport_func.h"
#include "game_stats.h"
#include "lines.h"
#include "order_base.h"
#include "vehicle_base.h"
#include "company_func.h"
#include <set>

#include "widgets/graph_widget.h"

#include "table/strings.h"
#include "table/sprites.h"

#include "safeguards.h"

/** Bitmasks of company and cargo indices that shouldn't be drawn. */
static CompanyMask _legend_excluded_companies;

/* Apparently these don't play well with enums. */
static const OverflowSafeInt64 INVALID_DATAPOINT(INT64_MAX); ///< Value used for a datapoint that shouldn't be drawn.

constexpr double INT64_MAX_IN_DOUBLE = static_cast<double>(INT64_MAX - 512); ///< The biggest double that when cast to int64_t still fits in a int64_t.
static_assert(static_cast<int64_t>(INT64_MAX_IN_DOUBLE) < INT64_MAX);

/****************/
/* GRAPH LEGEND */
/****************/

struct GraphLegendWindow : Window {
	GraphLegendWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);

		for (CompanyID c = CompanyID::Begin(); c < MAX_COMPANIES; ++c) {
			if (!_legend_excluded_companies.Test(c)) this->LowerWidget(WID_GL_FIRST_COMPANY + c);

			this->OnInvalidateData(c.base());
		}
	}

	CompanyMask companies = GetValidCompanies(); ///< The companies there are rows for.

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (!IsInsideMM(widget, WID_GL_FIRST_COMPANY, WID_GL_FIRST_COMPANY + MAX_COMPANIES)) return;

		CompanyID cid = (CompanyID)(widget - WID_GL_FIRST_COMPANY);

		if (!Company::IsValidID(cid)) return;

		bool rtl = _current_text_dir == TD_RTL;

		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		Dimension d = GetSpriteSize(SPR_COMPANY_ICON);
		DrawCompanyIcon(cid, rtl ? ir.right - d.width : ir.left, CentreBounds(ir.top, ir.bottom, d.height));

		const Rect tr = ir.Indent(d.width + WidgetDimensions::scaled.hsep_normal, rtl);
		DrawString(tr.left, tr.right, CentreBounds(tr.top, tr.bottom, GetCharacterHeight(FontSize::Normal)), GetString(STR_COMPANY_NAME_COMPANY_NUM, cid, cid), _legend_excluded_companies.Test(cid) ? TextColour::Black : TextColour::White);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (!IsInsideMM(widget, WID_GL_FIRST_COMPANY, WID_GL_FIRST_COMPANY + MAX_COMPANIES)) return;

		_legend_excluded_companies.Flip(static_cast<CompanyID>(widget - WID_GL_FIRST_COMPANY));
		this->ToggleWidgetLoweredState(widget);
		this->SetDirty();
		InvalidateWindowData(WindowClass::IncomeGraph, 0);
		InvalidateWindowData(WindowClass::OperatingProfitGraph, 0);
		InvalidateWindowData(WindowClass::DeliveredCargoGraph, 0);
		InvalidateWindowData(WindowClass::PerformanceGraph, 0);
		InvalidateWindowData(WindowClass::CompanyValueGraph, 0);

		SndClickBeep();
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->companies != GetValidCompanies()) {
			this->companies = GetValidCompanies();
			this->ReInit();
		}
		if (data >= MAX_COMPANIES || Company::IsValidID(data)) return;

		_legend_excluded_companies.Set(static_cast<CompanyID>(data));
		this->RaiseWidget(data + WID_GL_FIRST_COMPANY);
	}
};

/**
 * Construct a vertical list of buttons, one for each company.
 * @return Panel with company buttons.
 */
static std::unique_ptr<NWidgetBase> MakeNWidgetCompanyLines()
{
	constexpr uint ROWS = 25; ///< Companies in each column.
	auto columns = std::make_unique<NWidgetHorizontal>();
	columns->SetPadding(2, 2, 2, 2);
	std::unique_ptr<NWidgetVertical> vert;
	uint sprite_height = GetSpriteSize(SPR_COMPANY_ICON, nullptr, ZoomLevel::Normal).height;

	for (WidgetID widnum = WID_GL_FIRST_COMPANY; widnum <= WID_GL_LAST_COMPANY; widnum++) {
		const uint company = widnum - WID_GL_FIRST_COMPANY;
		if (vert == nullptr) vert = std::make_unique<NWidgetVertical>();
		auto panel = std::make_unique<NWidgetBackground>(WWT_PANEL, Colours::Brown, widnum);
		panel->SetMinimalSize(246, sprite_height + WidgetDimensions::unscaled.framerect.Vertical());
		panel->SetMinimalTextLines(1, WidgetDimensions::unscaled.framerect.Vertical(), FontSize::Normal);
		panel->SetFill(1, 1);
		panel->SetToolTip(STR_GRAPH_KEY_COMPANY_SELECTION_TOOLTIP);
		vert->Add(MakeCompanyRow(std::move(panel), company, company));
		if (company % ROWS == ROWS - 1 || widnum == WID_GL_LAST_COMPANY) columns->Add(MakeCompanyRow(std::move(vert), company - company % ROWS, company));
	}
	return columns;
}

static constexpr std::initializer_list<NWidgetPart> _nested_graph_legend_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_KEY_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GL_BACKGROUND),
		NWidgetFunction(MakeNWidgetCompanyLines),
	EndContainer(),
};

/** Window definition for the graph legend window. */
static WindowDesc _graph_legend_desc(
	WindowPosition::Automatic, "graph_legend", 0, 0,
	WindowClass::GraphLegend, WindowClass::None,
	{},
	_nested_graph_legend_widgets
);

static void ShowGraphLegend()
{
	AllocateWindowDescFront<GraphLegendWindow>(_graph_legend_desc, 0);
}

/** Contains the interval of a graph's data. */

/******************/
/* BASE OF GRAPHS */
/*****************/

struct BaseGraphWindow : Window {
protected:
	static const int GRAPH_MAX_DATASETS     = 128;
	static constexpr PixelColour GRAPH_BASE_COLOUR      =  GREY_SCALE(2);
	static constexpr PixelColour GRAPH_GRID_COLOUR      =  GREY_SCALE(3);
	static constexpr PixelColour GRAPH_AXIS_LINE_COLOUR =  GREY_SCALE(1);
	static constexpr PixelColour GRAPH_ZERO_LINE_COLOUR =  GREY_SCALE(8);
	static constexpr PixelColour GRAPH_YEAR_LINE_COLOUR =  GREY_SCALE(5);
	static const int GRAPH_NUM_MONTHS       =  24; ///< Number of months displayed in the graph.
	static const int GRAPH_PAYMENT_RATE_STEPS = 20; ///< Number of steps on Payment rate graph.
	static const int PAYMENT_GRAPH_X_STEP_DAYS    = 10; ///< X-axis step label for cargo payment rates "Days in transit".
	static const int PAYMENT_GRAPH_X_STEP_SECONDS = 20; ///< X-axis step label for cargo payment rates "Seconds in transit".
	static const int ECONOMY_YEAR_MINUTES = 12;  ///< Minutes per economic year.
	static const int ECONOMY_QUARTER_MINUTES = 3;  ///< Minutes per economic quarter.
	static const int ECONOMY_MONTH_MINUTES = 1;  ///< Minutes per economic month.

	static const TextColour GRAPH_AXIS_LABEL_COLOUR = TextColour::Black; ///< colour of the graph axis label.

	static const int MIN_GRAPH_NUM_LINES_Y  =   9; ///< Minimal number of horizontal lines to draw.
	static const int MIN_GRID_PIXEL_SIZE    =  20; ///< Minimum distance between graph lines.

	struct GraphScale {
		StringID label = STR_NULL;
		uint8_t month_increment = 0;
		int16_t x_values_increment = 0;
		const HistoryRange *history_range = nullptr;
	};

	/** Label and tooltip for a graph range. */
	struct GraphRange {
		StringID label; ///< Label for this range.
		StringID tooltip; ///< Tooltip for this range.
	};

	static constexpr GraphScale MONTHLY_SCALE_WALLCLOCK[] = {
		{STR_GRAPH_LAST_24_MINUTES_TIME_LABEL, HISTORY_MONTH.total_division, ECONOMY_MONTH_MINUTES, &HISTORY_MONTH},
		{STR_GRAPH_LAST_72_MINUTES_TIME_LABEL, HISTORY_QUARTER.total_division, ECONOMY_QUARTER_MINUTES, &HISTORY_QUARTER},
		{STR_GRAPH_LAST_288_MINUTES_TIME_LABEL, HISTORY_YEAR.total_division, ECONOMY_YEAR_MINUTES, &HISTORY_YEAR},
	};

	static constexpr GraphScale MONTHLY_SCALE_CALENDAR[] = {
		{STR_GRAPH_LAST_24_MONTHS, HISTORY_MONTH.total_division, ECONOMY_MONTH_MINUTES, &HISTORY_MONTH},
		{STR_GRAPH_LAST_24_QUARTERS, HISTORY_QUARTER.total_division, ECONOMY_QUARTER_MINUTES, &HISTORY_QUARTER},
		{STR_GRAPH_LAST_24_YEARS, HISTORY_YEAR.total_division, ECONOMY_YEAR_MINUTES, &HISTORY_YEAR},
	};

	uint64_t excluded_data = 0; ///< bitmask of datasets hidden by the player.
	uint64_t excluded_range = 0; ///< bitmask of ranges hidden by the player.
	uint64_t masked_range = 0; ///< bitmask of ranges that are not available for the current data.
	uint8_t num_on_x_axis = 0;
	uint8_t num_vert_lines = GRAPH_NUM_MONTHS;

	TimerGameEconomy::Month month{}; ///< The starting month that values are plotted against.
	TimerGameEconomy::Year year{}; ///< The starting year that values are plotted against.
	uint8_t month_increment = 3; ///< month increment between vertical lines. must be divisor of 12.

	bool draw_dates = true; ///< Should we draw months and years on the time axis?

	/**
	 * These values are used if the graph is being plotted against values
	 * rather than the dates specified by month and year.
	 * @{
	 */
	bool x_values_reversed = true;
	int16_t x_values_increment = ECONOMY_QUARTER_MINUTES;
	/** @} */

	StringID format_str_y_axis{};

	struct DataSet {
		std::array<OverflowSafeInt64, GRAPH_NUM_MONTHS> values;
		PixelColour colour;
		uint8_t exclude_bit;
		uint8_t range_bit;
		uint8_t dash;
	};
	std::vector<DataSet> data{};

	std::span<const GraphRange> ranges{};
	std::span<const GraphScale> scales{};
	uint8_t selected_scale = 0;

	uint8_t highlight_data = UINT8_MAX; ///< Data set that should be highlighted, or UINT8_MAX for none.
	uint8_t highlight_range = UINT8_MAX; ///< Data range that should be highlighted, or UINT8_MAX for none.
	bool highlight_state = false; ///< Current state of highlight, toggled every TIMER_BLINK_INTERVAL period.

	struct BaseFiller {
		DataSet &dataset; ///< Dataset to fill.

		inline void MakeZero(uint i) const { this->dataset.values[i] = 0; }
		inline void MakeInvalid(uint i) const { this->dataset.values[i] = INVALID_DATAPOINT; }
	};

	template <typename Tprojection>
	struct Filler : BaseFiller {
		Tprojection proj; ///< Projection to apply.

		inline void Fill(uint i, const auto &data) const { this->dataset.values[i] = std::invoke(this->proj, data); }
	};

	/**
	 * Fill graph dataset with transformed data.
	 * @param Tprojection Projection to apply to data.
	 * @param Ttransformer Transformer to apply to data.
	 */
	template <typename Tprojection, typename Ttransformer>
	struct TransformFiller : BaseFiller {
		Tprojection proj; ///< Projection to apply.
		Ttransformer transformer; ///< Transformer to apply.

		/**
		 * Fill graph dataset with transform data.
		 * @param i data index to fill.
		 * @param data data with field.
		 */
		inline void Fill(uint i, const auto &data) const { this->dataset.values[i] = transformer(std::invoke(this->proj, data)); }
	};

	/** What a pie of this graph shows. */
	enum class PieValue : uint8_t {
		None, ///< The values are no parts of a whole: no pie.
		Sum, ///< The sum of the periods in view.
		Last, ///< The last period in view.
	};
	PieValue pie_value = PieValue::None; ///< What a pie of this graph shows.

	static inline bool compare = false; ///< Whether the last half of the data is drawn over the half before it.
	uint8_t zoom_first = 0; ///< First period in view.
	uint8_t zoom_count = 0; ///< Number of periods in view, or 0 for all.
	int hover_slot = -1; ///< Period below the mouse, counted from the first in view; or -1.
	static constexpr uint8_t MIN_ZOOM = 4; ///< Least number of periods in view.

	/** Where the last drawn graph is, to find the period below the mouse. */
	struct PlotArea {
		int left = 0; ///< Left side in the window.
		int right = -1; ///< Right side in the window.
		int step = 0; ///< Width of a period.
	};
	mutable PlotArea plot{}; ///< Where the last drawn graph is.

	/**
	 * Can two halves of this graph be compared? Only when it goes back in time.
	 * @return True when it can.
	 */
	bool CanCompare() const { return this->x_values_reversed && this->num_vert_lines == GRAPH_NUM_MONTHS; }

	/**
	 * Is the graph now comparing?
	 * @return True when it is.
	 */
	bool IsComparing() const { return BaseGraphWindow::compare && this->CanCompare(); }

	/**
	 * How this graph is drawn.
	 * @return The style the player chose, or lines when it can't be a pie.
	 */
	ChartStyle GetStyle() const
	{
		const ChartStyle style = static_cast<ChartStyle>(_settings_client.gui.graph_style);
		if (style >= ChartStyle::End || (style == ChartStyle::Pie && this->pie_value == PieValue::None)) return ChartStyle::Lines;
		return style;
	}

	/** Number of periods there are without zoom. @return The number. */
	int GetSlotCount() const { return this->IsComparing() ? this->num_vert_lines / 2 : this->num_vert_lines; }

	/** Number of periods in view. @return The number. */
	int GetViewCount() const { return this->zoom_count == 0 ? this->GetSlotCount() : std::min<int>(this->zoom_count, this->GetSlotCount()); }

	/** First period in view. @return Its number. */
	int GetViewFirst() const { return Clamp<int>(this->zoom_count == 0 ? 0 : this->zoom_first, 0, this->GetSlotCount() - this->GetViewCount()); }

	/**
	 * Index in the data of a period in view.
	 * @param slot The period, counted from the first in view.
	 * @param before Whether the one in the half before is wanted, when comparing.
	 * @return The index; negative or too high when there is no data.
	 */
	int GetValueIndex(int slot, bool before = false) const
	{
		/* If there are not enough datapoints to fill the graph, they are at the end. */
		int i = this->GetViewFirst() + slot - (this->num_vert_lines - this->num_on_x_axis);
		if (this->IsComparing() && !before) i += this->num_vert_lines / 2;
		return i;
	}

	/**
	 * A value of a dataset.
	 * @param dataset The dataset.
	 * @param index The index.
	 * @return The value, or std::nullopt when there is none.
	 */
	std::optional<OverflowSafeInt64> GetValue(const DataSet &dataset, int index) const
	{
		if (index < 0 || index >= this->num_on_x_axis || dataset.values[index] == INVALID_DATAPOINT) return std::nullopt;
		return dataset.values[index];
	}

	/**
	 * Is a dataset shown?
	 * @param dataset The dataset.
	 * @return True when it is.
	 */
	bool IsShown(const DataSet &dataset) const
	{
		return !this->IsExcluded(dataset) && !HasBit(this->excluded_range, dataset.range_bit);
	}

	/**
	 * Name of what a dataset is about, without its range.
	 * @param dataset The dataset.
	 * @return The name.
	 */
	virtual std::string GetDatasetName([[maybe_unused]] const DataSet &dataset) const { return {}; }

	/**
	 * Whole name of a dataset.
	 * @param dataset The dataset.
	 * @return The name.
	 */
	std::string GetFullName(const DataSet &dataset) const
	{
		std::string name = this->GetDatasetName(dataset);
		if (this->ranges.empty()) return name;
		const std::string range = StrMakeValid(GetString(this->ranges[dataset.range_bit].label), {});
		return name.empty() ? range : fmt::format("{}: {}", name, range);
	}

	/**
	 * The exact text of a value.
	 * @param value The value.
	 * @return The text.
	 */
	std::string GetValueText(OverflowSafeInt64 value) const
	{
		return GetString(this->format_str_y_axis == STR_JUST_CURRENCY_SHORT ? STR_JUST_CURRENCY_LONG : this->format_str_y_axis, value);
	}

	/**
	 * Month and year of a value.
	 * @param index Index of the value.
	 * @return The month and the year.
	 */
	std::pair<TimerGameEconomy::Month, TimerGameEconomy::Year> GetValueDate(int index) const
	{
		const int months = this->month + index * this->month_increment;
		const int years = (months - (months < 0 ? 11 : 0)) / 12;
		return {static_cast<TimerGameEconomy::Month>(months - years * 12), this->year + years};
	}

	/**
	 * Number below a value of a graph without dates.
	 * @param index Index of the value.
	 * @return The number.
	 */
	int GetValueLabel(int index) const { return this->x_values_increment * (this->x_values_reversed ? this->num_on_x_axis - index : index + 1); }

	/** The grid of a graph: round numbers at every line. */
	struct Grid {
		int64_t step = 1; ///< Difference between two lines.
		int above = 1; ///< Lines above zero.
		int below = 0; ///< Lines below zero.
		int Lines() const { return this->above + this->below; }
	};

	/**
	 * Get the grid that holds all the data in view. Hidden data is ignored to show smaller values in better detail.
	 * @param max_lines Most lines that fit.
	 * @return The grid.
	 */
	Grid GetGrid(int max_lines) const
	{
		double high = 0, low = 0; // Always include zero in the shown range.
		for (const DataSet &dataset : this->data) {
			if (!this->IsShown(dataset)) continue;
			for (int slot = 0; slot < this->GetViewCount(); slot++) {
				for (bool before : {false, true}) {
					if (before && !this->IsComparing()) continue;
					if (auto v = this->GetValue(dataset, this->GetValueIndex(slot, before)); v.has_value()) {
						high = std::max(high, static_cast<double>(v->base()));
						low = std::min(low, static_cast<double>(v->base()));
					}
				}
			}
		}
		max_lines = std::max(2, max_lines);
		if (high == 0 && low == 0) return {1, max_lines, 0};
		/* Prevent showing values too close to the graph limits. */
		high *= 1.03;
		low *= 1.03;
		double step = GetNiceChartStep((high - low) / max_lines);
		while (std::ceil(high / step) + std::ceil(-low / step) > max_lines) step = GetNiceChartStep(step * 1.01);
		step = std::min(step, INT64_MAX_IN_DOUBLE / (max_lines + 1));
		return {static_cast<int64_t>(step), static_cast<int>(std::ceil(high / step)), static_cast<int>(std::ceil(-low / step))};
	}

	/**
	 * Draw the graph as a pie.
	 * @param r Where to draw it.
	 */
	void DrawPie(const Rect &r) const
	{
		GfxFillRect(r, GRAPH_BASE_COLOUR);

		/* The ranges are different measures of the same thing: only the first one shown. */
		uint8_t range = UINT8_MAX;
		for (const DataSet &dataset : this->data) if (!HasBit(this->excluded_range, dataset.range_bit)) range = std::min(range, dataset.range_bit);

		std::vector<ChartRow> rows;
		for (const DataSet &dataset : this->data) {
			if (dataset.range_bit != range || !this->IsInPie(dataset)) continue;
			OverflowSafeInt64 sum = 0;
			for (int slot = 0; slot < this->GetViewCount(); slot++) {
				auto v = this->GetValue(dataset, this->GetValueIndex(slot));
				if (!v.has_value()) continue;
				sum = this->pie_value == PieValue::Last ? *v : sum + *v;
			}
			rows.push_back({dataset.colour, this->GetDatasetName(dataset), static_cast<double>(sum.base()), this->GetValueText(sum)});
		}

		std::string title = GetString(this->pie_value == PieValue::Last ? STR_CHART_PIE_LAST : STR_CHART_PIE_SUM, this->GetViewCount());
		if (range != UINT8_MAX && !this->ranges.empty()) title = fmt::format("{}: {}", StrMakeValid(GetString(this->ranges[range].label), {}), title);
		Rect rest = r;
		DrawString(r.Shrink(ScaleGUITrad(4)), title, TextColour::White, AlignmentH::Centre, false, FontSize::Small);
		rest.top += GetCharacterHeight(FontSize::Small) + ScaleGUITrad(4);
		DrawChartPie(rest, std::move(rows), GetString(STR_CHART_PIE_OTHERS), GRAPH_BASE_COLOUR);
	}

	/**
	 * Is a dataset a part of the pie?
	 * @param dataset The dataset.
	 * @return True when it is.
	 */
	virtual bool IsInPie(const DataSet &dataset) const { return !this->IsExcluded(dataset); }

	/**
	 * Did the player hide a dataset, or is it about something that does not exist?
	 * @param dataset The dataset.
	 * @return Whether it is hidden.
	 */
	virtual bool IsExcluded(const DataSet &dataset) const { return HasBit(this->excluded_data, dataset.exclude_bit); }

	/**
	 * Actually draw the graph.
	 * @param r the rectangle of the data field of the graph
	 */
	void DrawGraph(Rect r) const
	{
		/* the colours and cost array of GraphDrawer must accommodate
		 * both values for cargo and companies. So if any are higher, quit */
		static_assert(GRAPH_MAX_DATASETS >= (int)NUM_CARGO && GRAPH_MAX_DATASETS >= (int)MAX_COMPANIES);
		assert(this->num_vert_lines > 0);

		const bool rtl = _current_text_dir == TD_RTL;
		const ChartStyle style = this->GetStyle();
		this->plot = {};

		if (style == ChartStyle::Pie) {
			this->DrawPie(r.Shrink(ScaleGUITrad(5)));
			return;
		}

		/* Rect r will be adjusted to contain just the graph, with labels being
		 * placed outside the area. */
		r.top    += ScaleGUITrad(5) + GetCharacterHeight(FontSize::Small) / 2;
		r.bottom -= (this->draw_dates ? 2 : 1) * GetCharacterHeight(FontSize::Small) + ScaleGUITrad(4);
		r.left   += ScaleGUITrad(rtl ? 5 : 9);
		r.right  -= ScaleGUITrad(rtl ? 9 : 5);

		/* Initial number of horizontal lines. */
		int num_hori_lines = 160 / ScaleGUITrad(MIN_GRID_PIXEL_SIZE);
		/* For the rest of the height, the number of horizontal lines will increase more slowly. */
		int resize = (r.bottom - r.top - 160) / (2 * ScaleGUITrad(MIN_GRID_PIXEL_SIZE));
		if (resize > 0) num_hori_lines += resize;

		const Grid grid = this->GetGrid(num_hori_lines);
		num_hori_lines = grid.Lines();
		auto y_label = [&](int line) { return GetString(STR_GRAPH_Y_LABEL, this->format_str_y_axis, (grid.above - line) * grid.step); };

		int label_width = 0;
		for (int i = 0; i <= num_hori_lines; i++) label_width = std::max<int>(label_width, GetStringBoundingBox(y_label(i)).width);
		if (rtl) {
			r.right -= label_width;
		} else {
			r.left += label_width;
		}

		const int slots = this->GetViewCount();
		const int x_step = (r.right - r.left) / slots;
		const int y_sep = (r.bottom - r.top) / num_hori_lines;
		if (x_step <= 0 || y_sep <= 0) return;

		/* Redetermine right and bottom edge of graph to fit with the integer
		 * separation values. */
		if (rtl) {
			r.left = r.right - x_step * slots;
		} else {
			r.right = r.left + x_step * slots;
		}
		r.bottom = r.top + y_sep * num_hori_lines;
		this->plot = {r.left, r.right, x_step};

		const int zero_y = r.top + y_sep * grid.above;
		auto slot_left = [&](int slot) { return rtl ? r.right - (slot + 1) * x_step : r.left + slot * x_step; };
		auto value_y = [&](OverflowSafeInt64 value) {
			return Clamp(zero_y - static_cast<int>(std::lround(static_cast<double>(value.base()) / grid.step * y_sep)), r.top, r.bottom);
		};

		/* Draw the background of the graph itself, and the period below the mouse. */
		GfxFillRect(r.left, r.top, r.right, r.bottom, GRAPH_BASE_COLOUR);
		const bool hovering = this->hover_slot >= 0 && this->hover_slot < slots;
		if (hovering) GfxFillRect(slot_left(this->hover_slot), r.top, slot_left(this->hover_slot) + x_step, r.bottom, GRAPH_GRID_COLOUR);

		/* Draw the grid lines. */
		const int gridline_width = WidgetDimensions::scaled.bevel.top;
		for (int i = 1; i <= slots; i++) {
			PixelColour grid_colour = GRAPH_GRID_COLOUR;
			/* If using wallclock units, we separate periods with a lighter line; else the years. */
			if (this->draw_dates) {
				if (const int next = this->GetValueIndex(i); next > 0 && next <= this->num_on_x_axis && this->GetValueDate(next).first == 0) grid_colour = GRAPH_YEAR_LINE_COLOUR;
			} else if (TimerGameEconomy::UsingWallclockUnits() && (this->GetViewFirst() + i) % 4 == 0) {
				grid_colour = GRAPH_YEAR_LINE_COLOUR;
			}
			const int x = rtl ? r.right - i * x_step : r.left + i * x_step;
			GfxFillRect(x, r.top, x + gridline_width - 1, r.bottom, grid_colour);
		}
		for (int i = 0; i <= num_hori_lines; i++) {
			const int y = r.top + i * y_sep;
			if (rtl) {
				GfxFillRect(r.right + 1, y, r.right + ScaleGUITrad(3), y + gridline_width - 1, GRAPH_AXIS_LINE_COLOUR);
			} else {
				GfxFillRect(r.left - ScaleGUITrad(3), y, r.left - 1, y + gridline_width - 1, GRAPH_AXIS_LINE_COLOUR);
			}
			GfxFillRect(r.left, y, r.right + gridline_width - 1, y + gridline_width - 1, GRAPH_GRID_COLOUR);
		}

		/* Draw the y axis and the x axis. */
		GfxFillRect(r.left, r.top, r.left + gridline_width - 1, r.bottom + gridline_width - 1, GRAPH_AXIS_LINE_COLOUR);
		GfxFillRect(r.left, zero_y, r.right + gridline_width - 1, zero_y + gridline_width - 1, GRAPH_ZERO_LINE_COLOUR);

		if (this->num_on_x_axis == 0) return;

		/* draw text strings on the y axis */
		for (int i = 0; i <= num_hori_lines; i++) {
			const int y = r.top + i * y_sep - GetCharacterHeight(FontSize::Small) / 2;
			if (rtl) {
				DrawString(r.right + ScaleGUITrad(4), r.right + label_width + ScaleGUITrad(4), y, y_label(i), GRAPH_AXIS_LABEL_COLOUR, AlignmentH::ForceRight);
			} else {
				DrawString(r.left - label_width - ScaleGUITrad(4), r.left - ScaleGUITrad(4), y, y_label(i), GRAPH_AXIS_LABEL_COLOUR, AlignmentH::ForceRight);
			}
		}

		/* Draw x-axis labels. */
		for (int slot = 0; slot < slots; slot++) {
			const int index = this->GetValueIndex(slot);
			if (index < 0 || index >= this->num_on_x_axis) continue;
			const int x = slot_left(slot), y = r.bottom + ScaleGUITrad(2);
			if (this->draw_dates) {
				const auto [mo, yr] = this->GetValueDate(index);
				DrawStringMultiLineWithClipping(x, x + x_step, y, this->height,
					GetString(mo == 0 ? STR_GRAPH_X_LABEL_MONTH_YEAR : STR_GRAPH_X_LABEL_MONTH, STR_MONTH_ABBREV_JAN + mo, yr),
					GRAPH_AXIS_LABEL_COLOUR, AlignmentH::Start);
			} else {
				DrawString(x + 1, x + x_step - 1, y, GetString(STR_GRAPH_Y_LABEL_NUMBER, this->GetValueLabel(index)), GRAPH_AXIS_LABEL_COLOUR, AlignmentH::Centre);
			}
		}

		/* The data in the order to draw it. Highlighted data goes after the rest so it appears on top. It is only
		 * drawn when highlight_state is set, otherwise it is invisible. */
		std::vector<std::pair<const DataSet *, PixelColour>> order;
		uint shown = 0;
		for (const DataSet &dataset : this->data) {
			if (!this->IsShown(dataset)) continue;
			shown++;
			if (dataset.exclude_bit != this->highlight_data && dataset.range_bit != this->highlight_range) order.emplace_back(&dataset, dataset.colour);
		}
		if (this->highlight_state) {
			for (const DataSet &dataset : this->data) {
				if (this->IsShown(dataset) && (dataset.exclude_bit == this->highlight_data || dataset.range_bit == this->highlight_range)) order.emplace_back(&dataset, PC_WHITE);
			}
		}

		const int linewidth = ScaleGUITrad(_settings_client.gui.graph_line_thickness);
		const int pointwidth = ScaleGUITrad(_settings_client.gui.graph_line_thickness + 1);

		if (style == ChartStyle::Bars) {
			/* Every dataset has its own place within the period, also while it blinks. */
			const int per_set = this->IsComparing() ? 2 : 1;
			const double bar = x_step * 0.84 / std::max(1U, shown * per_set);
			const int gap = bar >= 4 ? 1 : 0;
			for (const auto &[dataset, colour] : order) {
				int place = 0;
				for (const DataSet &other : this->data) {
					if (&other == dataset) break;
					if (this->IsShown(other)) place++;
				}
				for (int slot = 0; slot < slots; slot++) {
					for (int part = 0; part < per_set; part++) {
						const bool before = per_set == 2 && part == 0;
						auto v = this->GetValue(*dataset, this->GetValueIndex(slot, before));
						if (!v.has_value() || *v == 0) continue;
						const double left = slot_left(slot) + x_step * 0.08 + (place * per_set + part) * bar;
						DrawChartBar(static_cast<int>(left), static_cast<int>(left + bar) - 1 - gap, value_y(*v), zero_y, colour, before || dataset->dash != 0);
					}
				}
			}
		} else {
			/* Pieces of data without holes. */
			auto pieces = [&](const DataSet &dataset, bool before) {
				std::vector<std::vector<Point>> result;
				bool open = false;
				for (int slot = 0; slot < slots; slot++) {
					auto v = this->GetValue(dataset, this->GetValueIndex(slot, before));
					if (v.has_value()) {
						if (!open) result.emplace_back();
						result.back().emplace_back(slot_left(slot) + x_step / 2, value_y(*v));
					}
					open = v.has_value();
				}
				return result;
			};
			if (style == ChartStyle::Areas) {
				/* The highest first, so that none is hidden behind another. */
				auto top = order;
				auto highest = [&](const DataSet *dataset) {
					int64_t most = 0;
					for (int slot = 0; slot < slots; slot++) {
						if (auto v = this->GetValue(*dataset, this->GetValueIndex(slot)); v.has_value()) most = std::max<int64_t>(most, abs(*v).base());
					}
					return most;
				};
				std::vector<std::pair<int64_t, size_t>> heights;
				for (size_t i = 0; i < top.size(); i++) heights.emplace_back(highest(top[i].first), i);
				std::ranges::stable_sort(heights, std::greater{}, &std::pair<int64_t, size_t>::first);
				for (const auto &[height, i] : heights) {
					for (const auto &piece : pieces(*top[i].first, false)) DrawChartArea(SmoothChartCurve(piece), zero_y, top[i].second, GRAPH_BASE_COLOUR);
				}
			}
			for (const auto &[dataset, colour] : order) {
				if (this->IsComparing()) {
					for (const auto &piece : pieces(*dataset, true)) DrawChartCurve(style == ChartStyle::Lines ? piece : SmoothChartCurve(piece), colour, std::max(1, linewidth / 2), ScaleGUITrad(3));
				}
				for (const auto &piece : pieces(*dataset, false)) {
					DrawChartCurve(style == ChartStyle::Lines ? piece : SmoothChartCurve(piece), colour, linewidth, ScaleGUITrad(dataset->dash));
					if (style != ChartStyle::Lines && piece.size() > 1) continue;
					for (const Point &p : piece) GfxFillRect(p.x - pointwidth / 2, p.y - pointwidth / 2, p.x + pointwidth - pointwidth / 2, p.y + pointwidth - pointwidth / 2, colour);
				}
			}
		}

		if (hovering) this->DrawHover(r, slot_left(this->hover_slot) + x_step / 2, value_y);
	}

	/**
	 * Draw the exact values of the period below the mouse.
	 * @param r The graph.
	 * @param x Middle of the period.
	 * @param value_y Gives the height on the screen of a value.
	 */
	void DrawHover(const Rect &r, int x, auto value_y) const
	{
		static constexpr size_t MAX_ROWS = 12;
		const int index = this->GetValueIndex(this->hover_slot);
		const int index_before = this->GetValueIndex(this->hover_slot, true);
		auto period = [this](int i) {
			if (!this->draw_dates) return GetString(this->x_values_reversed ? STR_CHART_MINUTES_AGO : STR_JUST_COMMA, this->GetValueLabel(i));
			const auto [mo, yr] = this->GetValueDate(i);
			return this->month_increment >= 12 ? GetString(STR_JUST_INT, yr) : GetString(STR_CHART_MONTH, STR_MONTH_JAN + mo, yr);
		};

		std::vector<ChartRow> rows;
		for (const DataSet &dataset : this->data) {
			if (!this->IsShown(dataset)) continue;
			const auto v = this->GetValue(dataset, index);
			const auto before = this->IsComparing() ? this->GetValue(dataset, index_before) : std::nullopt;
			if (!v.has_value() && !before.has_value()) continue;
			std::string text = v.has_value() ? this->GetValueText(*v) : std::string{"-"};
			if (before.has_value()) {
				text = GetString(STR_CHART_VALUE_BEFORE, text, this->GetValueText(*before));
				if (v.has_value() && *before > 0) text += fmt::format(" {:+.0f}%", (static_cast<double>(v->base()) / before->base() - 1) * 100);
			}
			rows.push_back({dataset.colour, this->GetFullName(dataset), v.has_value() ? static_cast<double>(v->base()) : 0, std::move(text)});
			if (!v.has_value() || this->GetStyle() == ChartStyle::Bars) continue;
			const int y = value_y(*v), size = ScaleGUITrad(3);
			GfxFillRect(x - size, y - size, x + size, y + size, PC_WHITE);
			GfxFillRect(x - size + ScaleGUITrad(1), y - size + ScaleGUITrad(1), x + size - ScaleGUITrad(1), y + size - ScaleGUITrad(1), dataset.colour);
		}
		if (rows.empty()) return;
		std::ranges::stable_sort(rows, std::greater{}, &ChartRow::value);
		std::string more;
		if (rows.size() > MAX_ROWS) {
			more = GetString(STR_CHART_MORE, rows.size() - MAX_ROWS);
			rows.resize(MAX_ROWS);
		}
		std::string title = period(index);
		if (this->IsComparing() && index_before >= 0) title = GetString(STR_CHART_VALUE_BEFORE, title, period(index_before));
		DrawChartTooltip(r, x, title, rows, more);
	}

	/**
	 * Period below the mouse.
	 * @param x Place in the window.
	 * @return The period, counted from the first in view; or -1.
	 */
	int GetSlotAt(int x) const
	{
		if (this->plot.step <= 0 || !IsInsideMM(x, this->plot.left, this->plot.right)) return -1;
		return (_current_text_dir == TD_RTL ? this->plot.right - 1 - x : x - this->plot.left) / this->plot.step;
	}

	BaseGraphWindow(WindowDesc &desc, StringID format_str_y_axis) :
			Window(desc),
			format_str_y_axis(format_str_y_axis)
	{
		SetWindowDirty(WindowClass::GraphLegend, 0);
	}

	const IntervalTimer<TimerWindow> blink_interval = {TIMER_BLINK_INTERVAL, [this](auto) {
		/* If nothing is highlighted then no redraw is needed. */
		if (this->highlight_data == UINT8_MAX && this->highlight_range == UINT8_MAX) return;

		/* Toggle the highlight state and redraw. */
		this->highlight_state = !this->highlight_state;
		this->SetDirty();
	}};

	void UpdateMatrixSize(WidgetID widget, Dimension &size, Dimension &resize, auto labels)
	{
		size = {};
		for (const StringID &str : labels) {
			size = maxdim(size, GetStringBoundingBox(str, FontSize::Small));
		}

		size.width += WidgetDimensions::scaled.framerect.Horizontal();
		size.height += WidgetDimensions::scaled.framerect.Vertical();

		/* Set fixed height for number of ranges. */
		size.height *= static_cast<uint>(std::size(labels));

		resize.width = 0;
		resize.height = 0;
		this->GetWidget<NWidgetCore>(widget)->SetMatrixDimension(1, ClampTo<uint32_t>(std::size(labels)));
	}

public:
	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_GRAPH_RANGE_MATRIX:
				this->UpdateMatrixSize(widget, size, resize, this->ranges | std::views::transform(&GraphRange::label));
				break;

			case WID_GRAPH_SCALE_MATRIX:
				this->UpdateMatrixSize(widget, size, resize, this->scales | std::views::transform(&GraphScale::label));
				break;

			case WID_GRAPH_GRAPH: {
				uint x_label_width = 0;

				/* Draw x-axis labels and markings for graphs based on financial quarters and years.  */
				if (this->draw_dates) {
					uint yr = GetParamMaxValue(this->year.base(), 4, FontSize::Small);
					for (uint mo = 0; mo < 12; ++mo) {
						x_label_width = std::max(x_label_width, GetStringBoundingBox(GetString(mo == 0 ? STR_GRAPH_X_LABEL_MONTH_YEAR : STR_GRAPH_X_LABEL_MONTH, STR_MONTH_ABBREV_JAN + mo, yr)).width);
					}
				} else {
					/* Draw x-axis labels for graphs not based on quarterly performance (cargo payment rates). */
					uint64_t max_value = GetParamMaxValue((this->num_on_x_axis + 1) * this->x_values_increment, 0, FontSize::Small);
					x_label_width = GetStringBoundingBox(GetString(STR_GRAPH_Y_LABEL_NUMBER, max_value)).width;
				}

				uint y_label_width = GetStringBoundingBox(GetString(STR_GRAPH_Y_LABEL, this->format_str_y_axis, INT64_MAX)).width;

				size.width  = std::max<uint>(size.width,  ScaleGUITrad(5) + y_label_width + this->num_vert_lines * (x_label_width + ScaleGUITrad(5)) + ScaleGUITrad(9));
				size.height = std::max<uint>(size.height, ScaleGUITrad(5) + (1 + MIN_GRAPH_NUM_LINES_Y * 2 + (this->draw_dates ? 3 : 1)) * GetCharacterHeight(FontSize::Small) + ScaleGUITrad(4));
				size.height = std::max<uint>(size.height, size.width / 3);
				break;
			}

			default: break;
		}
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_GRAPH_RANGE_MATRIX) return false;

		int row = GetRowFromWidget(pt.y, widget, 0, GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical());
		if (row == INT_MAX) return false;

		GuiShowTooltips(this, GetEncodedString(this->ranges[row].tooltip), close_cond);
		return true;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_GRAPH_GRAPH:
				this->DrawGraph(r);
				break;

			case WID_GRAPH_RANGE_MATRIX: {
				uint line_height = GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical();
				uint index = 0;
				Rect line = r.WithHeight(line_height);
				for (const auto &[label, tooltip] : this->ranges) {
					bool lowered = !HasBit(this->excluded_range, index) && !HasBit(this->masked_range, index);

					/* Redraw frame if lowered */
					if (lowered) DrawFrameRect(line, Colours::Brown, FrameFlag::Lowered);

					const Rect text = line.Shrink(WidgetDimensions::scaled.framerect);
					DrawString(text, label, (this->highlight_state && this->highlight_range == index) ? TextColour::White : TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle}, false, FontSize::Small);

					if (HasBit(this->masked_range, index)) {
						GfxFillRect(line.Shrink(WidgetDimensions::scaled.bevel), GetColourGradient(Colours::Brown, Shade::Darker), FillRectMode::Checker);
					}

					line = line.Translate(0, line_height);
					++index;
				}
				break;
			}

			case WID_GRAPH_SCALE_MATRIX: {
				uint line_height = GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical();
				uint8_t selected_month_increment = this->scales[this->selected_scale].month_increment;
				Rect line = r.WithHeight(line_height);
				for (const auto &scale : this->scales) {
					/* Redraw frame if selected */
					if (selected_month_increment == scale.month_increment) DrawFrameRect(line, Colours::Brown, FrameFlag::Lowered);

					DrawString(line.Shrink(WidgetDimensions::scaled.framerect), scale.label, TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle}, false, FontSize::Small);

					line = line.Translate(0, line_height);
				}
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		/* Clicked on legend? */
		switch (widget) {
			case WID_GRAPH_KEY_BUTTON:
				ShowGraphLegend();
				break;

			case WID_GRAPH_RANGE_MATRIX: {
				int row = GetRowFromWidget(pt.y, widget, 0, GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical());

				if (HasBit(this->masked_range, row)) break;
				ToggleBit(this->excluded_range, row);
				SndClickBeep();
				this->SetDirty();
				break;
			}

			case WID_GRAPH_SCALE_MATRIX: {
				int row = GetRowFromWidget(pt.y, widget, 0, GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical());
				const auto &scale = this->scales[row];
				if (this->selected_scale != row) {
					this->selected_scale = row;
					this->month_increment = scale.month_increment;
					this->x_values_increment = scale.x_values_increment;
					this->InvalidateData();
				}
				break;
			}

			case WID_GRAPH_STYLE: {
				static constexpr StringID STYLES[] = {STR_CHART_STYLE_LINES, STR_CHART_STYLE_SMOOTH, STR_CHART_STYLE_AREAS, STR_CHART_STYLE_BARS, STR_CHART_STYLE_PIE};
				static_assert(std::size(STYLES) == to_underlying(ChartStyle::End));
				ShowDropDownMenu(this, STYLES, to_underlying(this->GetStyle()), WID_GRAPH_STYLE, this->pie_value == PieValue::None ? 1U << to_underlying(ChartStyle::Pie) : 0, 0);
				break;
			}

			case WID_GRAPH_COMPARE:
				if (!this->CanCompare()) break;
				BaseGraphWindow::compare = !BaseGraphWindow::compare;
				this->zoom_count = 0;
				this->hover_slot = -1;
				SndClickBeep();
				MarkWholeScreenDirty();
				break;

			case WID_GRAPH_GRAPH:
				if (click_count < 2) break;
				this->zoom_count = 0;
				this->hover_slot = -1;
				this->SetDirty();
				break;

			default: break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, [[maybe_unused]] int click_result) override
	{
		if (widget != WID_GRAPH_STYLE || !IsInsideMM(index, 0, to_underlying(ChartStyle::End))) return;
		_settings_client.gui.graph_style = static_cast<uint8_t>(index);
		MarkWholeScreenDirty();
	}

	/** The wheel zooms in and out around the period below the mouse; with Ctrl it moves through time. */
	void OnMouseWheel(int wheel, WidgetID widget) override
	{
		if (widget != WID_GRAPH_GRAPH) return;
		const int all = this->GetSlotCount(), count = this->GetViewCount(), first = this->GetViewFirst();
		if (IsCtrlPressed()) {
			if (count == all) return;
			this->zoom_first = static_cast<uint8_t>(Clamp(first + (wheel < 0 ? -1 : 1), 0, all - count));
		} else {
			const int wanted = Clamp(wheel < 0 ? count * 3 / 4 : count * 4 / 3 + 1, std::min<int>(MIN_ZOOM, all), all);
			if (wanted == count) return;
			const int at = this->hover_slot >= 0 && this->hover_slot < count ? this->hover_slot : count - 1;
			this->zoom_count = static_cast<uint8_t>(wanted == all ? 0 : wanted);
			this->zoom_first = static_cast<uint8_t>(Clamp(first + at - at * wanted / count, 0, all - wanted));
			this->hover_slot = Clamp(first + at - this->GetViewFirst(), 0, wanted - 1);
		}
		this->SetDirty();
	}

	void OnPaint() override
	{
		this->SetWidgetDisabledState(WID_GRAPH_COMPARE, !this->CanCompare());
		this->SetWidgetLoweredState(WID_GRAPH_COMPARE, this->IsComparing());
		this->DrawWidgets();
	}

	void OnMouseOver(Point pt, WidgetID widget) override
	{
		if (const int slot = widget == WID_GRAPH_GRAPH ? this->GetSlotAt(pt.x) : -1; slot != this->hover_slot) {
			this->hover_slot = slot;
			this->SetWidgetDirty(WID_GRAPH_GRAPH);
		}

		/* Test if a range should be highlighted. */
		uint8_t new_highlight_range = UINT8_MAX;
		if (widget == WID_GRAPH_RANGE_MATRIX) {
			int row = GetRowFromWidget(pt.y, widget, 0, GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical());
			if (!HasBit(this->excluded_range, row)) new_highlight_range = static_cast<uint8_t>(row);
		}

		/* Test if a dataset should be highlighted. */
		uint8_t new_highlight_data = UINT8_MAX;
		if (widget == WID_GRAPH_MATRIX) {
			auto dataset_index = this->GetDatasetIndex(pt.y);
			if (dataset_index.has_value() && !HasBit(this->excluded_data, *dataset_index)) new_highlight_data = *dataset_index;
		}

		if (this->highlight_data == new_highlight_data && this->highlight_range == new_highlight_range) return;

		/* Range or data set highlight has changed, set and redraw. */
		this->highlight_data = new_highlight_data;
		this->highlight_range = new_highlight_range;
		this->highlight_state = true;
		this->SetDirty();
	}

	void OnGameTick() override
	{
		this->UpdateStatistics(false);
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdateStatistics(true);
	}

	/**
	 * Update the statistics.
	 * @param initialize Initialize the data structure.
	 */
	virtual void UpdateStatistics(bool initialize) = 0;

	/**
	 * Get the dataset associated with a given Y-location within #WID_GRAPH_MATRIX.
	 * @param y The location along the Y-axis.
	 * @return The dataset index, or std::nullopt.
	 */
	virtual std::optional<uint8_t> GetDatasetIndex([[maybe_unused]] int y) { return std::nullopt; }
};

class BaseCompanyGraphWindow : public BaseGraphWindow {
public:
	BaseCompanyGraphWindow(WindowDesc &desc, StringID format_str_y_axis) : BaseGraphWindow(desc, format_str_y_axis) {}

	CompanyMask excluded_companies; ///< Companies that are not shown.

	bool IsExcluded(const DataSet &dataset) const override { return this->excluded_companies.Test(CompanyID{dataset.exclude_bit}); }

	void InitializeWindow(WindowNumber number)
	{
		/* Initialise the dataset */
		this->UpdateStatistics(true);

		this->CreateNestedTree();

		auto *wid = this->GetWidget<NWidgetCore>(WID_GRAPH_FOOTER);
		wid->SetString(TimerGameEconomy::UsingWallclockUnits() ? STR_GRAPH_LAST_72_MINUTES_TIME_LABEL : STR_EMPTY);

		this->FinishInitNested(number);
	}

	std::string GetDatasetName(const DataSet &dataset) const override
	{
		return GetString(STR_COMPANY_NAME, static_cast<CompanyID>(dataset.exclude_bit));
	}

	void UpdateStatistics(bool initialize) override
	{
		CompanyMask excluded_companies = _legend_excluded_companies;

		/* Exclude the companies which aren't valid */
		for (CompanyID c = CompanyID::Begin(); c < MAX_COMPANIES; ++c) {
			if (!Company::IsValidID(c)) excluded_companies.Set(c);
		}

		uint8_t nums = 0;
		for (const Company *c : Company::Iterate()) {
			nums = std::min(this->num_vert_lines, std::max(nums, c->num_valid_stat_ent));
		}

		int mo = (TimerGameEconomy::month / this->month_increment - nums) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		if (!initialize && this->excluded_companies == excluded_companies && this->num_on_x_axis == nums &&
				this->year == yr && this->month == mo) {
			/* There's no reason to get new stats */
			return;
		}

		this->excluded_companies = excluded_companies;
		this->num_on_x_axis = nums;
		this->year = yr;
		this->month = mo;

		this->data.clear();
		for (CompanyID k = CompanyID::Begin(); k < MAX_COMPANIES; ++k) {
			const Company *c = Company::GetIfValid(k);
			if (c == nullptr) continue;

			DataSet &dataset = this->data.emplace_back();
			dataset.colour = GetCompanyShade(c, Shade::Lighter);
			dataset.exclude_bit = k.base();

			for (int j = this->num_on_x_axis, i = 0; --j >= 0;) {
				if (j >= c->num_valid_stat_ent) {
					dataset.values[i] = INVALID_DATAPOINT;
				} else {
					/* Ensure we never assign INVALID_DATAPOINT, as that has another meaning.
					 * Instead, use the value just under it. Hopefully nobody will notice. */
					dataset.values[i] = std::min(GetGraphData(c, j), INVALID_DATAPOINT - 1);
				}
				i++;
			}
		}
	}

	/**
	 * Get the data to show in the graph for a given company at a location along the X-axis.
	 * @param c The company.
	 * @param j The location along the X-axis.
	 * @return The value to show in the graph.
	 */
	virtual OverflowSafeInt64 GetGraphData(const Company *c, int j) = 0;
};


/********************/
/* OPERATING PROFIT */
/********************/

struct OperatingProfitGraphWindow : BaseCompanyGraphWindow {
	OperatingProfitGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCompanyGraphWindow(desc, STR_JUST_CURRENCY_SHORT)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->InitializeWindow(window_number);
	}

	OverflowSafeInt64 GetGraphData(const Company *c, int j) override
	{
		return c->old_economy[j].income + c->old_economy[j].expenses;
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_operating_profit_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_OPERATING_PROFIT_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_KEY_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_GRAPH_KEY_BUTTON, STR_GRAPH_KEY_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(576, 160), SetFill(1, 1), SetResize(1, 1),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the operating profit graph window. */
static WindowDesc _operating_profit_desc(
	WindowPosition::Automatic, "graph_operating_profit", 0, 0,
	WindowClass::OperatingProfitGraph, WindowClass::None,
	{},
	_nested_operating_profit_widgets
);


void ShowOperatingProfitGraph()
{
	AllocateWindowDescFront<OperatingProfitGraphWindow>(_operating_profit_desc, 0);
}


/****************/
/* INCOME GRAPH */
/****************/

struct IncomeGraphWindow : BaseCompanyGraphWindow {
	IncomeGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCompanyGraphWindow(desc, STR_JUST_CURRENCY_SHORT)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->InitializeWindow(window_number);
	}

	OverflowSafeInt64 GetGraphData(const Company *c, int j) override
	{
		return c->old_economy[j].income;
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_income_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_INCOME_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_KEY_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_GRAPH_KEY_BUTTON, STR_GRAPH_KEY_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(576, 128), SetFill(1, 1), SetResize(1, 1),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the income graph window. */
static WindowDesc _income_graph_desc(
	WindowPosition::Automatic, "graph_income", 0, 0,
	WindowClass::IncomeGraph, WindowClass::None,
	{},
	_nested_income_graph_widgets
);

void ShowIncomeGraph()
{
	AllocateWindowDescFront<IncomeGraphWindow>(_income_graph_desc, 0);
}

/*******************/
/* DELIVERED CARGO */
/*******************/

struct DeliveredCargoGraphWindow : BaseCompanyGraphWindow {
	DeliveredCargoGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCompanyGraphWindow(desc, STR_JUST_COMMA)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->InitializeWindow(window_number);
	}

	OverflowSafeInt64 GetGraphData(const Company *c, int j) override
	{
		return c->old_economy[j].delivered_cargo.GetSum<OverflowSafeInt64>();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_delivered_cargo_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_CARGO_DELIVERED_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_KEY_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_GRAPH_KEY_BUTTON, STR_GRAPH_KEY_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(576, 128), SetFill(1, 1), SetResize(1, 1),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the delivered cargo graph window. */
static WindowDesc _delivered_cargo_graph_desc(
	WindowPosition::Automatic, "graph_delivered_cargo", 0, 0,
	WindowClass::DeliveredCargoGraph, WindowClass::None,
	{},
	_nested_delivered_cargo_graph_widgets
);

void ShowDeliveredCargoGraph()
{
	AllocateWindowDescFront<DeliveredCargoGraphWindow>(_delivered_cargo_graph_desc, 0);
}

/***********************/
/* PERFORMANCE HISTORY */
/***********************/

struct PerformanceHistoryGraphWindow : BaseCompanyGraphWindow {
	PerformanceHistoryGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCompanyGraphWindow(desc, STR_JUST_COMMA)
	{
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->InitializeWindow(window_number);
	}

	OverflowSafeInt64 GetGraphData(const Company *c, int j) override
	{
		return c->old_economy[j].performance_history;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_PHG_DETAILED_PERFORMANCE) ShowPerformanceRatingDetail();
		this->BaseGraphWindow::OnClick(pt, widget, click_count);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_performance_history_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_COMPANY_PERFORMANCE_RATINGS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_PHG_DETAILED_PERFORMANCE), SetMinimalSize(50, 0), SetStringTip(STR_PERFORMANCE_DETAIL_KEY, STR_GRAPH_PERFORMANCE_DETAIL_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_KEY_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_GRAPH_KEY_BUTTON, STR_GRAPH_KEY_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(576, 224), SetFill(1, 1), SetResize(1, 1),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the performance history graph window. */
static WindowDesc _performance_history_desc(
	WindowPosition::Automatic, "graph_performance", 0, 0,
	WindowClass::PerformanceGraph, WindowClass::None,
	{},
	_nested_performance_history_widgets
);

void ShowPerformanceHistoryGraph()
{
	AllocateWindowDescFront<PerformanceHistoryGraphWindow>(_performance_history_desc, 0);
}

/*****************/
/* COMPANY VALUE */
/*****************/

struct CompanyValueGraphWindow : BaseCompanyGraphWindow {
	CompanyValueGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCompanyGraphWindow(desc, STR_JUST_CURRENCY_SHORT)
	{
		this->pie_value = PieValue::Last;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->InitializeWindow(window_number);
	}

	OverflowSafeInt64 GetGraphData(const Company *c, int j) override
	{
		return c->old_economy[j].company_value;
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_company_value_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_COMPANY_VALUES_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_KEY_BUTTON), SetMinimalSize(50, 0), SetStringTip(STR_GRAPH_KEY_BUTTON, STR_GRAPH_KEY_TOOLTIP),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(576, 224), SetFill(1, 1), SetResize(1, 1),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the company value graph window. */
static WindowDesc _company_value_graph_desc(
	WindowPosition::Automatic, "graph_company_value", 0, 0,
	WindowClass::CompanyValueGraph, WindowClass::None,
	{},
	_nested_company_value_graph_widgets
);

void ShowCompanyValueGraph()
{
	AllocateWindowDescFront<CompanyValueGraphWindow>(_company_value_graph_desc, 0);
}

struct BaseCargoGraphWindow : BaseGraphWindow {
	Scrollbar *vscroll = nullptr; ///< Cargo list scrollbar.
	uint line_height = 0; ///< Pixel height of each cargo type row.
	uint legend_width = 0; ///< Width of legend 'blob'.

	CargoTypes cargo_types{}; ///< Cargo types that can be selected.

	BaseCargoGraphWindow(WindowDesc &desc, StringID format_str_y_axis) : BaseGraphWindow(desc, format_str_y_axis) {}

	void InitializeWindow(WindowNumber number, StringID footer_wallclock = STR_NULL, StringID footer_calendar = STR_NULL)
	{
		this->CreateNestedTree();

		this->excluded_range = this->masked_range;
		this->cargo_types = this->GetCargoTypes(number);

		this->vscroll = this->GetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR);
		this->vscroll->SetCount(this->cargo_types.Count());

		auto *wid = this->GetWidget<NWidgetCore>(WID_GRAPH_FOOTER);
		wid->SetString(TimerGameEconomy::UsingWallclockUnits() ? footer_wallclock : footer_calendar);

		this->FinishInitNested(number);

		/* Initialise the dataset */
		this->InvalidateData();
	}

	/**
	 * Get the CargoTypes to show in this window.
	 * @param number The unique identifier of the window.
	 * @return The cargo types to show.
	 */
	virtual CargoTypes GetCargoTypes(WindowNumber number) const = 0;

	/**
	 * Get a reference to the cargo types that should not be shown.
	 * @return Reference to the cargo type mask to excluded from drawing.
	 */
	virtual CargoTypes &GetExcludedCargoTypes() const = 0;

	std::string GetDatasetName(const DataSet &dataset) const override
	{
		return GetString(CargoSpec::Get(static_cast<CargoType>(dataset.exclude_bit))->name);
	}

	std::optional<uint8_t> GetDatasetIndex(int y) override
	{
		int row = this->vscroll->GetScrolledRowFromWidget(y, this, WID_GRAPH_MATRIX);
		if (row >= this->vscroll->GetCount()) return std::nullopt;

		for (const CargoSpec *cs : _sorted_cargo_specs) {
			if (!this->cargo_types.Test(cs->Index())) continue;
			if (row-- > 0) continue;

			return cs->Index();
		}

		return std::nullopt;
	}

	void OnInit() override
	{
		/* Width of the legend blob. */
		this->legend_width = GetCharacterHeight(FontSize::Small) * 9 / 6;
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::UpdateWidgetSize(widget, size, padding, fill, resize);
			return;
		}

		size.height = GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical();

		for (CargoType cargo_type : this->cargo_types) {
			const CargoSpec *cs = CargoSpec::Get(cargo_type);

			Dimension d = GetStringBoundingBox(GetString(STR_GRAPH_CARGO_PAYMENT_CARGO, cs->name));
			d.width += this->legend_width + WidgetDimensions::scaled.hsep_normal; // colour field
			d.width += WidgetDimensions::scaled.framerect.Horizontal();
			d.height += WidgetDimensions::scaled.framerect.Vertical();
			size = maxdim(d, size);
		}

		this->line_height = size.height;
		size.height = this->line_height * 11; /* Default number of cargo types in most climates. */
		resize.width = 0;
		fill.height = resize.height = this->line_height;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::DrawWidget(r, widget);
			return;
		}

		bool rtl = _current_text_dir == TD_RTL;

		int pos = this->vscroll->GetPosition();
		int max = pos + this->vscroll->GetCapacity();

		Rect line = r.WithHeight(this->line_height);

		for (const CargoSpec *cs : _sorted_cargo_specs) {
			if (!this->cargo_types.Test(cs->Index())) continue;

			if (pos-- > 0) continue;
			if (--max < 0) break;

			bool lowered = !CargoTypes{this->excluded_data}.Test(cs->Index());

			/* Redraw frame if lowered */
			if (lowered) DrawFrameRect(line, Colours::Brown, FrameFlag::Lowered);

			const Rect text = line.Shrink(WidgetDimensions::scaled.framerect);

			/* Cargo-colour box with outline */
			const Rect cargo = text.WithWidth(this->legend_width, rtl);
			GfxFillRect(cargo, PC_BLACK);
			PixelColour pc = cs->legend_colour;
			if (this->highlight_data == cs->Index()) pc = this->highlight_state ? PC_WHITE : PC_BLACK;
			GfxFillRect(cargo.Shrink(WidgetDimensions::scaled.bevel), pc);

			/* Cargo name */
			DrawString(text.Indent(this->legend_width + WidgetDimensions::scaled.hsep_normal, rtl), GetString(STR_GRAPH_CARGO_PAYMENT_CARGO, cs->name));

			line = line.Translate(0, this->line_height);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_GRAPH_ENABLE_CARGOES:
				/* Remove all cargoes from the excluded lists. */
				this->GetExcludedCargoTypes() = {};
				this->excluded_data = this->GetExcludedCargoTypes().base();
				this->SetDirty();
				break;

			case WID_GRAPH_DISABLE_CARGOES: {
				/* Add all cargoes to the excluded lists. */
				this->GetExcludedCargoTypes() = this->cargo_types;
				this->excluded_data = this->GetExcludedCargoTypes().base();
				this->SetDirty();
				break;
			}

			case WID_GRAPH_MATRIX: {
				int row = this->vscroll->GetScrolledRowFromWidget(pt.y, this, WID_GRAPH_MATRIX);
				if (row >= this->vscroll->GetCount()) return;

				SndClickBeep();

				for (const CargoSpec *cs : _sorted_cargo_specs) {
					if (!this->cargo_types.Test(cs->Index())) continue;
					if (row-- > 0) continue;

					this->GetExcludedCargoTypes().Flip(cs->Index());
					this->excluded_data = this->GetExcludedCargoTypes().base();
					this->SetDirty();
					break;
				}
				break;
			}

			default:
				this->BaseGraphWindow::OnClick(pt, widget, click_count);
				break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_GRAPH_MATRIX);
	}

	/** Timer to periodically refresh the available cargo types. */
	const IntervalTimer<TimerGameCalendar> update_cargo_types_interval = {{TimerGameCalendar::Trigger::Day, TimerGameCalendar::Priority::None}, [this](auto) {
		/* A closed window stays until the next redraw, but its station, town or industry may be gone. */
		if (*this->z_position == nullptr) return;
		CargoTypes new_cargo_types = this->GetCargoTypes(this->window_number);
		if (new_cargo_types == this->cargo_types) return;

		this->cargo_types = new_cargo_types;
		this->vscroll->SetCount(this->cargo_types.Count());

		this->InvalidateData(0, false);
	}};
};

/*****************/
/* PAYMENT RATES */
/*****************/

struct PaymentRatesGraphWindow : BaseCargoGraphWindow {
	static inline CargoTypes excluded_cargo_types{};

	PaymentRatesGraphWindow(WindowDesc &desc, WindowNumber window_number) : BaseCargoGraphWindow(desc, STR_JUST_CURRENCY_SHORT)
	{
		this->num_on_x_axis = GRAPH_PAYMENT_RATE_STEPS;
		this->num_vert_lines = GRAPH_PAYMENT_RATE_STEPS;
		this->draw_dates = false;

		this->x_values_reversed = false;
		/* The x-axis is labeled in either seconds or days. A day is two seconds, so we adjust the label if needed. */
		this->x_values_increment = (TimerGameEconomy::UsingWallclockUnits() ? PAYMENT_GRAPH_X_STEP_SECONDS : PAYMENT_GRAPH_X_STEP_DAYS);

		this->InitializeWindow(window_number, STR_GRAPH_CARGO_PAYMENT_RATES_SECONDS, STR_GRAPH_CARGO_PAYMENT_RATES_DAYS);
	}

	CargoTypes GetCargoTypes(WindowNumber) const override
	{
		return _standard_cargo_mask;
	}

	CargoTypes &GetExcludedCargoTypes() const override
	{
		return PaymentRatesGraphWindow::excluded_cargo_types;
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data Information about the changed data.
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdatePaymentRates();
	}

	/** Update the payment rates on a regular interval. */
	const IntervalTimer<TimerWindow> update_payment_interval = {std::chrono::seconds(3), [this](auto) {
		this->UpdatePaymentRates();
	}};

	void UpdateStatistics(bool) override {}

	/**
	 * Update the payment rates according to the latest information.
	 */
	void UpdatePaymentRates()
	{
		this->excluded_data = this->GetExcludedCargoTypes().base();

		this->data.clear();
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			DataSet &dataset = this->data.emplace_back();
			dataset.colour = cs->legend_colour;
			dataset.exclude_bit = cs->Index();

			for (uint j = 0; j != this->num_on_x_axis; j++) {
				dataset.values[j] = GetTransportedGoodsIncome(10, 20, j * 4 + 4, cs->Index());
			}
		}
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_cargo_payment_rates_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_GRAPH_CARGO_PAYMENT_RATES_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_HEADER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetStringTip(STR_GRAPH_CARGO_PAYMENT_RATES_TITLE), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_ENABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_ENABLE_ALL), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_DISABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_DISABLE_ALL), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_GRAPH_CARGO_PAYMENT_TOGGLE_CARGO), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the cargo payment rates graph window. */
static WindowDesc _cargo_payment_rates_desc(
	WindowPosition::Automatic, "graph_cargo_payment_rates", 0, 0,
	WindowClass::CargoPaymentRatesGraph, WindowClass::None,
	{},
	_nested_cargo_payment_rates_widgets
);


void ShowCargoPaymentRates()
{
	AllocateWindowDescFront<PaymentRatesGraphWindow>(_cargo_payment_rates_desc, 0);
}

/*****************************/
/* PERFORMANCE RATING DETAIL */
/*****************************/

struct PerformanceRatingDetailWindow : Window {
	static CompanyID company;
	CompanyMask companies = GetValidCompanies(); ///< The companies there are buttons for.
	int timeout = 0;
	uint score_info_left = 0;
	uint score_info_right = 0;
	uint bar_left = 0;
	uint bar_right = 0;
	uint bar_width = 0;
	uint bar_height = 0;
	uint score_detail_left = 0;
	uint score_detail_right = 0;

	PerformanceRatingDetailWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->UpdateCompanyStats();

		this->InitNested(window_number);
		this->OnInvalidateData(CompanyID::Invalid().base());
	}

	void UpdateCompanyStats()
	{
		/* Update all company stats with the current data
		 * (this is because _score_info is not saved to a savegame) */
		for (Company *c : Company::Iterate()) {
			UpdateCompanyRatingAndValue(c, false);
		}

		this->timeout = Ticks::DAY_TICKS * 5;
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_PRD_SCORE_FIRST:
				this->bar_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.fullbevel.Vertical();
				size.height = this->bar_height + WidgetDimensions::scaled.matrix.Vertical();

				uint score_info_width = 0;
				for (ScoreID i : EnumRange(ScoreID::End)) {
					score_info_width = std::max(score_info_width, GetStringBoundingBox(STR_PERFORMANCE_DETAIL_VEHICLES + to_underlying(i)).width);
				}
				score_info_width += GetStringBoundingBox(GetString(STR_JUST_COMMA, GetParamMaxValue(1000))).width + WidgetDimensions::scaled.hsep_wide;

				this->bar_width = GetStringBoundingBox(GetString(STR_PERFORMANCE_DETAIL_PERCENT, GetParamMaxValue(100))).width + WidgetDimensions::scaled.hsep_indent * 2; // Wide bars!

				/* At this number we are roughly at the max; it can become wider,
				 * but then you need at 1000 times more money. At that time you're
				 * not that interested anymore in the last few digits anyway.
				 * The 500 is because 999 999 500 to 999 999 999 are rounded to
				 * 1 000 M, and not 999 999 k. Use negative numbers to account for
				 * the negative income/amount of money etc. as well. */
				int max = -(999999999 - 500);

				/* Scale max for the display currency. Prior to rendering the value
				 * is converted into the display currency, which may cause it to
				 * raise significantly. We need to compensate for that since {{CURRCOMPACT}}
				 * is used, which can produce quite short renderings of very large
				 * values. Otherwise the calculated width could be too narrow.
				 * Note that it doesn't work if there was a currency with an exchange
				 * rate greater than max.
				 * When the currency rate is more than 1000, the 999 999 k becomes at
				 * least 999 999 M which roughly is equally long. Furthermore if the
				 * exchange rate is that high, 999 999 k is usually not enough anymore
				 * to show the different currency numbers. */
				if (GetCurrency().rate < 1000) max /= GetCurrency().rate;
				uint score_detail_width = GetStringBoundingBox(GetString(STR_PERFORMANCE_DETAIL_AMOUNT_CURRENCY, max, max)).width;

				size.width = WidgetDimensions::scaled.frametext.Horizontal() + score_info_width + WidgetDimensions::scaled.hsep_wide + this->bar_width + WidgetDimensions::scaled.hsep_wide + score_detail_width;
				uint left  = WidgetDimensions::scaled.frametext.left;
				uint right = size.width - WidgetDimensions::scaled.frametext.right;

				bool rtl = _current_text_dir == TD_RTL;
				this->score_info_left  = rtl ? right - score_info_width : left;
				this->score_info_right = rtl ? right : left + score_info_width;

				this->score_detail_left  = rtl ? left : right - score_detail_width;
				this->score_detail_right = rtl ? left + score_detail_width : right;

				this->bar_left  = left + (rtl ? score_detail_width : score_info_width) + WidgetDimensions::scaled.hsep_wide;
				this->bar_right = this->bar_left + this->bar_width - 1;
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		/* No need to draw when there's nothing to draw */
		if (this->company == CompanyID::Invalid()) return;

		if (IsInsideMM(widget, WID_PRD_COMPANY_FIRST, WID_PRD_COMPANY_LAST + 1)) {
			if (this->IsWidgetDisabled(widget)) return;
			CompanyID cid = (CompanyID)(widget - WID_PRD_COMPANY_FIRST);
			Dimension sprite_size = GetSpriteSize(SPR_COMPANY_ICON);
			DrawCompanyIcon(cid, CentreBounds(r.left, r.right, sprite_size.width), CentreBounds(r.top, r.bottom, sprite_size.height));
			return;
		}

		if (!IsInsideMM(widget, WID_PRD_SCORE_FIRST, WID_PRD_SCORE_LAST + 1)) return;

		ScoreID score_type = (ScoreID)(widget - WID_PRD_SCORE_FIRST);

		/* The colours used to show how the progress is going */
		PixelColour colour_done = GetColourGradient(Colours::Green, Shade::Normal);
		PixelColour colour_notdone = GetColourGradient(Colours::Red, Shade::Normal);

		/* Draw all the score parts */
		int64_t val    = _score_part[company][score_type];
		int64_t needed = _score_info[score_type].needed;
		int   score  = _score_info[score_type].score;

		/* ScoreID::Total has its own rules ;) */
		if (score_type == ScoreID::Total) {
			for (ScoreID i : EnumRange(ScoreID::End)) score += _score_info[i].score;
			needed = SCORE_MAX;
		}

		uint bar_top  = CentreBounds(r.top, r.bottom, this->bar_height);
		uint text_top = CentreBounds(r.top, r.bottom, GetCharacterHeight(FontSize::Normal));

		DrawString(this->score_info_left, this->score_info_right, text_top, STR_PERFORMANCE_DETAIL_VEHICLES + to_underlying(score_type));

		/* Draw the score */
		DrawString(this->score_info_left, this->score_info_right, text_top, GetString(STR_JUST_COMMA, score), TextColour::Black, AlignmentH::End);

		/* Calculate the %-bar */
		uint x = Clamp<int64_t>(val, 0, needed) * this->bar_width / needed;
		bool rtl = _current_text_dir == TD_RTL;
		if (rtl) {
			x = this->bar_right - x;
		} else {
			x = this->bar_left + x;
		}

		/* Draw the bar */
		if (x != this->bar_left)  GfxFillRect(this->bar_left, bar_top, x,               bar_top + this->bar_height - 1, rtl ? colour_notdone : colour_done);
		if (x != this->bar_right) GfxFillRect(x,              bar_top, this->bar_right, bar_top + this->bar_height - 1, rtl ? colour_done : colour_notdone);

		/* Draw it */
		DrawString(this->bar_left, this->bar_right, text_top, GetString(STR_PERFORMANCE_DETAIL_PERCENT, Clamp<int64_t>(val, 0, needed) * 100 / needed), TextColour::FromString, AlignmentH::Centre);

		/* ScoreID::Loan is inverted */
		if (score_type == ScoreID::Loan) val = needed - val;

		/* Draw the amount we have against what is needed
		 * For some of them it is in currency format */
		switch (score_type) {
			case ScoreID::MinProfit:
			case ScoreID::MinIncome:
			case ScoreID::MaxIncome:
			case ScoreID::Money:
			case ScoreID::Loan:
				DrawString(this->score_detail_left, this->score_detail_right, text_top, GetString(STR_PERFORMANCE_DETAIL_AMOUNT_CURRENCY, val, needed));
				break;
			default:
				DrawString(this->score_detail_left, this->score_detail_right, text_top, GetString(STR_PERFORMANCE_DETAIL_AMOUNT_INT, val, needed));
				break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		/* Check which button is clicked */
		if (IsInsideMM(widget, WID_PRD_COMPANY_FIRST, WID_PRD_COMPANY_LAST + 1)) {
			/* Is it no on disable? */
			if (!this->IsWidgetDisabled(widget)) {
				this->RaiseWidget(WID_PRD_COMPANY_FIRST + this->company);
				this->company = (CompanyID)(widget - WID_PRD_COMPANY_FIRST);
				this->LowerWidget(WID_PRD_COMPANY_FIRST + this->company);
				this->SetDirty();
			}
		}
	}

	void OnGameTick() override
	{
		/* Update the company score every 5 days */
		if (--this->timeout == 0) {
			this->UpdateCompanyStats();
			this->SetDirty();
		}
	}

	/**
	 * Some data on this window has become invalid.
	 * @param data the company ID of the company that is going to be removed
	 * @param gui_scope Whether the call is done from GUI scope. You may not do everything when not in GUI scope. See #InvalidateWindowData() for details.
	 */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->companies != GetValidCompanies()) {
			this->companies = GetValidCompanies();
			this->ReInit();
		}
		/* Disable the companies who are not active */
		for (CompanyID i = CompanyID::Begin(); i < MAX_COMPANIES; ++i) {
			this->SetWidgetDisabledState(WID_PRD_COMPANY_FIRST + i, !Company::IsValidID(i));
		}

		/* Check if the currently selected company is still active. */
		if (this->company != CompanyID::Invalid() && !Company::IsValidID(this->company)) {
			/* Raise the widget for the previous selection. */
			this->RaiseWidget(WID_PRD_COMPANY_FIRST + this->company);
			this->company = CompanyID::Invalid();
		}

		if (this->company == CompanyID::Invalid()) {
			for (const Company *c : Company::Iterate()) {
				this->company = c->index;
				break;
			}
		}

		/* Make sure the widget is lowered */
		if (this->company != CompanyID::Invalid()) {
			this->LowerWidget(WID_PRD_COMPANY_FIRST + this->company);
		}
	}
};

CompanyID PerformanceRatingDetailWindow::company = CompanyID::Invalid();

/*******************************/
/* INDUSTRY PRODUCTION HISTORY */
/*******************************/

struct IndustryProductionGraphWindow : BaseCargoGraphWindow {
	static constexpr GraphRange RANGE_LABELS[] = {
		{STR_GRAPH_INDUSTRY_RANGE_PRODUCED, STR_GRAPH_INDUSTRY_RANGE_PRODUCED_TOOLTIP},
		{STR_GRAPH_INDUSTRY_RANGE_TRANSPORTED, STR_GRAPH_INDUSTRY_RANGE_TRANSPORTED_TOOLTIP},
		{STR_GRAPH_INDUSTRY_RANGE_DELIVERED, STR_GRAPH_INDUSTRY_RANGE_DELIVERED_TOOLTIP},
		{STR_GRAPH_INDUSTRY_RANGE_WAITING, STR_GRAPH_INDUSTRY_RANGE_WAITING_TOOLTIP},
	};

	static inline CargoTypes excluded_cargo_types{};

	IndustryProductionGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCargoGraphWindow(desc, STR_JUST_COMMA)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();
		this->ranges = RANGE_LABELS;

		const Industry *i = Industry::Get(window_number);
		if (!i->IsCargoProduced()) this->masked_range = (1U << 0) | (1U << 1);
		if (!i->IsCargoAccepted()) this->masked_range = (1U << 2) | (1U << 3);

		this->InitializeWindow(window_number);
	}

	void OnInit() override
	{
		this->BaseCargoGraphWindow::OnInit();

		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	CargoTypes GetCargoTypes(WindowNumber window_number) const override
	{
		CargoTypes cargo_types{};
		const Industry *i = Industry::Get(window_number);
		for (const auto &a : i->accepted) {
			if (IsValidCargoType(a.cargo)) cargo_types.Set(a.cargo);
		}
		for (const auto &p : i->produced) {
			if (IsValidCargoType(p.cargo)) cargo_types.Set(p.cargo);
		}
		return cargo_types;
	}

	CargoTypes &GetExcludedCargoTypes() const override
	{
		return IndustryProductionGraphWindow::excluded_cargo_types;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) return GetString(STR_GRAPH_INDUSTRY_CAPTION, this->window_number);

		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		if (!initialize && this->excluded_data == this->GetExcludedCargoTypes().base() && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) {
			/* There's no reason to get new stats */
			return;
		}

		this->excluded_data = this->GetExcludedCargoTypes().base();
		this->year = yr;
		this->month = mo;

		const Industry *i = Industry::Get(this->window_number);

		this->data.clear();
		this->data.reserve(
			2 * std::ranges::count_if(i->produced, &IsValidCargoType, &Industry::ProducedCargo::cargo) +
			2 * std::ranges::count_if(i->accepted, &IsValidCargoType, &Industry::AcceptedCargo::cargo));

		for (const auto &p : i->produced) {
			if (!IsValidCargoType(p.cargo)) continue;
			const CargoSpec *cs = CargoSpec::Get(p.cargo);

			DataSet &produced = this->data.emplace_back();
			produced.colour = cs->legend_colour;
			produced.exclude_bit = cs->Index();
			produced.range_bit = 0;

			DataSet &transported = this->data.emplace_back();
			transported.colour = cs->legend_colour;
			transported.exclude_bit = cs->Index();
			transported.range_bit = 1;
			transported.dash = 2;

			FillFromHistory<GRAPH_NUM_MONTHS>(p.history, i->valid_history, *this->scales[this->selected_scale].history_range,
				Filler{{produced}, &Industry::ProducedHistory::production},
				Filler{{transported}, &Industry::ProducedHistory::transported});
		}

		for (const auto &a : i->accepted) {
			if (!IsValidCargoType(a.cargo)) continue;
			const CargoSpec *cs = CargoSpec::Get(a.cargo);

			DataSet &accepted = this->data.emplace_back();
			accepted.colour = cs->legend_colour;
			accepted.exclude_bit = cs->Index();
			accepted.range_bit = 2;
			accepted.dash = 1;

			DataSet &waiting = this->data.emplace_back();
			waiting.colour = cs->legend_colour;
			waiting.exclude_bit = cs->Index();
			waiting.range_bit = 3;
			waiting.dash = 4;

			FillFromHistory<GRAPH_NUM_MONTHS>(a.history.get(), i->valid_history, *this->scales[this->selected_scale].history_range,
				Filler{{accepted}, &Industry::AcceptedHistory::accepted},
				Filler{{waiting}, &Industry::AcceptedHistory::waiting});
		}

		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_industry_production_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_RANGE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_ENABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_ENABLE_ALL), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_DISABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_DISABLE_ALL), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_GRAPH_CARGO_PAYMENT_TOGGLE_CARGO), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the industry production graph window. */
static WindowDesc _industry_production_desc(
	WindowPosition::Automatic, "graph_industry_production", 0, 0,
	WindowClass::IndustryProductionGraph, WindowClass::IndustryView,
	{},
	_nested_industry_production_widgets
);

void ShowIndustryProductionGraph(WindowNumber window_number)
{
	AllocateWindowDescFront<IndustryProductionGraphWindow>(_industry_production_desc, window_number);
}

struct TownCargoGraphWindow : BaseCargoGraphWindow {
	static constexpr GraphRange RANGE_LABELS[] = {
		{STR_GRAPH_TOWN_RANGE_PRODUCED, STR_GRAPH_TOWN_RANGE_PRODUCED_TOOLTIP},
		{STR_GRAPH_TOWN_RANGE_TRANSPORTED, STR_GRAPH_TOWN_RANGE_TRANSPORTED_TOOLTIP},
		{STR_GRAPH_TOWN_RANGE_DELIVERED, STR_GRAPH_TOWN_RANGE_DELIVERED_TOOLTIP},
	};

	static inline CargoTypes excluded_cargo_types{};

	TownCargoGraphWindow(WindowDesc &desc, WindowNumber window_number) : BaseCargoGraphWindow(desc, STR_JUST_COMMA)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();
		this->ranges = RANGE_LABELS;

		this->InitializeWindow(window_number);
	}

	void OnInit() override
	{
		this->BaseCargoGraphWindow::OnInit();

		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	CargoTypes GetCargoTypes(WindowNumber window_number) const override
	{
		CargoTypes cargo_types{};
		const Town *t = Town::Get(window_number);
		for (const auto &s : t->supplied) {
			if (IsValidCargoType(s.cargo)) cargo_types.Set(s.cargo);
		}
		for (const auto &a : t->accepted) {
			if (IsValidCargoType(a.cargo)) cargo_types.Set(a.cargo);
		}
		return cargo_types;
	}

	CargoTypes &GetExcludedCargoTypes() const override
	{
		return TownCargoGraphWindow::excluded_cargo_types;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) return GetString(STR_GRAPH_TOWN_CARGO_CAPTION, this->window_number);

		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		if (!initialize && this->excluded_data == this->GetExcludedCargoTypes().base() && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) {
			/* There's no reason to get new stats */
			return;
		}

		this->excluded_data = this->GetExcludedCargoTypes().base();
		this->year = yr;
		this->month = mo;

		const Town *t = Town::Get(this->window_number);

		this->data.clear();
		this->data.reserve(
			2 * std::ranges::count_if(t->supplied, &IsValidCargoType, &Town::SuppliedCargo::cargo) +
			1 * std::ranges::count_if(t->accepted, &IsValidCargoType, &Town::AcceptedCargo::cargo));

		for (const auto &s : t->supplied) {
			if (!IsValidCargoType(s.cargo)) continue;
			const CargoSpec *cs = CargoSpec::Get(s.cargo);

			DataSet &produced = this->data.emplace_back();
			produced.colour = cs->legend_colour;
			produced.exclude_bit = cs->Index();
			produced.range_bit = 0;

			DataSet &transported = this->data.emplace_back();
			transported.colour = cs->legend_colour;
			transported.exclude_bit = cs->Index();
			transported.range_bit = 1;
			transported.dash = 2;

			FillFromHistory<GRAPH_NUM_MONTHS>(s.history, t->valid_history, *this->scales[this->selected_scale].history_range,
				Filler{{produced}, &Town::SuppliedHistory::production},
				Filler{{transported}, &Town::SuppliedHistory::transported});
		}

		for (const auto &a : t->accepted) {
			if (!IsValidCargoType(a.cargo)) continue;
			const CargoSpec *cs = CargoSpec::Get(a.cargo);

			DataSet &accepted = this->data.emplace_back();
			accepted.colour = cs->legend_colour;
			accepted.exclude_bit = cs->Index();
			accepted.range_bit = 2;
			accepted.dash = 1;

			FillFromHistory<GRAPH_NUM_MONTHS>(a.history, t->valid_history, *this->scales[this->selected_scale].history_range,
				Filler{{accepted}, &Town::AcceptedHistory::accepted});
		}

		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_town_cargo_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_RANGE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_ENABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_ENABLE_ALL), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_DISABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_DISABLE_ALL), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_GRAPH_CARGO_PAYMENT_TOGGLE_CARGO), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the town cargo graph window. */
static WindowDesc _town_cargo_graph_desc(
	WindowPosition::Automatic, "graph_town_cargo", 0, 0,
	WindowClass::TownCargoGraph, WindowClass::TownView,
	{},
	_nested_town_cargo_graph_widgets
);

void ShowTownCargoGraph(WindowNumber window_number)
{
	AllocateWindowDescFront<TownCargoGraphWindow>(_town_cargo_graph_desc, window_number);
}

/*******************/
/* POPULATION GRAPH */
/*******************/

/** Graph of the population of the whole map and of each town over time. */
struct PopulationGraphWindow : BaseGraphWindow {
	static constexpr uint MAX_ROWS = 64; ///< The map total and at most 63 towns, one bit each.

	static inline bool show_total = true; ///< Whether the map total is shown.
	static inline std::set<TownID> shown_towns{}; ///< Towns that are shown.
	static inline bool chosen = false; ///< Whether the player chose what to show; if not the biggest towns are shown.

	Scrollbar *vscroll = nullptr; ///< Town list scrollbar.
	uint line_height = 0; ///< Pixel height of each row.
	uint legend_width = 0; ///< Width of legend 'blob'.
	std::vector<TownID> rows{}; ///< Town of each row; row 0 is the map total.

	PopulationGraphWindow(WindowDesc &desc, WindowNumber window_number) : BaseGraphWindow(desc, STR_JUST_COMMA)
	{
		this->pie_value = PieValue::Last;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR);
		this->BuildRows();
		this->FinishInitNested(window_number);
		this->InvalidateData();
	}

	/** Sort the towns by population, biggest first. */
	void BuildRows()
	{
		this->rows.clear();
		this->rows.push_back(TownID::Invalid());
		std::vector<const Town *> towns;
		for (const Town *t : Town::Iterate()) towns.push_back(t);
		std::ranges::sort(towns, [](const Town *a, const Town *b) {
			if (a->cache.population != b->cache.population) return a->cache.population > b->cache.population;
			return a->index < b->index;
		});
		for (const Town *t : towns) {
			if (this->rows.size() >= MAX_ROWS) break;
			this->rows.push_back(t->index);
		}
		if (!PopulationGraphWindow::chosen) {
			/* Nothing chosen yet: only the map total. A town next to it would be a flat line at the bottom. */
			PopulationGraphWindow::show_total = true;
			PopulationGraphWindow::shown_towns.clear();
		}
		if (this->vscroll != nullptr) this->vscroll->SetCount(this->rows.size());
	}

	bool IsRowShown(size_t row) const
	{
		if (row == 0) return PopulationGraphWindow::show_total;
		return PopulationGraphWindow::shown_towns.contains(this->rows[row]);
	}

	uint64_t GetExcludedMask() const
	{
		uint64_t mask = 0;
		for (size_t row = 0; row < this->rows.size(); row++) {
			if (!this->IsRowShown(row)) SetBit(mask, static_cast<uint8_t>(row));
		}
		return mask;
	}

	static PixelColour GetRowColour(size_t row)
	{
		if (row == 0) return PC_VERY_LIGHT_YELLOW;
		return GetColourGradient(static_cast<Colours>((row - 1) % 14), Shade::Lighter);
	}

	void OnInit() override
	{
		this->legend_width = GetCharacterHeight(FontSize::Small) * 9 / 6;
		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) {
			uint64_t total = 0;
			for (const Town *t : Town::Iterate()) total += t->cache.population;
			return GetString(STR_GRAPH_POPULATION_CAPTION, total);
		}
		return this->Window::GetWidgetString(widget, stringid);
	}

	std::string GetRowName(size_t row) const
	{
		if (row == 0) return GetString(STR_GRAPH_POPULATION_TOTAL);
		const Town *t = Town::GetIfValid(this->rows[row]);
		if (t == nullptr) return {};
		return GetString(STR_GRAPH_POPULATION_TOWN, t->index, t->cache.population);
	}

	std::string GetDatasetName(const DataSet &dataset) const override
	{
		if (dataset.exclude_bit == 0) return GetString(STR_GRAPH_POPULATION_TOTAL);
		return dataset.exclude_bit < this->rows.size() && Town::IsValidID(this->rows[dataset.exclude_bit]) ? GetString(STR_TOWN_NAME, this->rows[dataset.exclude_bit]) : std::string{};
	}

	/** The map total is the whole pie. Without towns chosen all of them are parts. */
	bool IsInPie(const DataSet &dataset) const override
	{
		if (dataset.exclude_bit == 0) return false;
		return PopulationGraphWindow::shown_towns.empty() || this->BaseGraphWindow::IsInPie(dataset);
	}

	std::optional<uint8_t> GetDatasetIndex(int y) override
	{
		int row = this->vscroll->GetScrolledRowFromWidget(y, this, WID_GRAPH_MATRIX);
		if (row < 0 || row >= static_cast<int>(this->rows.size())) return std::nullopt;
		return static_cast<uint8_t>(row);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::UpdateWidgetSize(widget, size, padding, fill, resize);
			return;
		}

		size.height = GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical();
		Dimension d = GetStringBoundingBox(GetString(STR_GRAPH_POPULATION_TOTAL));
		for (size_t row = 1; row < this->rows.size(); row++) d = maxdim(d, GetStringBoundingBox(this->GetRowName(row), FontSize::Small));
		d.width += GetCharacterHeight(FontSize::Small) * 3; // Room for towns that grow.
		d.width += this->legend_width + WidgetDimensions::scaled.hsep_normal + WidgetDimensions::scaled.framerect.Horizontal();
		d.height += WidgetDimensions::scaled.framerect.Vertical();
		size = maxdim(d, size);

		this->line_height = size.height;
		size.height = this->line_height * 11;
		resize.width = 0;
		fill.height = resize.height = this->line_height;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::DrawWidget(r, widget);
			return;
		}

		bool rtl = _current_text_dir == TD_RTL;
		Rect line = r.WithHeight(this->line_height);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const size_t row = std::distance(this->rows.begin(), it);
			if (this->IsRowShown(row)) DrawFrameRect(line, Colours::Brown, FrameFlag::Lowered);

			const Rect text = line.Shrink(WidgetDimensions::scaled.framerect);
			const Rect blob = text.WithWidth(this->legend_width, rtl);
			GfxFillRect(blob, PC_BLACK);
			PixelColour pc = GetRowColour(row);
			if (this->highlight_data == row) pc = this->highlight_state ? PC_WHITE : PC_BLACK;
			GfxFillRect(blob.Shrink(WidgetDimensions::scaled.bevel), pc);

			DrawString(text.Indent(this->legend_width + WidgetDimensions::scaled.hsep_normal, rtl), this->GetRowName(row), TextColour::Black, AlignmentH::Start, false, FontSize::Small);
			line = line.Translate(0, this->line_height);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_GRAPH_ENABLE_CARGOES:
				PopulationGraphWindow::chosen = true;
				PopulationGraphWindow::show_total = true;
				for (size_t row = 1; row < this->rows.size(); row++) PopulationGraphWindow::shown_towns.insert(this->rows[row]);
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;

			case WID_GRAPH_DISABLE_CARGOES:
				PopulationGraphWindow::chosen = true;
				PopulationGraphWindow::show_total = false;
				PopulationGraphWindow::shown_towns.clear();
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;

			case WID_GRAPH_MATRIX: {
				int row = this->vscroll->GetScrolledRowFromWidget(pt.y, this, WID_GRAPH_MATRIX);
				if (row < 0 || row >= static_cast<int>(this->rows.size())) return;
				SndClickBeep();
				PopulationGraphWindow::chosen = true;
				if (row == 0) {
					PopulationGraphWindow::show_total = !PopulationGraphWindow::show_total;
				} else if (!PopulationGraphWindow::shown_towns.erase(this->rows[row])) {
					PopulationGraphWindow::shown_towns.insert(this->rows[row]);
				}
				/* Ctrl+click on a town: go to it. */
				if (row != 0 && IsCtrlPressed()) {
					if (const Town *t = Town::GetIfValid(this->rows[row]); t != nullptr) ScrollMainWindowToTile(t->xy);
				}
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;
			}

			default:
				this->BaseGraphWindow::OnClick(pt, widget, click_count);
				break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_GRAPH_MATRIX);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		const uint64_t excluded = this->GetExcludedMask();
		if (!initialize && this->excluded_data == excluded && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) return;

		if (initialize) this->BuildRows();
		this->excluded_data = this->GetExcludedMask();
		this->year = yr;
		this->month = mo;

		this->data.clear();
		const HistoryRange &hr = *this->scales[this->selected_scale].history_range;
		for (size_t row = 0; row < this->rows.size(); row++) {
			DataSet &dataset = this->data.emplace_back();
			dataset.colour = GetRowColour(row);
			dataset.exclude_bit = static_cast<uint8_t>(row);
			dataset.range_bit = 0;
			dataset.dash = 0;
			if (row == 0) {
				FillFromHistory<GRAPH_NUM_MONTHS>(_world_population_history, _world_population_valid, hr, Filler{{dataset}, &Town::PopulationHistory::population});
			} else if (const Town *t = Town::GetIfValid(this->rows[row]); t != nullptr) {
				FillFromHistory<GRAPH_NUM_MONTHS>(t->population_history, t->population_valid, hr, Filler{{dataset}, &Town::PopulationHistory::population});
			}
		}

		this->SetDirty();
	}

	/** Once a month the order of the towns may change. */
	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdateStatistics(true);
		this->SetWidgetDirty(WID_GRAPH_CAPTION);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_population_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_POPULATION_SHOW_ALL, STR_GRAPH_POPULATION_SHOW_ALL_TOOLTIP), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_POPULATION_HIDE_ALL, STR_GRAPH_POPULATION_HIDE_ALL_TOOLTIP), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_GRAPH_POPULATION_TOGGLE_TOOLTIP), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Traffic graph of one toll booth: vehicles that passed and vehicles that paid, a month. */
struct TollGraphWindow : BaseGraphWindow {
	static constexpr GraphRange RANGE_LABELS[] = {
		{STR_GRAPH_TOLL_RANGE_TRAFFIC, STR_GRAPH_TOLL_RANGE_TRAFFIC_TOOLTIP},
		{STR_GRAPH_TOLL_RANGE_PAID, STR_GRAPH_TOLL_RANGE_PAID_TOOLTIP},
	};

	TollGraphWindow(WindowDesc &desc, WindowNumber window_number) : BaseGraphWindow(desc, STR_JUST_COMMA)
	{
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();
		this->ranges = RANGE_LABELS;

		this->CreateNestedTree();
		this->FinishInitNested(window_number);
		this->UpdateStatistics(true);
	}

	void OnInit() override
	{
		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) {
			const TollBooth *tb = GetTollBooth(TileIndex{static_cast<uint32_t>(this->window_number)});
			if (tb == nullptr) return GetString(STR_GRAPH_TOLL_CAPTION_GONE);
			return GetString(STR_GRAPH_TOLL_CAPTION, TileX(tb->tile), TileY(tb->tile));
		}
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}
		if (!initialize && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) return;
		this->year = yr;
		this->month = mo;

		this->data.clear();
		const TollBooth *tb = GetTollBooth(TileIndex{static_cast<uint32_t>(this->window_number)});
		if (tb != nullptr) {
			this->data.reserve(2); // Both references below must stay valid.
			DataSet &traffic = this->data.emplace_back();
			traffic.colour = PC_ORANGE;
			traffic.exclude_bit = 0;
			traffic.range_bit = 0;
			traffic.dash = 0;
			DataSet &paid = this->data.emplace_back();
			paid.colour = PC_GREEN;
			paid.exclude_bit = 0;
			paid.range_bit = 1;
			paid.dash = 2;
			FillFromHistory<GRAPH_NUM_MONTHS>(tb->history, tb->history_valid, *this->scales[this->selected_scale].history_range,
				Filler{{traffic}, &TollHistory::traffic},
				Filler{{paid}, &TollHistory::paid});
		}
		this->SetDirty();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (GetTollBooth(TileIndex{static_cast<uint32_t>(this->window_number)}) == nullptr) {
			this->Close();
			return;
		}
		this->UpdateStatistics(true);
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_toll_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_RANGE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _toll_graph_desc(
	WindowPosition::Automatic, "graph_toll", 0, 0,
	WindowClass::TollGraph, WindowClass::None,
	{},
	_nested_toll_graph_widgets
);

/**
 * Show the traffic graph of a toll booth.
 * @param tile Tile of the booth.
 */
void ShowTollGraph(TileIndex tile)
{
	if (GetTollBooth(tile) == nullptr) return;
	AllocateWindowDescFront<TollGraphWindow>(_toll_graph_desc, tile.base());
}

/** Graph of the profit of each line of the company, month by month. */
struct LineProfitGraphWindow : BaseGraphWindow {
	static constexpr uint MAX_ROWS = 64; ///< One bit each.
	static constexpr uint DEFAULT_SHOWN = 5; ///< Lines shown before the player chooses.

	static inline std::set<OrderListID> shown_lines{}; ///< Lines that are shown.
	static inline bool chosen = false; ///< Whether the player chose what to show; if not the best lines are shown.

	Scrollbar *vscroll = nullptr; ///< Line list scrollbar.
	uint line_height = 0; ///< Pixel height of each row.
	uint legend_width = 0; ///< Width of legend 'blob'.
	std::vector<LineRow> rows{}; ///< The lines, the best first.

	LineProfitGraphWindow(WindowDesc &desc, WindowNumber window_number) : BaseGraphWindow(desc, STR_JUST_CURRENCY_SHORT)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();

		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR);
		this->BuildRows();
		this->FinishInitNested(window_number);
		this->InvalidateData();
	}

	static OrderListID LineOf(const LineRow &row)
	{
		const Vehicle *v = GetLineVehicle(row);
		return v == nullptr ? OrderListID::Invalid() : v->orders->index;
	}

	void BuildRows()
	{
		this->rows = Company::IsValidID(_local_company) ? CollectLines(_local_company) : std::vector<LineRow>{};
		std::ranges::sort(this->rows, [](const LineRow &a, const LineRow &b) {
			if (a.profit_last_year + a.profit_this_year != b.profit_last_year + b.profit_this_year) return a.profit_last_year + a.profit_this_year > b.profit_last_year + b.profit_this_year;
			return a.first < b.first;
		});
		if (this->rows.size() > MAX_ROWS) this->rows.resize(MAX_ROWS);
		if (!LineProfitGraphWindow::chosen) {
			LineProfitGraphWindow::shown_lines.clear();
			for (size_t i = 0; i < this->rows.size() && i < DEFAULT_SHOWN; i++) LineProfitGraphWindow::shown_lines.insert(LineOf(this->rows[i]));
		}
		if (this->vscroll != nullptr) this->vscroll->SetCount(this->rows.size());
	}

	bool IsRowShown(size_t row) const
	{
		return LineProfitGraphWindow::shown_lines.contains(LineOf(this->rows[row]));
	}

	uint64_t GetExcludedMask() const
	{
		uint64_t mask = 0;
		for (size_t row = 0; row < this->rows.size(); row++) {
			if (!this->IsRowShown(row)) SetBit(mask, static_cast<uint8_t>(row));
		}
		return mask;
	}

	static PixelColour GetRowColour(size_t row)
	{
		return GetColourGradient(static_cast<Colours>(row % 16), Shade::Lighter);
	}

	void OnInit() override
	{
		this->legend_width = GetCharacterHeight(FontSize::Small) * 9 / 6;
		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) return GetString(STR_STATS_LINE_GRAPH_CAPTION, _local_company);
		return this->Window::GetWidgetString(widget, stringid);
	}

	std::string GetRowName(size_t row) const
	{
		const LineRow &r = this->rows[row];
		if (GetLineVehicle(r) == nullptr) return {};
		return GetString(STR_STATS_LINE_GRAPH_ROW, r.first, GetLineRouteText(r), GetLineLoadLastMonth(LineOf(r)));
	}

	std::string GetDatasetName(const DataSet &dataset) const override
	{
		return dataset.exclude_bit < this->rows.size() ? this->GetRowName(dataset.exclude_bit) : std::string{};
	}

	std::optional<uint8_t> GetDatasetIndex(int y) override
	{
		int row = this->vscroll->GetScrolledRowFromWidget(y, this, WID_GRAPH_MATRIX);
		if (row < 0 || row >= static_cast<int>(this->rows.size())) return std::nullopt;
		return static_cast<uint8_t>(row);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::UpdateWidgetSize(widget, size, padding, fill, resize);
			return;
		}

		size.height = GetCharacterHeight(FontSize::Small) + WidgetDimensions::scaled.framerect.Vertical();
		Dimension d = GetStringBoundingBox(GetString(STR_STATS_LINE_GRAPH_NONE), FontSize::Small);
		for (size_t row = 0; row < this->rows.size(); row++) d = maxdim(d, GetStringBoundingBox(this->GetRowName(row), FontSize::Small));
		d.width = std::min<uint>(d.width, ScaleGUITrad(320));
		d.width += this->legend_width + WidgetDimensions::scaled.hsep_normal + WidgetDimensions::scaled.framerect.Horizontal();
		d.height += WidgetDimensions::scaled.framerect.Vertical();
		size = maxdim(d, size);

		this->line_height = size.height;
		size.height = this->line_height * 11;
		resize.width = 0;
		fill.height = resize.height = this->line_height;
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_GRAPH_MATRIX) {
			BaseGraphWindow::DrawWidget(r, widget);
			return;
		}

		if (this->rows.empty()) {
			DrawString(r.Shrink(WidgetDimensions::scaled.framerect), STR_STATS_LINE_GRAPH_NONE, TextColour::Black, AlignmentH::Start, false, FontSize::Small);
			return;
		}
		bool rtl = _current_text_dir == TD_RTL;
		Rect line = r.WithHeight(this->line_height);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const size_t row = std::distance(this->rows.begin(), it);
			if (this->IsRowShown(row)) DrawFrameRect(line, Colours::Brown, FrameFlag::Lowered);

			const Rect text = line.Shrink(WidgetDimensions::scaled.framerect);
			const Rect blob = text.WithWidth(this->legend_width, rtl);
			GfxFillRect(blob, PC_BLACK);
			PixelColour pc = GetRowColour(row);
			if (this->highlight_data == row) pc = this->highlight_state ? PC_WHITE : PC_BLACK;
			GfxFillRect(blob.Shrink(WidgetDimensions::scaled.bevel), pc);

			DrawString(text.Indent(this->legend_width + WidgetDimensions::scaled.hsep_normal, rtl), this->GetRowName(row), TextColour::Black, AlignmentH::Start, false, FontSize::Small);
			line = line.Translate(0, this->line_height);
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_GRAPH_ENABLE_CARGOES:
				LineProfitGraphWindow::chosen = true;
				for (const LineRow &r : this->rows) LineProfitGraphWindow::shown_lines.insert(LineOf(r));
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;

			case WID_GRAPH_DISABLE_CARGOES:
				LineProfitGraphWindow::chosen = true;
				LineProfitGraphWindow::shown_lines.clear();
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;

			case WID_GRAPH_MATRIX: {
				int row = this->vscroll->GetScrolledRowFromWidget(pt.y, this, WID_GRAPH_MATRIX);
				if (row < 0 || row >= static_cast<int>(this->rows.size())) return;
				SndClickBeep();
				LineProfitGraphWindow::chosen = true;
				const OrderListID ol = LineOf(this->rows[row]);
				if (!LineProfitGraphWindow::shown_lines.erase(ol)) LineProfitGraphWindow::shown_lines.insert(ol);
				/* Ctrl+click on a line: show its vehicles. */
				if (IsCtrlPressed()) ShowLinesWindow(_local_company);
				this->excluded_data = this->GetExcludedMask();
				this->SetDirty();
				break;
			}

			default:
				this->BaseGraphWindow::OnClick(pt, widget, click_count);
				break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_GRAPH_MATRIX);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		const uint64_t excluded = this->GetExcludedMask();
		if (!initialize && this->excluded_data == excluded && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) return;

		if (initialize) this->BuildRows();
		this->excluded_data = this->GetExcludedMask();
		this->year = yr;
		this->month = mo;

		this->data.clear();
		const HistoryRange &hr = *this->scales[this->selected_scale].history_range;
		for (size_t row = 0; row < this->rows.size(); row++) {
			DataSet &dataset = this->data.emplace_back();
			dataset.colour = GetRowColour(row);
			dataset.exclude_bit = static_cast<uint8_t>(row);
			dataset.range_bit = 0;
			dataset.dash = 0;
			const LineStats *ls = GetLineStats(LineOf(this->rows[row]));
			if (ls != nullptr) {
				FillFromHistory<GRAPH_NUM_MONTHS>(ls->history, ls->valid, hr, Filler{{dataset}, &LineHistory::profit});
			} else {
				for (uint i = 0; i < GRAPH_NUM_MONTHS; i++) dataset.values[i] = INVALID_DATAPOINT;
			}
		}

		this->SetDirty();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdateStatistics(true);
		this->vscroll->SetCount(this->rows.size());
		this->SetWidgetDirty(WID_GRAPH_CAPTION);
	}

	/** Lines come and go; only then make the list again, so the lines keep their colours. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		std::set<VehicleID> now, shown;
		if (Company::IsValidID(_local_company)) {
			for (const LineRow &r : CollectLines(_local_company)) now.insert(r.first);
		}
		for (const LineRow &r : this->rows) shown.insert(r.first);
		/* A longer list than fits is cut off; then only look for lines that are gone. */
		const bool changed = this->rows.size() < MAX_ROWS ? now != shown : !std::ranges::includes(now, shown);
		if (changed) this->InvalidateData();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_line_profit_graph_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_POPULATION_SHOW_ALL, STR_STATS_LINE_GRAPH_SHOW_ALL_TOOLTIP), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_POPULATION_HIDE_ALL, STR_STATS_LINE_GRAPH_HIDE_ALL_TOOLTIP), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_STATS_LINE_GRAPH_TOGGLE_TOOLTIP), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _line_profit_graph_desc(
	WindowPosition::Automatic, "graph_line_profit", 0, 0,
	WindowClass::LineProfitGraph, WindowClass::None,
	{},
	_nested_line_profit_graph_widgets
);

/**
 * Show the graph of the profit of the lines.
 * @param ol Line to show alone, or #OrderListID::Invalid() to show what was chosen before.
 */
void ShowLineProfitGraph(OrderListID ol)
{
	if (ol != OrderListID::Invalid()) {
		LineProfitGraphWindow::chosen = true;
		LineProfitGraphWindow::shown_lines = {ol};
	}
	if (Window *w = BringWindowToFrontById(WindowClass::LineProfitGraph, 0); w != nullptr) {
		w->InvalidateData();
		return;
	}
	new LineProfitGraphWindow(_line_profit_graph_desc, 0);
}

/** Window definition for the population graph window. */
static WindowDesc _population_graph_desc(
	WindowPosition::Automatic, "graph_population", 0, 0,
	WindowClass::PopulationGraph, WindowClass::None,
	{},
	_nested_population_graph_widgets
);

/**
 * Show the population graph.
 * @param town Town to show alone, or #TownID::Invalid() to show what was chosen before.
 */
void ShowPopulationGraph(TownID town)
{
	if (town != TownID::Invalid()) {
		PopulationGraphWindow::chosen = true;
		PopulationGraphWindow::show_total = false;
		PopulationGraphWindow::shown_towns = {town};
	}
	if (Window *w = BringWindowToFrontById(WindowClass::PopulationGraph, 0); w != nullptr) {
		w->InvalidateData();
		return;
	}
	new PopulationGraphWindow(_population_graph_desc, 0);
}

/** Window for station cargo graphs. */
struct StationGraphWindow : BaseCargoGraphWindow {
	/** List of range label strings. */
	static inline constexpr GraphRange RANGE_LABELS[] = {
		{STR_GRAPH_STATION_RANGE_ACCEPTED, STR_GRAPH_STATION_RANGE_ACCEPTED_TOOLTIP},
		{STR_GRAPH_STATION_RANGE_WAITING, STR_GRAPH_STATION_RANGE_WAITING_TOOLTIP},
		{STR_GRAPH_STATION_RANGE_SUPPLY, STR_GRAPH_STATION_RANGE_SUPPLY_TOOLTIP},
		{STR_GRAPH_STATION_RANGE_LOST, STR_GRAPH_STATION_RANGE_LOST_TOOLTIP},
	};

	/** Cargo types to filter out. */
	static inline CargoTypes excluded_cargo_types{};

	/**
	 * Construct this station graph window.
	 * @param desc Window description.
	 * @param window_number Station index.
	 */
	StationGraphWindow(WindowDesc &desc, WindowNumber window_number) :
			BaseCargoGraphWindow(desc, STR_JUST_COMMA)
	{
		this->pie_value = PieValue::Sum;
		this->num_on_x_axis = GRAPH_NUM_MONTHS;
		this->num_vert_lines = GRAPH_NUM_MONTHS;
		this->month_increment = 1;
		this->x_values_increment = ECONOMY_MONTH_MINUTES;
		this->draw_dates = !TimerGameEconomy::UsingWallclockUnits();
		this->ranges = RANGE_LABELS;

		this->InitializeWindow(window_number);
	}

	void OnInit() override
	{
		this->BaseCargoGraphWindow::OnInit();

		this->scales = TimerGameEconomy::UsingWallclockUnits() ? MONTHLY_SCALE_WALLCLOCK : MONTHLY_SCALE_CALENDAR;
	}

	CargoTypes GetCargoTypes(WindowNumber window_number) const override
	{
		CargoTypes cargo_types{};
		const Station *st = Station::Get(window_number);
		for (CargoType cargo_type : _cargo_mask) {
			if (st->goods[cargo_type].HasRating() || st->goods[cargo_type].HasHistory()) cargo_types.Set(cargo_type);
		}
		return cargo_types;
	}

	CargoTypes &GetExcludedCargoTypes() const override
	{
		return StationGraphWindow::excluded_cargo_types;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_GRAPH_CAPTION) return GetString(STR_GRAPH_STATION_CAPTION, this->window_number);

		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateStatistics(bool initialize) override
	{
		int mo = (TimerGameEconomy::month / this->month_increment - this->num_vert_lines) * this->month_increment;
		auto yr = TimerGameEconomy::year;
		while (mo < 0) {
			yr--;
			mo += 12;
		}

		if (!initialize && this->excluded_data == this->GetExcludedCargoTypes().base() && this->num_on_x_axis == this->num_vert_lines && this->year == yr && this->month == mo) {
			/* There's no reason to get new stats */
			return;
		}

		this->excluded_data = this->GetExcludedCargoTypes().base();
		this->year = yr;
		this->month = mo;

		const Station *st = Station::Get(this->window_number);

		/* Reserve space for the 4 series of data for each cargo type. */
		this->data.clear();
		this->data.reserve(4 * std::ranges::count_if(st->goods, &GoodsEntry::HasHistory));

		for (CargoType cargo_type : this->cargo_types) {
			const GoodsEntry &ge = st->goods[cargo_type];
			if (!ge.HasHistory()) continue;

			const CargoSpec *cs = CargoSpec::Get(cargo_type);

			DataSet &accepted = this->data.emplace_back();
			accepted.colour = cs->legend_colour;
			accepted.exclude_bit = cs->Index();
			accepted.range_bit = 0;

			DataSet &waiting = this->data.emplace_back();
			waiting.colour = cs->legend_colour;
			waiting.exclude_bit = cs->Index();
			waiting.range_bit = 1;
			waiting.dash = 1;

			DataSet &supply = this->data.emplace_back();
			supply.colour = cs->legend_colour;
			supply.exclude_bit = cs->Index();
			supply.range_bit = 2;
			supply.dash = 2;

			DataSet &lost = this->data.emplace_back();
			lost.colour = cs->legend_colour;
			lost.exclude_bit = cs->Index();
			lost.range_bit = 3;
			lost.dash = 3;

			FillFromHistory<GRAPH_NUM_MONTHS>(ge.GetHistory().history, st->valid_cargo_history, *this->scales[this->selected_scale].history_range,
				TransformFiller{{accepted}, &GoodsEntry::CargoHistory::rx_accepted, RxDecompress},
				TransformFiller{{waiting}, &GoodsEntry::CargoHistory::rx_waiting, RxDecompress},
				TransformFiller{{supply}, &GoodsEntry::CargoHistory::rx_supply, RxDecompress},
				TransformFiller{{lost}, &GoodsEntry::CargoHistory::rx_lost, RxDecompress});
		}

		this->SetDirty();
	}
};

/** Widgets of the station graph window. */
static constexpr NWidgetPart _nested_station_graph_widgets[] = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_GRAPH_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_GRAPH_BACKGROUND), SetMinimalSize(568, 128),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_EMPTY, Colours::Invalid, WID_GRAPH_GRAPH), SetMinimalSize(495, 0), SetFill(1, 1), SetResize(1, 1),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_RANGE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_ENABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_ENABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_ENABLE_ALL), SetFill(1, 0),
				NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_GRAPH_DISABLE_CARGOES), SetStringTip(STR_GRAPH_CARGO_DISABLE_ALL, STR_GRAPH_CARGO_TOOLTIP_DISABLE_ALL), SetFill(1, 0),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(NWID_HORIZONTAL),
					NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_MATRIX), SetFill(1, 0), SetResize(0, 2), SetMatrixDataTip(1, 0, STR_GRAPH_CARGO_PAYMENT_TOGGLE_CARGO), SetScrollbar(WID_GRAPH_MATRIX_SCROLLBAR),
					NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_GRAPH_MATRIX_SCROLLBAR),
				EndContainer(),
				NWidget(NWID_SPACER), SetMinimalSize(0, 4),
				NWidget(WWT_MATRIX, Colours::Brown, WID_GRAPH_SCALE_MATRIX), SetFill(1, 0), SetResize(0, 0), SetMatrixDataTip(1, 0, STR_GRAPH_SELECT_SCALE),
				NWidget(NWID_SPACER), SetMinimalSize(0, 24), SetFill(0, 1),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(5, 0), SetFill(0, 1), SetResize(0, 1),
		EndContainer(),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_DROPDOWN, Colours::Brown, WID_GRAPH_STYLE), SetStringTip(STR_CHART_STYLE, STR_CHART_STYLE_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_GRAPH_COMPARE), SetStringTip(STR_CHART_COMPARE, STR_CHART_COMPARE_TOOLTIP),
			NWidget(WWT_TEXT, Colours::Invalid, WID_GRAPH_FOOTER), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 0, 2, 0), SetTextStyle(TextColour::Black, FontSize::Small), SetAlignment({AlignmentH::Centre, AlignmentV::Middle}),
			NWidget(WWT_RESIZEBOX, Colours::Brown, WID_GRAPH_RESIZE), SetResizeWidgetTypeTip(ResizeWidgetType::HideBevel, STR_TOOLTIP_RESIZE),
		EndContainer(),
	EndContainer(),
};

/** Window definition for the station graph window. */
static WindowDesc _station_graph_desc(
	WindowPosition::Automatic, "graph_station", 0, 0,
	WindowClass::StationCargoGraph, WindowClass::StationView,
	{},
	_nested_station_graph_widgets
);

/**
 * Create a station graph window for a station.
 * @param window_number The station index.
 */
void ShowStationGraph(WindowNumber window_number)
{
	AllocateWindowDescFront<StationGraphWindow>(_station_graph_desc, window_number);
}

/**
 * Make a vertical list of panels for outputting score details.
 * @return Panel with performance details.
 */
static std::unique_ptr<NWidgetBase> MakePerformanceDetailPanels()
{
	auto realtime = TimerGameEconomy::UsingWallclockUnits();
	const StringID performance_tips[] = {
		realtime ? STR_PERFORMANCE_DETAIL_VEHICLES_TOOLTIP_PERIODS : STR_PERFORMANCE_DETAIL_VEHICLES_TOOLTIP_YEARS,
		STR_PERFORMANCE_DETAIL_STATIONS_TOOLTIP,
		realtime ? STR_PERFORMANCE_DETAIL_MIN_PROFIT_TOOLTIP_PERIODS : STR_PERFORMANCE_DETAIL_MIN_PROFIT_TOOLTIP_YEARS,
		STR_PERFORMANCE_DETAIL_MIN_INCOME_TOOLTIP,
		STR_PERFORMANCE_DETAIL_MAX_INCOME_TOOLTIP,
		STR_PERFORMANCE_DETAIL_DELIVERED_TOOLTIP,
		STR_PERFORMANCE_DETAIL_CARGO_TOOLTIP,
		STR_PERFORMANCE_DETAIL_MONEY_TOOLTIP,
		STR_PERFORMANCE_DETAIL_LOAN_TOOLTIP,
		STR_PERFORMANCE_DETAIL_TOTAL_TOOLTIP,
	};

	static_assert(lengthof(performance_tips) == to_underlying(ScoreID::End));

	auto vert = std::make_unique<NWidgetVertical>(NWidContainerFlag::EqualSize);
	for (WidgetID widnum = WID_PRD_SCORE_FIRST; widnum <= WID_PRD_SCORE_LAST; widnum++) {
		auto panel = std::make_unique<NWidgetBackground>(WWT_PANEL, Colours::Brown, widnum);
		panel->SetFill(1, 1);
		panel->SetToolTip(performance_tips[widnum - WID_PRD_SCORE_FIRST]);
		vert->Add(std::move(panel));
	}
	return vert;
}

/** Make a number of rows with buttons for each company for the performance rating detail window. @copydoc NWidgetFunctionType */
std::unique_ptr<NWidgetBase> MakeCompanyButtonRowsGraphGUI()
{
	return MakeCompanyButtonRows(WID_PRD_COMPANY_FIRST, WID_PRD_COMPANY_LAST, Colours::Brown, 8, STR_PERFORMANCE_DETAIL_SELECT_COMPANY_TOOLTIP);
}

static constexpr std::initializer_list<NWidgetPart> _nested_performance_rating_detail_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_PERFORMANCE_DETAIL, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidgetFunction(MakeCompanyButtonRowsGraphGUI), SetPadding(2),
	EndContainer(),
	NWidgetFunction(MakePerformanceDetailPanels),
};

/** Window definition for the performance rating details window. */
static WindowDesc _performance_rating_detail_desc(
	WindowPosition::Automatic, "league_details", 0, 0,
	WindowClass::PerformanceDetail, WindowClass::None,
	{},
	_nested_performance_rating_detail_widgets
);

void ShowPerformanceRatingDetail()
{
	AllocateWindowDescFront<PerformanceRatingDetailWindow>(_performance_rating_detail_desc, 0);
}

void InitializeGraphGui()
{
	_legend_excluded_companies = CompanyMask{};
	PaymentRatesGraphWindow::excluded_cargo_types = {};
	IndustryProductionGraphWindow::excluded_cargo_types = {};
}
