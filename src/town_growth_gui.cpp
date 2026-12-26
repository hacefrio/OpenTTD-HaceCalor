/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_growth_gui.cpp Window that tells how a town grows, and what holds it back. */

#include "stdafx.h"
#include "gameplay.h"
#include "gfx_func.h"
#include "palette_func.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_game_tick.h"
#include "timer/timer_window.h"
#include "town.h"
#include "town_destinations.h"
#include "town_growth.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/town_growth_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** How a town grows, and what holds it back. */
struct TownGrowthWindow : Window {
	static constexpr uint ADVICE_LINES = 7; ///< Lines of advice there is room for.

	TownService service{}; ///< How good the transport is.
	TownCoverage coverage{}; ///< Which houses are close to a station.
	std::vector<std::string> advice; ///< What to do, the most useful first.

	TownGrowthWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		this->Rebuild();
	}

	Town *GetTown() const { return Town::Get(static_cast<TownID>(this->window_number)); }

	void Rebuild()
	{
		Town *t = this->GetTown();
		this->service = GetTownService(t);
		this->coverage = GetTownCoverage(t);
		const TownService &s = this->service;
		const TownRank rank = GetTownRank(t);

		std::vector<std::pair<uint, std::string>> found; // How many points there are to win, and how.
		if (s.stations == 0) {
			found.emplace_back(100, GetString(STR_TOWN_GROWTH_ADVICE_NOTHING));
		} else {
			if (s.lacks_transport) found.emplace_back(90, GetString(rank == TownRank::Metropolis ? STR_TOWN_GROWTH_ADVICE_METRO : STR_TOWN_GROWTH_ADVICE_RAIL, TOWN_SCORE_LIMIT));
			const uint carried = TOWN_SCORE_CARRIED - s.carried_points;
			const uint missing = this->coverage.houses == 0 ? 0 : 100 - this->coverage.covered * 100 / this->coverage.houses;
			if (carried > 3) {
				if (missing >= 15 && this->coverage.worst != Direction::Invalid) {
					found.emplace_back(carried, GetString(STR_TOWN_GROWTH_ADVICE_COVERAGE, missing, STR_TOWN_GROWTH_NORTH + to_underlying(this->coverage.worst) / 2));
				} else {
					found.emplace_back(carried, GetString(STR_TOWN_GROWTH_ADVICE_CARRIED, s.carried));
				}
			}
			if (s.destinations < s.wanted_destinations) found.emplace_back(TOWN_SCORE_DESTINATIONS - s.destination_points, GetString(STR_TOWN_GROWTH_ADVICE_DESTINATIONS, s.wanted_destinations - s.destinations));
			if (TOWN_SCORE_SERVICE - s.service_points > 3) found.emplace_back(TOWN_SCORE_SERVICE - s.service_points, GetString(STR_TOWN_GROWTH_ADVICE_SERVICE));
			if (s.jam_points > 0) found.emplace_back(s.jam_points, GetString(STR_TOWN_GROWTH_ADVICE_JAMS, s.jams));
		}
		std::ranges::stable_sort(found, std::greater<>{}, [](const auto &f) { return f.first; });
		this->advice.clear();
		for (auto &[points, text] : found) this->advice.push_back(std::move(text));
		if (this->advice.empty()) this->advice.push_back(GetString(STR_TOWN_GROWTH_ADVICE_GOOD));
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TG_CAPTION) return GetString(STR_TOWN_GROWTH_CAPTION, this->window_number);
		return this->Window::GetWidgetString(widget, stringid);
	}

	static int BarHeight() { return ScaleGUITrad(9); }
	static int LineHeight() { return GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(3); }

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_TG_RANK:
				size.width = std::max<uint>(size.width, ScaleGUITrad(400));
				size.height = 3 * LineHeight() + BarHeight() + ScaleGUITrad(3) + WidgetDimensions::scaled.framerect.Vertical();
				break;
			case WID_TG_SCORE: size.height = 5 * LineHeight() + BarHeight() + ScaleGUITrad(3) + WidgetDimensions::scaled.framerect.Vertical(); break;
			case WID_TG_ADVICE: size.height = (ADVICE_LINES + 1) * LineHeight() + WidgetDimensions::scaled.framerect.Vertical(); break;
			default: break;
		}
	}

	/** A bar that is filled for a part. */
	static void DrawBar(Rect r, uint64_t part, uint64_t all, PixelColour colour)
	{
		GfxFillRect(r, PC_BLACK);
		const Rect inner = r.Shrink(ScaleGUITrad(1));
		if (part > 0 && all > 0) GfxFillRect(inner.left, inner.top, inner.left + static_cast<int>((inner.Width() - 1) * std::min(part, all) / all), inner.bottom, colour);
	}

	void DrawRank(Rect ir) const
	{
		const Town *t = this->GetTown();
		const TownRank rank = GetTownRank(t);
		const uint next = to_underlying(rank) + 1;
		DrawString(ir, GetString(STR_TOWN_GROWTH_RANK, STR_TOWN_RANK_VILLAGE + to_underlying(rank), t->cache.population, t->cache.towers), TextColour::Black);
		ir.top += LineHeight();
		if (next < to_underlying(TownRank::End)) {
			DrawString(ir, GetString(STR_TOWN_GROWTH_NEXT_RANK, STR_TOWN_RANK_VILLAGE + next, TOWN_RANK_POPULATION[next]), TextColour::Black);
			ir.top += LineHeight();
			DrawBar(ir.WithHeight(BarHeight()), t->cache.population, TOWN_RANK_POPULATION[next], PC_LIGHT_BLUE);
		} else {
			DrawString(ir, STR_TOWN_GROWTH_TOP_RANK, TextColour::Black);
			ir.top += LineHeight();
			DrawBar(ir.WithHeight(BarHeight()), 1, 1, PC_LIGHT_BLUE);
		}
		ir.top += BarHeight() + ScaleGUITrad(3);
		if (!t->flags.Test(TownFlag::IsGrowing)) {
			DrawString(ir, STR_TOWN_GROWTH_NOT_GROWING, TextColour::Black);
		} else {
			DrawString(ir, GetString(STR_TOWN_GROWTH_SPEED, std::max(1, RoundDivSU(t->growth_rate + 1, Ticks::DAY_TICKS))), TextColour::Black);
		}
	}

	void DrawScore(Rect ir) const
	{
		const TownService &s = this->service;
		DrawString(ir, GetString(STR_TOWN_GROWTH_SCORE, s.score), TextColour::Black);
		ir.top += LineHeight();
		DrawBar(ir.WithHeight(BarHeight()), s.score, 100, s.score >= 65 ? PC_GREEN : s.score >= 35 ? PC_YELLOW : PC_RED);
		ir.top += BarHeight() + ScaleGUITrad(3);

		const int bar = ScaleGUITrad(90), gap = ScaleGUITrad(6);
		auto row = [&](const std::string &text, uint points, uint most, PixelColour colour) {
			const Rect line = ir.WithHeight(GetCharacterHeight(FontSize::Normal));
			DrawString(line.Indent(bar + gap, true), text, TextColour::Black);
			DrawBar(line.WithWidth(bar, true).CentreToHeight(BarHeight()), points, most, colour);
			ir.top += LineHeight();
		};
		row(GetString(STR_TOWN_GROWTH_CARRIED, s.carried, s.carried_points, TOWN_SCORE_CARRIED), s.carried_points, TOWN_SCORE_CARRIED, PC_GREEN);
		row(GetString(STR_TOWN_GROWTH_DESTINATIONS, s.destinations, s.wanted_destinations, s.destination_points, TOWN_SCORE_DESTINATIONS), s.destination_points, TOWN_SCORE_DESTINATIONS, PC_GREEN);
		row(GetString(STR_TOWN_GROWTH_SERVICE, s.rating, s.service_points, TOWN_SCORE_SERVICE), s.service_points, TOWN_SCORE_SERVICE, PC_GREEN);
		row(GetString(STR_TOWN_GROWTH_JAMS, s.jams, s.jam_points), s.jam_points, TOWN_SCORE_JAMS, PC_RED);
	}

	void DrawAdvice(Rect ir) const
	{
		DrawString(ir, _gameplay_options.town_growth ? STR_TOWN_GROWTH_ADVICE : STR_TOWN_GROWTH_OFF, TextColour::Gold);
		ir.top += LineHeight();
		for (const std::string &text : this->advice) {
			if (ir.top + GetStringHeight(text, ir.Width()) > ir.bottom + 1) break;
			ir.top = DrawStringMultiLine(ir, text, TextColour::Black) + ScaleGUITrad(3);
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		if (widget == WID_TG_RANK) this->DrawRank(ir);
		if (widget == WID_TG_SCORE) this->DrawScore(ir);
		if (widget == WID_TG_ADVICE) this->DrawAdvice(ir);
	}

	void OnPaint() override
	{
		extern const Town *_viewport_highlight_town;
		this->SetWidgetLoweredState(WID_TG_CATCHMENT, _viewport_highlight_town == this->GetTown());
		this->DrawWidgets();
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_TG_GOTO: ScrollMainWindowToTile(this->GetTown()->xy); break;
			case WID_TG_CATCHMENT: SetViewportCatchmentTown(this->GetTown(), !this->IsWidgetLowered(WID_TG_CATCHMENT)); break;
			case WID_TG_DESTINATIONS: ShowTownDestinations(this->GetTown()->index); break;
			default: break;
		}
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		SetViewportCatchmentTown(this->GetTown(), false);
		this->Window::Close();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** Ratings and routes change all the time. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(5), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_town_growth_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_TG_CAPTION), SetToolTip(STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TG_RANK), SetFill(1, 0), SetToolTip(STR_TOWN_GROWTH_RANK_TOOLTIP), EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TG_SCORE), SetFill(1, 0), SetToolTip(STR_TOWN_GROWTH_SCORE_TOOLTIP), EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TG_ADVICE), SetFill(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TG_GOTO), SetFill(1, 0), SetStringTip(STR_CONTRACTS_GOTO, STR_TOWN_VIEW_CENTER_TOOLTIP),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_TG_CATCHMENT), SetFill(1, 0), SetStringTip(STR_BUTTON_CATCHMENT, STR_TOOLTIP_CATCHMENT),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TG_DESTINATIONS), SetFill(1, 0), SetStringTip(STR_TOWN_VIEW_DESTINATIONS, STR_TOWN_VIEW_DESTINATIONS_TOOLTIP),
	EndContainer(),
};

static WindowDesc _town_growth_desc(
	WindowPosition::Automatic, "town_growth", 0, 0,
	WindowClass::TownGrowth, WindowClass::None,
	{},
	_nested_town_growth_widgets
);

/** Show how a town grows, and what holds it back. */
void ShowTownGrowthWindow(TownID town)
{
	AllocateWindowDescFront<TownGrowthWindow>(_town_growth_desc, town);
}
