/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file connections_gui.cpp Window of the passengers and cargo that companies pass on to each other. */

#include "stdafx.h"
#include "company_base.h"
#include "company_gui.h"
#include "game_stats.h"
#include "gameplay.h"
#include "gfx_func.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

/** Widgets of the #ConnectionsWindow class. */
enum ConnectionsWidgets : WidgetID {
	WID_CN_TEXT, ///< The companies.
};

/** What each other company brings to this one, and gets from it. */
struct ConnectionsWindow : Window {
	/** One other company. */
	struct Row {
		CompanyID other; ///< The company.
		Connection from; ///< What it brought.
		Connection to; ///< What it got.
	};
	std::vector<Row> rows{}; ///< The other companies, the most important first.

	ConnectionsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->Collect(CompanyID(number));
		this->InitNested(number);
		this->owner = CompanyID(number);
	}

	void Collect(CompanyID company)
	{
		this->rows.clear();
		for (const Company *c : Company::Iterate()) {
			if (c->index == company) continue;
			auto from = _connections.find({company, c->index}), to = _connections.find({c->index, company});
			if (from == _connections.end() && to == _connections.end()) continue;
			this->rows.push_back({c->index, from == _connections.end() ? Connection{} : from->second, to == _connections.end() ? Connection{} : to->second});
		}
		std::ranges::stable_sort(this->rows, std::greater{}, [](const Row &r) { return r.from.income_this_year + r.from.income_last_year; });
	}

	static int RowHeight()
	{
		return 3 * GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(6);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == 0 && stringid == STR_CONNECTIONS_CAPTION) return GetString(stringid, this->window_number);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_CN_TEXT) return;
		size.width = std::max<uint>(size.width, ScaleGUITrad(440));
		for (const Row &r : this->rows) {
			size.width = std::max({size.width, GetStringBoundingBox(this->From(r)).width + ScaleGUITrad(40), GetStringBoundingBox(this->To(r)).width + ScaleGUITrad(40)});
		}
		size.height = GetStringHeight(STR_CONNECTIONS_HELP, size.width - WidgetDimensions::scaled.framerect.Horizontal()) + ScaleGUITrad(6)
				+ static_cast<int>(std::max<size_t>(1, this->rows.size())) * RowHeight() + WidgetDimensions::scaled.framerect.Vertical();
	}

	static std::string From(const Row &r)
	{
		return GetString(STR_CONNECTIONS_FROM, r.from.amount_this_year, r.from.income_this_year, r.from.amount_last_year, r.from.income_last_year);
	}

	static std::string To(const Row &r)
	{
		return GetString(STR_CONNECTIONS_TO, r.to.amount_this_year, r.to.income_this_year, r.to.amount_last_year, r.to.income_last_year);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_CN_TEXT) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		ir.top = DrawStringMultiLine(ir, STR_CONNECTIONS_HELP, TextColour::Black) + ScaleGUITrad(6);
		if (this->rows.empty()) {
			DrawString(ir, STR_CONNECTIONS_NONE, TextColour::Grey);
			return;
		}
		const Dimension icon = GetSpriteSize(SPR_COMPANY_ICON);
		const int line = GetCharacterHeight(FontSize::Normal);
		for (const Row &row : this->rows) {
			if (!Company::IsValidID(row.other)) continue;
			DrawCompanyIcon(row.other, ir.left, CentreBounds(ir.top, ir.top + line, icon.height));
			const Rect text = ir.Indent(icon.width + ScaleGUITrad(6), false);
			DrawString(text.left, text.right, ir.top, GetString(STR_COMPANY_NAME, row.other), TextColour::White);
			DrawString(text.left, text.right, ir.top + line, this->From(row));
			DrawString(text.left, text.right, ir.top + 2 * line, this->To(row));
			ir.top += RowHeight();
		}
	}

	/** Keep the numbers up to date; the window grows when a company joins. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(2), [this](auto) {
		const size_t before = this->rows.size();
		this->Collect(CompanyID(this->window_number));
		if (this->rows.size() != before) this->ReInit();
		this->SetDirty();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_connections_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey), SetStringTip(STR_CONNECTIONS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_CN_TEXT), EndContainer(),
};

static WindowDesc _connections_desc(
	WindowPosition::Automatic, {}, 0, 0,
	WindowClass::Connections, WindowClass::None,
	{},
	_nested_connections_widgets
);

/**
 * Show what other companies bring to a company, and get from it.
 * @param company The company.
 */
void ShowConnectionsWindow(CompanyID company)
{
	if (Company::IsValidID(company)) AllocateWindowDescFront<ConnectionsWindow>(_connections_desc, company);
}
