/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file alerts_gui.cpp The windows with the current problems of the company and the maintenance of its rail. */

#include "stdafx.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "lines.h"
#include "window_gui.h"
#include "window_func.h"
#include "strings_func.h"
#include "company_func.h"
#include "company_base.h"
#include "vehicle_base.h"
#include "vehicle_gui.h"
#include "station_func.h"
#include "station_base.h"
#include "map_func.h"
#include "viewport_func.h"
#include "command_func.h"
#include "currency_func.h"
#include "textbuf_gui.h"
#include "dropdown_func.h"
#include "dropdown_type.h"
#include "zoom_func.h"
#include "palette_func.h"
#include "core/string_consumer.hpp"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "widgets/alerts_widget.h"
#include "table/strings.h"
#include <set>

#include "safeguards.h"

/** Show a tile, on its level. */
static void GoToTile(TileIndex tile)
{
	if (tile == INVALID_TILE) return;
	if (GetTileLayer(tile) != _view_layer) SetViewLayer(GetTileLayer(tile));
	ScrollMainWindowToTile(tile);
}

static std::set<std::pair<ProblemKind, uint32_t>> _ignored_problems; ///< Problems the player does not want to see, in this session.

/** Show all problems again, for a new or loaded game. */
void ClearIgnoredProblems()
{
	_ignored_problems.clear();
}

/** Everything that is wrong at the company now. */
struct AlertsWindow : Window {
	std::vector<Problem> problems{}; ///< The list.
	uint hidden = 0; ///< Problems left out because the player ignores them.
	int selected = -1; ///< Selected problem.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the list.

	AlertsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_AL_SCROLLBAR);
		this->FinishInitNested(number);
		this->Rebuild();
	}

	void Rebuild()
	{
		std::pair<ProblemKind, uint32_t> keep{ProblemKind::End, 0};
		if (this->selected >= 0) keep = {this->problems[this->selected].kind, this->problems[this->selected].subject};
		this->problems = Company::IsValidID(_local_company) ? CollectProblems(_local_company) : std::vector<Problem>{};
		this->hidden = static_cast<uint>(std::erase_if(this->problems, [](const Problem &p) { return _ignored_problems.contains({p.kind, p.subject}); }));
		this->selected = -1;
		for (size_t i = 0; i < this->problems.size(); i++) {
			if (keep == std::pair{this->problems[i].kind, this->problems[i].subject}) this->selected = static_cast<int>(i);
		}
		this->vscroll->SetCount(this->problems.size());
		this->UpdateButtons();
		this->SetDirty();
	}

	void UpdateButtons()
	{
		this->SetWidgetsDisabledState(this->selected < 0, WID_AL_GOTO, WID_AL_OPEN, WID_AL_IGNORE);
		this->SetWidgetDisabledState(WID_AL_SHOW_ALL, this->hidden == 0);
	}

	static int RowHeight()
	{
		return GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(4);
	}

	/** Red for what stands still, orange for what costs money, yellow for the rest. */
	static PixelColour ProblemColour(ProblemKind kind)
	{
		if (kind <= ProblemKind::Lost) return PC_RED;
		if (kind <= ProblemKind::TrackWorn) return PC_ORANGE;
		return PC_YELLOW;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_AL_SHOW_ALL) return GetString(STR_ALERTS_SHOW_ALL, this->hidden);
		if (widget == WID_AL_CAPTION) return GetString(STR_ALERTS_CAPTION, this->problems.size());
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		if (widget == WID_AL_SHOW_ALL) {
			size.width = std::max<uint>(size.width, GetStringBoundingBox(GetString(STR_ALERTS_SHOW_ALL, 999)).width + padding.width);
			return;
		}
		if (widget != WID_AL_LIST) return;
		resize.height = RowHeight();
		fill.height = resize.height;
		size.height = 10 * resize.height + WidgetDimensions::scaled.framerect.Vertical();
		size.width = std::max<uint>(size.width, ScaleGUITrad(460));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_AL_LIST) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		if (this->problems.empty()) {
			DrawStringMultiLine(ir, STR_ALERTS_NONE, TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle});
			return;
		}
		const int row = RowHeight();
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->problems);
		for (auto it = first; it != last; ++it) {
			const Rect line = ir.WithHeight(row);
			const bool is_selected = std::distance(this->problems.begin(), it) == this->selected;
			if (is_selected) GfxFillRect(line, PC_DARK_GREY);
			const int box = ScaleGUITrad(6);
			const int top = line.top + (row - box) / 2;
			GfxFillRect(line.left + ScaleGUITrad(2), top, line.left + ScaleGUITrad(2) + box, top + box, PC_BLACK);
			GfxFillRect(line.left + ScaleGUITrad(3), top + ScaleGUITrad(1), line.left + ScaleGUITrad(1) + box, top + box - ScaleGUITrad(1), ProblemColour(it->kind));
			DrawString(line.Indent(box + ScaleGUITrad(7), false).CentreToHeight(GetCharacterHeight(FontSize::Normal)), it->text, is_selected ? TextColour::White : TextColour::Black);
			ir.top += row;
		}
	}

	/** Where a problem is now; vehicles move on. */
	static TileIndex ProblemTile(const Problem &p)
	{
		if (const Vehicle *v = Vehicle::GetIfValid(p.vehicle); v != nullptr) return v->tile;
		return p.tile;
	}

	/** Open the window where a problem can be solved. */
	static void OpenProblem(const Problem &p)
	{
		switch (p.kind) {
			case ProblemKind::Contract: ShowContractsWindow(); break;
			case ProblemKind::TrackWorn: ShowTrackMaintenanceWindow(); break;
			case ProblemKind::LineLosing: ShowLinesWindow(_local_company); break;
			case ProblemKind::StationFull: if (Station::IsValidID(p.station)) ShowStationViewWindow(p.station); break;
			default:
				if (const Vehicle *v = Vehicle::GetIfValid(p.vehicle); v != nullptr) ShowVehicleViewWindow(v);
				break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		if (widget == WID_AL_SHOW_ALL) {
			ClearIgnoredProblems();
			this->Rebuild();
			return;
		}
		if (widget == WID_AL_LIST) {
			auto it = this->vscroll->GetScrolledItemFromWidget(this->problems, pt.y, this, WID_AL_LIST, WidgetDimensions::scaled.framerect.top);
			if (it == this->problems.end()) return;
			this->selected = static_cast<int>(std::distance(this->problems.begin(), it));
			this->UpdateButtons();
			this->SetDirty();
			GoToTile(ProblemTile(*it));
			if (click_count > 1) OpenProblem(*it);
			return;
		}
		if (this->selected < 0) return;
		const Problem &p = this->problems[this->selected];
		switch (widget) {
			case WID_AL_GOTO: GoToTile(ProblemTile(p)); break;
			case WID_AL_OPEN: OpenProblem(p); break;
			case WID_AL_IGNORE:
				_ignored_problems.emplace(p.kind, p.subject);
				this->Rebuild();
				break;
			default: break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_AL_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** Problems come and go. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(2), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_alerts_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_AL_CAPTION), SetStringTip(STR_ALERTS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_AL_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_AL_SCROLLBAR), SetToolTip(STR_ALERTS_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_AL_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_AL_GOTO), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_ALERTS_GOTO, STR_ALERTS_GOTO_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_AL_OPEN), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_ALERTS_OPEN, STR_ALERTS_OPEN_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_AL_IGNORE), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_ALERTS_IGNORE, STR_ALERTS_IGNORE_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_AL_SHOW_ALL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_ALERTS_SHOW_ALL, STR_ALERTS_SHOW_ALL_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _alerts_desc(
	WindowPosition::Automatic, "alerts", 0, 0,
	WindowClass::Alerts, WindowClass::None,
	{},
	_nested_alerts_widgets
);

/** Show the current problems of the local company. */
void ShowAlertsWindow()
{
	AllocateWindowDescFront<AlertsWindow>(_alerts_desc, 0);
}

/** Wear of the rail of the local company, and its automatic renewal. */
struct TrackMaintenanceWindow : Window {
	static constexpr std::array<uint8_t, 5> PERCENTS = {25, 45, 60, 80, 100}; ///< Wear the player can choose from.

	TrackRenewal renewal{}; ///< The settings.
	TrackWearSummary summary{}; ///< The wear.

	TrackMaintenanceWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		this->OnInvalidateData();
	}

	void Post(bool enabled, uint8_t percent, Money budget)
	{
		Command<Commands::SetTrackRenewal>::Post(STR_ERROR_CAN_T_RENEW_TRACK, enabled, percent, budget);
	}

	std::string InfoText() const
	{
		if (!_gameplay_options.track_wear) return GetString(STR_TRACKM_OFF);
		std::string text = GetString(STR_TRACKM_WEAR, this->summary.tiles, this->summary.worn, this->summary.very_worn);
		text += "\n" + GetString(STR_TRACKM_DUE, this->summary.due, this->renewal.percent, this->summary.due_cost);
		text += "\n" + (this->renewal.enabled ? GetString(STR_TRACKM_LAST_MONTH, this->renewal.renewed_last_month, this->renewal.spent_last_month) : GetString(STR_TRACKM_NOT_AUTOMATIC));
		return text;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TM_PERCENT) return GetString(STR_TRACKM_PERCENT, this->renewal.percent);
		if (widget == WID_TM_BUDGET) return GetString(STR_TRACKM_BUDGET, this->renewal.budget);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_TM_INFO:
				size.width = std::max<uint>(size.width, ScaleGUITrad(330));
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) * 5 + WidgetDimensions::scaled.framerect.Vertical());
				break;
			case WID_TM_BUDGET:
				size.width = std::max<uint>(size.width, GetStringBoundingBox(GetString(STR_TRACKM_BUDGET, 999999999)).width + padding.width);
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_TM_INFO) return;
		DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), this->InfoText(), TextColour::Black);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_TM_AUTO:
				this->Post(!this->renewal.enabled, this->renewal.percent, this->renewal.budget);
				break;

			case WID_TM_PERCENT: {
				DropDownList list;
				for (uint8_t p : PERCENTS) list.push_back(MakeDropDownListStringItem(GetString(STR_TRACKM_PERCENT_ITEM, p), p));
				ShowDropDownList(this, std::move(list), this->renewal.percent, WID_TM_PERCENT);
				break;
			}

			case WID_TM_BUDGET:
				ShowQueryString(GetString(STR_JUST_INT, this->renewal.budget * GetCurrency().rate), STR_TRACKM_BUDGET_QUERY, 12, this, CS_NUMERAL, {});
				break;

			case WID_TM_RENEW_ALL:
				Command<Commands::RenewAllTrack>::Post(STR_ERROR_CAN_T_RENEW_TRACK, this->renewal.percent);
				break;

			case WID_TM_WORST:
				GoToTile(this->summary.worst);
				break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_TM_PERCENT) this->Post(this->renewal.enabled, static_cast<uint8_t>(index), this->renewal.budget);
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value()) return;
		const auto value = ParseInteger<uint64_t>(*str, 10, true);
		if (!value.has_value()) return;
		this->Post(this->renewal.enabled, this->renewal.percent, static_cast<int64_t>(*value / GetCurrency().rate));
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		const bool valid = Company::IsValidID(_local_company);
		this->renewal = GetTrackRenewal(_local_company);
		this->summary = valid ? GetTrackWearSummary(_local_company, this->renewal.percent) : TrackWearSummary{};
		this->SetWidgetLoweredState(WID_TM_AUTO, this->renewal.enabled);
		this->SetWidgetsDisabledState(!valid || !_gameplay_options.track_wear, WID_TM_AUTO, WID_TM_PERCENT, WID_TM_BUDGET);
		this->SetWidgetDisabledState(WID_TM_RENEW_ALL, !_gameplay_options.track_wear || this->summary.due == 0);
		this->SetWidgetDisabledState(WID_TM_WORST, this->summary.worst == INVALID_TILE);
		this->SetDirty();
	}

	/** Rail wears while playing. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		this->OnInvalidateData();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_track_maintenance_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_TRACKM_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TM_INFO), SetFill(1, 0), EndContainer(),
	NWidget(WWT_TEXTBTN, Colours::Brown, WID_TM_AUTO), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_TRACKM_AUTO, STR_TRACKM_AUTO_TOOLTIP),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_TM_PERCENT), SetFill(1, 0), SetToolTip(STR_TRACKM_PERCENT_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TM_BUDGET), SetFill(1, 0), SetToolTip(STR_TRACKM_BUDGET_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TM_RENEW_ALL), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_TRACKM_RENEW_ALL, STR_TRACKM_RENEW_ALL_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TM_WORST), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_TRACKM_WORST, STR_TRACKM_WORST_TOOLTIP),
	EndContainer(),
};

static WindowDesc _track_maintenance_desc(
	WindowPosition::Automatic, "track_maintenance", 0, 0,
	WindowClass::TrackMaintenance, WindowClass::None,
	{},
	_nested_track_maintenance_widgets
);

/** Show the wear of the rail of the local company and its automatic renewal. */
void ShowTrackMaintenanceWindow()
{
	AllocateWindowDescFront<TrackMaintenanceWindow>(_track_maintenance_desc, 0);
}
