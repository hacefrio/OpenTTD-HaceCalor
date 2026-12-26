/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */
/** @file challenges_gui.cpp Window with the challenges. */

#include "stdafx.h"
#include "challenges.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "gfx_func.h"
#include "palette_func.h"
#include "strings_func.h"
#include "textbuf_gui.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "town.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/challenges_widget.h"

#include "table/strings.h"

#include "safeguards.h"

static constexpr uint CHALLENGES = to_underlying(ChallengeKind::End); ///< Number of challenges.

/** The colour of a medal. */
static PixelColour GetMedalColour(Medal medal)
{
	switch (medal) {
		case Medal::Gold: return PC_YELLOW;
		case Medal::Silver: return PC_WHITE;
		case Medal::Bronze: return PC_ORANGE;
		default: return PC_DARK_GREY;
	}
}

/** The challenges to choose from, and how far the one going on is. */
struct ChallengesWindow : Window {
	uint selected = 0; ///< Selected challenge.

	ChallengesWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		if (const Challenge *ch = GetOwn(); ch != nullptr) this->selected = to_underlying(ch->kind);
		this->UpdateButtons();
	}

	/** The challenge the player is doing, or \c nullptr. */
	static const Challenge *GetOwn()
	{
		auto it = _challenges.find(_local_company);
		return it == _challenges.end() ? nullptr : &it->second;
	}

	void UpdateButtons()
	{
		const bool company = Company::IsValidID(_local_company), busy = GetOwn() != nullptr;
		this->SetWidgetDisabledState(WID_CH_START, !company || busy);
		this->SetWidgetDisabledState(WID_CH_GIVE_UP, !company || !busy);
	}

	static int RowHeight()
	{
		return 2 * GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(6);
	}

	/** Room for the medal of a row. */
	static int MedalWidth()
	{
		return ScaleGUITrad(22);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_CH_LIST:
				size.height = CHALLENGES * RowHeight() + WidgetDimensions::scaled.framerect.Vertical();
				for (uint i = 0; i < CHALLENGES; i++) {
					size.width = std::max<uint>(size.width, GetStringBoundingBox(GetChallengeText(static_cast<ChallengeKind>(i))).width + MedalWidth() + ScaleGUITrad(24));
				}
				break;

			case WID_CH_STATUS:
				size.height = 4 * GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(18) + WidgetDimensions::scaled.framerect.Vertical();
				break;
		}
	}

	void DrawList(Rect ir) const
	{
		const Challenge *own = GetOwn();
		for (uint i = 0; i < CHALLENGES; i++) {
			const ChallengeKind kind = static_cast<ChallengeKind>(i);
			const Rect box = ir.WithHeight(RowHeight());
			const bool chosen = i == this->selected, doing = own != nullptr && own->kind == kind;
			if (chosen) GfxFillRect(box, PC_DARK_GREY);

			/* The best medal of all games. */
			const Medal medal = GetBestMedal(kind);
			const int size = ScaleGUITrad(12), top = CentreBounds(box.top, box.bottom, size), left = box.left + ScaleGUITrad(4);
			GfxFillRect(left, top, left + size, top + size, PC_BLACK);
			GfxFillRect(left + ScaleGUITrad(1), top + ScaleGUITrad(1), left + size - ScaleGUITrad(1), top + size - ScaleGUITrad(1), GetMedalColour(medal));

			Rect text = box.Indent(MedalWidth(), false).Shrink(ScaleGUITrad(3), ScaleGUITrad(2));
			std::string name = GetString(doing ? STR_CHALLENGES_NAME_DOING : STR_CHALLENGES_NAME, STR_CHALLENGE_NAME_TOLLS + i);
			if (medal != Medal::None && !doing) name = GetString(STR_CHALLENGES_NAME_MEDAL, STR_CHALLENGE_NAME_TOLLS + i, STR_CHALLENGE_MEDAL_NONE + to_underlying(medal));
			DrawString(text, name, chosen ? TextColour::White : TextColour::Gold);
			text.top += GetCharacterHeight(FontSize::Normal);
			DrawString(text.Indent(ScaleGUITrad(8), false), GetChallengeText(kind, doing ? own->town : TownID::Invalid()), chosen ? TextColour::White : TextColour::Black);
			ir.top += RowHeight();
		}
	}

	void DrawStatus(Rect ir) const
	{
		const Challenge *ch = GetOwn();
		if (ch == nullptr) {
			DrawStringMultiLine(ir, STR_CHALLENGES_NONE_DOING, TextColour::Black);
			return;
		}
		const ChallengeSpec &spec = GetChallengeSpec(ch->kind);
		const int line = GetCharacterHeight(FontSize::Normal);
		DrawString(ir, GetString(STR_CHALLENGES_DOING, STR_CHALLENGE_NAME_TOLLS + to_underlying(ch->kind)), TextColour::Black);
		ir.top += line + ScaleGUITrad(2);
		StringID str = STR_CHALLENGES_PROGRESS;
		if (ch->kind == ChallengeKind::Tolls || ch->kind == ChallengeKind::NoDebt) str = STR_CHALLENGES_PROGRESS_MONEY;
		if (ch->kind == ChallengeKind::Leader) str = STR_CHALLENGES_PROGRESS_LEADER;
		DrawString(ir, GetString(str, ch->progress, spec.goal), TextColour::Black);
		ir.top += line + ScaleGUITrad(2);

		/* How far it is, above how much of the time is gone; the marks are the ends of gold and silver. */
		const TimerGameEconomy::Date now = TimerGameEconomy::date;
		const int all = (ch->GetEnd() - ch->start).base(), used = std::clamp((now - ch->start).base(), 0, all);
		const Rect bar = ir.WithHeight(ScaleGUITrad(10));
		GfxFillRect(bar, PC_BLACK);
		const Rect inner = bar.Shrink(ScaleGUITrad(1));
		const int half = inner.Height() / 2, width = inner.Width() - 1;
		if (ch->progress > 0) GfxFillRect(inner.left, inner.top, inner.left + static_cast<int>(width * ch->progress / spec.goal), inner.top + half - 1, PC_GREEN);
		if (used > 0) GfxFillRect(inner.left, inner.top + half, inner.left + static_cast<int>(int64_t{width} * used / all), inner.bottom, PC_RED);
		for (const auto &[part, medal] : {std::pair{2, Medal::Gold}, std::pair{3, Medal::Silver}}) {
			const int x = inner.left + width * part / 4;
			GfxFillRect(x, inner.top, x + ScaleGUITrad(1), inner.bottom, GetMedalColour(medal));
		}
		ir.top += ScaleGUITrad(12);

		const Medal medal = ch->GetMedal(now);
		int end = all;
		if (medal == Medal::Gold) end = all / 2;
		if (medal == Medal::Silver) end = all * 3 / 4;
		DrawString(ir, GetString(STR_CHALLENGES_TIME, STR_CHALLENGE_MEDAL_NONE + to_underlying(std::max(Medal::Bronze, medal)), GetShownDate(ch->start + end), GetShownDate(ch->GetEnd())), TextColour::Black);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		const Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		if (widget == WID_CH_LIST) this->DrawList(ir);
		if (widget == WID_CH_STATUS) this->DrawStatus(ir);
	}

	void Start()
	{
		if (this->IsWidgetDisabled(WID_CH_START)) return;
		Command<Commands::StartChallenge>::Post(STR_ERROR_CAN_T_START_CHALLENGE, static_cast<ChallengeKind>(this->selected));
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_CH_LIST: {
				const int row = (pt.y - this->GetWidget<NWidgetBase>(WID_CH_LIST)->pos_y - WidgetDimensions::scaled.framerect.top) / RowHeight();
				if (row < 0 || row >= static_cast<int>(CHALLENGES)) return;
				this->selected = row;
				this->SetWidgetDirty(WID_CH_LIST);
				if (click_count > 1) this->Start();
				break;
			}

			case WID_CH_STATUS:
				if (const Challenge *ch = GetOwn(); ch != nullptr) {
					if (const Town *t = Town::GetIfValid(ch->town); t != nullptr) ScrollMainWindowToTile(t->xy);
				}
				break;

			case WID_CH_START: this->Start(); break;

			case WID_CH_GIVE_UP:
				ShowQuery(GetEncodedString(STR_CHALLENGES_GIVE_UP), GetEncodedString(STR_CHALLENGES_GIVE_UP_QUERY), this, [](Window *, bool confirmed) {
					if (confirmed && ChallengesWindow::GetOwn() != nullptr) Command<Commands::StartChallenge>::Post(ChallengeKind::End);
				});
				break;

			default: break;
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdateButtons();
		this->SetDirty();
	}

	/** The time goes on, and the player may change to another company. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(1), [this](auto) {
		this->UpdateButtons();
		this->SetDirty();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_challenges_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_CHALLENGES_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_CH_LIST), SetFill(1, 0), SetToolTip(STR_CHALLENGES_LIST_TOOLTIP), EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_CH_STATUS), SetFill(1, 0), SetToolTip(STR_CHALLENGES_STATUS_TOOLTIP), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Orange, WID_CH_START), SetFill(1, 0), SetStringTip(STR_CHALLENGES_START, STR_CHALLENGES_START_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_CH_GIVE_UP), SetFill(1, 0), SetStringTip(STR_CHALLENGES_GIVE_UP, STR_CHALLENGES_GIVE_UP_TOOLTIP),
	EndContainer(),
};

static WindowDesc _challenges_desc(
	WindowPosition::Automatic, "challenges", 0, 0,
	WindowClass::Challenges, WindowClass::None,
	{},
	_nested_challenges_widgets
);

/** Show the window of the challenges. */
void ShowChallengesWindow()
{
	AllocateWindowDescFront<ChallengesWindow>(_challenges_desc, 0);
}
