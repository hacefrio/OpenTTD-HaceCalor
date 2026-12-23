/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fares_gui.cpp Window with the prices of the tickets of a company. */

#include "stdafx.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "fares.h"
#include "gameplay_cmd.h"
#include "gfx_func.h"
#include "lines.h"
#include "order_base.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/fares_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** The prices of a company: for everything, for each type of transport, and for each line. */
struct FaresWindow : Window {
	/** A price that can be changed. */
	struct Row {
		uint8_t target = 0; ///< The price of the company it is, see #CmdSetFare; not for lines.
		VehicleID line = VehicleID::Invalid(); ///< The first vehicle of the line, if it is a line.
		std::string name; ///< What to show.
		uint own = 0; ///< Its own price; 0 if it uses a more general one.
		uint fare = 0; ///< The price in use.
		uint speed = 0; ///< Speed of the line.
		uint appeal = 0; ///< Passengers it attracts.
		std::vector<FareService> rivals; ///< Who offers the same.
	};
	static constexpr size_t GENERAL_ROWS = 5; ///< Rows that are no lines.

	std::vector<Row> rows{};
	Scrollbar *vscroll = nullptr;
	int selected = 0;
	int line_height = 0;

	FaresWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_FA_SCROLLBAR);
		this->FinishInitNested(number);
		this->owner = CompanyID(number);
		this->BuildRows();
	}

	void BuildRows()
	{
		const CompanyID company = CompanyID(this->window_number);
		const Company *c = Company::GetIfValid(company);
		if (c == nullptr) return;
		const VehicleID keep = this->selected < static_cast<int>(this->rows.size()) ? this->rows[this->selected].line : VehicleID::Invalid();

		this->rows.clear();
		static constexpr StringID names[GENERAL_ROWS] = {STR_FARES_ALL, STR_FARES_TRAINS, STR_FARES_ROAD, STR_FARES_SHIPS, STR_FARES_AIRCRAFT};
		for (uint8_t i = 0; i < GENERAL_ROWS; i++) {
			Row row;
			row.target = i;
			row.name = GetString(names[i]);
			row.own = c->fares[i];
			row.fare = c->fares[i] != 0 ? c->fares[i] : c->fares[0];
			this->rows.push_back(std::move(row));
		}
		std::vector<LineRow> lines = CollectLines(company);
		std::ranges::sort(lines, [](const LineRow &a, const LineRow &b) {
			const Vehicle *va = Vehicle::Get(a.first), *vb = Vehicle::Get(b.first);
			return std::pair{va->type, va->unitnumber} < std::pair{vb->type, vb->unitnumber};
		});
		const FareServices services = CollectFareServices();
		for (const LineRow &line : lines) {
			const Vehicle *v = Vehicle::Get(line.first);
			if (v->orders == nullptr || !IsPassengerLine(v->orders)) continue;
			Row row;
			row.line = line.first;
			row.name = GetString(STR_FARES_LINE, line.first, GetLineRouteText(line));
			row.own = v->orders->fare;
			row.fare = GetLineFare(v->orders);
			row.speed = std::max(1, v->GetDisplayMaxSpeed());
			row.rivals = GetRivalServices(v->orders, services);
			row.appeal = GetLineAppeal(v->orders, services);
			this->rows.push_back(std::move(row));
		}
		if (keep != VehicleID::Invalid()) {
			auto it = std::ranges::find(this->rows, keep, &Row::line);
			this->selected = it == this->rows.end() ? 0 : static_cast<int>(it - this->rows.begin());
		}
		this->vscroll->SetCount(this->rows.size());
		this->UpdateButtons();
		this->SetDirty();
	}

	const Row *Selected() const
	{
		return this->selected >= 0 && this->selected < static_cast<int>(this->rows.size()) ? &this->rows[this->selected] : nullptr;
	}

	void UpdateButtons()
	{
		const Row *row = this->Selected();
		const bool mine = row != nullptr && this->window_number == _local_company;
		this->SetWidgetDisabledState(WID_FA_DOWN, !mine || row->fare <= FARE_MIN);
		this->SetWidgetDisabledState(WID_FA_UP, !mine || row->fare >= FARE_MAX);
		this->SetWidgetDisabledState(WID_FA_DEFAULT, !mine || (this->selected == 0 ? row->fare == FARE_NORMAL : row->own == 0));
		this->SetWidgetDisabledState(WID_FA_UNDERCUT, !mine || row->rivals.empty() || row->rivals.front().fare <= FARE_MIN);
	}

	/** Ask for another price for the chosen row. */
	void Change(const Row &row, uint16_t percent)
	{
		if (row.line != VehicleID::Invalid()) {
			Command<Commands::SetLineFare>::Post(STR_ERROR_CAN_T_CHANGE_FARE, row.line, percent);
		} else {
			Command<Commands::SetFare>::Post(STR_ERROR_CAN_T_CHANGE_FARE, row.target, percent);
		}
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_FA_CAPTION) return GetString(STR_FARES_CAPTION, this->window_number);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_FA_HEADER:
				size.height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				break;

			case WID_FA_LIST:
				this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				resize.height = fill.height = this->line_height;
				size.height = this->line_height * 12;
				size.width = std::max<uint>(size.width, ScaleGUITrad(560));
				break;

			case WID_FA_INFO:
				size.height = GetCharacterHeight(FontSize::Normal) * 5 + WidgetDimensions::scaled.framerect.Vertical();
				break;

			default: break;
		}
	}

	/** Draw one line of the table: the name to the left, three columns to the right. */
	static void DrawColumns(const Rect &r, const std::string &name, const std::string &fare, const std::string &rival, const std::string &appeal, TextColour colour)
	{
		const int fare_width = ScaleGUITrad(90), rival_width = ScaleGUITrad(100), appeal_width = ScaleGUITrad(90);
		DrawString(r.WithWidth(appeal_width, true), appeal, colour, AlignmentH::End);
		DrawString(r.Indent(appeal_width, true).WithWidth(rival_width, true), rival, colour, AlignmentH::End);
		DrawString(r.Indent(appeal_width + rival_width, true).WithWidth(fare_width, true), fare, colour, AlignmentH::End);
		DrawString(r.Indent(appeal_width + rival_width + fare_width + ScaleGUITrad(6), true), name, colour);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_FA_HEADER:
				DrawColumns(r.Shrink(WidgetDimensions::scaled.matrix), GetString(STR_FARES_HEADER_NAME), GetString(STR_FARES_HEADER_FARE), GetString(STR_FARES_HEADER_RIVAL), GetString(STR_FARES_HEADER_APPEAL), TextColour::Black);
				break;

			case WID_FA_LIST: {
				Rect line = r.WithHeight(this->line_height);
				const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
				for (auto it = first; it != last; ++it) {
					const int index = static_cast<int>(it - this->rows.begin());
					const bool chosen = index == this->selected;
					if (chosen) GfxFillRect(line.Shrink(WidgetDimensions::scaled.bevel), PC_DARK_GREY);
					const std::string fare = GetString(it->own != 0 ? STR_FARES_PERCENT : STR_FARES_PERCENT_GENERAL, it->fare);
					const std::string rival = it->rivals.empty() ? (it->line == VehicleID::Invalid() ? std::string{} : "-") : GetString(STR_FARES_PERCENT, it->rivals.front().fare);
					const std::string appeal = it->line == VehicleID::Invalid() ? std::string{} : GetString(STR_FARES_PERCENT, it->appeal);
					DrawColumns(line.Shrink(WidgetDimensions::scaled.matrix), it->name, fare, rival, appeal, chosen ? TextColour::White : it->own != 0 ? TextColour::Gold : TextColour::Black);
					line = line.Translate(0, this->line_height);
				}
				break;
			}

			case WID_FA_INFO: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				const Row *row = this->Selected();
				if (row == nullptr) break;
				if (row->line == VehicleID::Invalid()) {
					DrawStringMultiLine(ir, this->selected == 0 ? STR_FARES_HELP_ALL : STR_FARES_HELP_TYPE, TextColour::Black);
					break;
				}
				ir.top = DrawStringMultiLine(ir, GetString(STR_FARES_INFO_LINE, row->fare, row->speed, row->appeal), TextColour::Black);
				if (row->rivals.empty()) {
					DrawStringMultiLine(ir, STR_FARES_INFO_ALONE, TextColour::Black);
					break;
				}
				const FareService &cheap = row->rivals.front();
				ir.top = DrawStringMultiLine(ir, GetString(STR_FARES_INFO_CHEAPEST, cheap.company, cheap.fare, cheap.speed), TextColour::Black);
				const auto fast = std::ranges::max_element(row->rivals, {}, &FareService::speed);
				if (fast->company != cheap.company) ir.top = DrawStringMultiLine(ir, GetString(STR_FARES_INFO_FASTEST, fast->company, fast->fare, fast->speed), TextColour::Black);
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget == WID_FA_LIST) {
			auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_FA_LIST);
			if (it == this->rows.end()) return;
			this->selected = static_cast<int>(it - this->rows.begin());
			this->UpdateButtons();
			this->SetDirty();
			return;
		}
		const Row *row = this->Selected();
		if (row == nullptr || this->window_number != _local_company) return;
		const uint step = IsCtrlPressed() ? 1 : 10;
		switch (widget) {
			case WID_FA_DOWN: this->Change(*row, static_cast<uint16_t>(std::max<uint>(FARE_MIN, row->fare - std::min(step, row->fare)))); break;
			case WID_FA_UP: this->Change(*row, static_cast<uint16_t>(std::min<uint>(FARE_MAX, row->fare + step))); break;
			case WID_FA_DEFAULT: this->Change(*row, this->selected == 0 ? FARE_NORMAL : 0); break;
			case WID_FA_UNDERCUT:
				if (!row->rivals.empty()) this->Change(*row, static_cast<uint16_t>(std::max<uint>(FARE_MIN, row->rivals.front().fare - 5)));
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
		this->vscroll->SetCapacityFromWidget(this, WID_FA_LIST);
	}

	/** Lines come and go, and rivals change their prices. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) { this->BuildRows(); }};
};

static constexpr std::initializer_list<NWidgetPart> _nested_fares_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_FA_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_DEFSIZEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_VERTICAL),
			NWidget(WWT_PANEL, Colours::Grey, WID_FA_HEADER), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_FARES_LIST_TOOLTIP), EndContainer(),
			NWidget(WWT_PANEL, Colours::Grey, WID_FA_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_FA_SCROLLBAR), EndContainer(),
		EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Grey, WID_FA_SCROLLBAR),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_FA_INFO), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_FA_DOWN), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_DOWN, STR_FARES_DOWN_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_FA_UP), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_UP, STR_FARES_UP_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_FA_DEFAULT), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_DEFAULT, STR_FARES_DEFAULT_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_FA_UNDERCUT), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_FARES_UNDERCUT, STR_FARES_UNDERCUT_TOOLTIP),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _fares_desc(
	WindowPosition::Automatic, "fares", 600, 320,
	WindowClass::Fares, WindowClass::None,
	{},
	_nested_fares_widgets
);

/**
 * Show the prices of a company.
 * @param company The company.
 */
void ShowFaresWindow(CompanyID company)
{
	if (Company::IsValidID(company)) AllocateWindowDescFront<FaresWindow>(_fares_desc, company);
}
