/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file underground_tutorial_gui.cpp The tutorial that teaches to build underground.
 *
 * It runs in the real game: each step says what to do, can show the button for it, and notices when it is done.
 */

#include "stdafx.h"
#include "underground_tutorial.h"
#include "window_gui.h"
#include "window_func.h"
#include "strings_func.h"
#include "gui.h"
#include "map_func.h"
#include "viewport_func.h"
#include "zoom_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "widgets/underground_layers_widget.h"
#include "widgets/underground_tutorial_widget.h"
#include "table/strings.h"

#include "safeguards.h"

static TutorialStep _tutorial_step = TutorialStep::Welcome; ///< Where the player is; kept when the window is closed.
static EnumBitSet<TutorialStep, uint16_t> _tutorial_done; ///< Steps done.
static uint _tutorial_ramps = 0; ///< Ramps built while the tutorial knows about.

/** Is this a step to read and not to do? */
static bool IsReadingStep(TutorialStep step)
{
	return step == TutorialStep::Welcome || step == TutorialStep::Ventilation || step == TutorialStep::Tools || step == TutorialStep::Finish;
}

/** Start the tutorial again, for a new or loaded game. */
void ResetTutorial()
{
	_tutorial_step = TutorialStep::Welcome;
	_tutorial_done = {};
	_tutorial_ramps = 0;
}

/**
 * The player built something: it may be what the tutorial asks for.
 * @param cmd The command that built it.
 * @param tile Where.
 */
void NoteTutorialBuild(Commands cmd, TileIndex tile)
{
	if (tile >= Map::TotalSize()) return;
	const bool underground = GetTileLayer(tile) != MAP_LAYER_SURFACE;
	switch (cmd) {
		case Commands::BuildRail:
		case Commands::BuildRailLong:
			_tutorial_done.Set(underground ? TutorialStep::UndergroundRail : TutorialStep::SurfaceRail);
			break;
		case Commands::BuildRailStation:
			if (underground) _tutorial_done.Set(TutorialStep::Station);
			break;
		case Commands::BuildLayerTunnel:
		case Commands::BuildLayerRoadTunnel:
			if (!underground) _tutorial_done.Set(TutorialStep::Entrance);
			if (++_tutorial_ramps >= 2) _tutorial_done.Set(TutorialStep::Exit);
			break;
		default: return;
	}
	InvalidateWindowClassesData(WindowClass::UndergroundTutorial);
}

/**
 * Did the player do a step?
 * @param step The step.
 * @return True when it is done; steps to read are always done.
 */
bool IsTutorialStepDone(TutorialStep step)
{
	return IsReadingStep(step) || _tutorial_done.Test(step);
}

/** One step of the tutorial at a time. */
struct UndergroundTutorialWindow : Window {
	WidgetID highlighted = INVALID_WIDGET; ///< Button of the levels window that stands out.

	UndergroundTutorialWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		this->OnInvalidateData();
	}

	void Close([[maybe_unused]] int data = 0) override
	{
		this->Highlight(INVALID_WIDGET);
		this->Window::Close();
	}

	/** Make a button of the levels window stand out, or none. */
	void Highlight(WidgetID widget)
	{
		Window *w = FindWindowById(WindowClass::UndergroundLayers, 0);
		if (w != nullptr) {
			if (this->highlighted != INVALID_WIDGET) w->SetWidgetHighlight(this->highlighted, TextColour::Invalid);
			if (widget != INVALID_WIDGET) w->SetWidgetHighlight(widget, TextColour::White);
		}
		this->highlighted = widget;
	}

	/** The button of the levels window a step is about. */
	static WidgetID StepButton(TutorialStep step)
	{
		switch (step) {
			case TutorialStep::GoDown: return WID_UL_DOWN;
			case TutorialStep::GoUp: return WID_UL_SURFACE;
			case TutorialStep::SurfaceRail: return WID_UL_RAIL;
			case TutorialStep::Entrance: return WID_UL_RAMP;
			case TutorialStep::UndergroundRail: return WID_UL_RAIL;
			case TutorialStep::Station: return WID_UL_RAIL;
			case TutorialStep::Exit: return WID_UL_RAMP_UP;
			case TutorialStep::SideCut: return WID_UL_SECTION;
			case TutorialStep::Ventilation: return WID_UL_VENT;
			case TutorialStep::Tools: return WID_UL_PLAN_MODE;
			default: return INVALID_WIDGET;
		}
	}

	static std::string StepText(TutorialStep step)
	{
		return GetString(STR_TUTORIAL_STEP_WELCOME + to_underlying(step));
	}

	void GoToStep(int step)
	{
		this->Highlight(INVALID_WIDGET);
		_tutorial_step = static_cast<TutorialStep>(Clamp(step, 0, to_underlying(TutorialStep::End) - 1));
		this->OnInvalidateData();
	}

	/** Look whether the steps about the view are done. */
	void CheckView()
	{
		const auto before = _tutorial_done;
		if (_tutorial_step == TutorialStep::GoDown && _view_layer != MAP_LAYER_SURFACE) _tutorial_done.Set(TutorialStep::GoDown);
		if (_tutorial_step == TutorialStep::GoUp && _view_layer == MAP_LAYER_SURFACE) _tutorial_done.Set(TutorialStep::GoUp);
		if (FindWindowByClass(WindowClass::UndergroundSection) != nullptr) _tutorial_done.Set(TutorialStep::SideCut);
		if (before != _tutorial_done) this->OnInvalidateData();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_UT_CAPTION) return GetString(STR_TUTORIAL_CAPTION, to_underlying(_tutorial_step) + 1, to_underlying(TutorialStep::End));
		if (widget == WID_UT_NEXT) return GetString(_tutorial_step == TutorialStep::Finish ? STR_TUTORIAL_CLOSE : (IsTutorialStepDone(_tutorial_step) ? STR_TUTORIAL_NEXT : STR_TUTORIAL_SKIP));
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_UT_TEXT: {
				const int width = ScaleGUITrad(340);
				int height = 0;
				for (int i = 0; i < to_underlying(TutorialStep::End); i++) {
					height = std::max(height, GetStringHeight(StepText(static_cast<TutorialStep>(i)), width - ScaleGUITrad(12)));
				}
				size.width = std::max<uint>(size.width, width);
				size.height = std::max<uint>(size.height, height + ScaleGUITrad(12));
				break;
			}
			case WID_UT_STATUS:
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(6));
				break;
			case WID_UT_NEXT:
				for (StringID str : {STR_TUTORIAL_CLOSE, STR_TUTORIAL_NEXT, STR_TUTORIAL_SKIP}) size.width = std::max<uint>(size.width, GetStringBoundingBox(str).width + padding.width);
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_UT_TEXT:
				DrawStringMultiLine(r.Shrink(ScaleGUITrad(6)), StepText(_tutorial_step), TextColour::Black);
				break;
			case WID_UT_STATUS:
				if (IsReadingStep(_tutorial_step)) break;
				DrawString(r.Shrink(ScaleGUITrad(6), ScaleGUITrad(3)), IsTutorialStepDone(_tutorial_step) ? STR_TUTORIAL_DONE : STR_TUTORIAL_PENDING, TextColour::Black, AlignmentH::Centre);
				break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_UT_PREVIOUS:
				this->GoToStep(to_underlying(_tutorial_step) - 1);
				break;
			case WID_UT_SHOW:
				ShowUndergroundLayersButton(StepButton(_tutorial_step));
				this->Highlight(StepButton(_tutorial_step));
				break;
			case WID_UT_NEXT:
				if (_tutorial_step == TutorialStep::Finish) {
					ResetTutorial();
					this->Close();
					return;
				}
				this->GoToStep(to_underlying(_tutorial_step) + 1);
				break;
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->highlighted != INVALID_WIDGET && !IsReadingStep(_tutorial_step) && IsTutorialStepDone(_tutorial_step)) this->Highlight(INVALID_WIDGET);
		this->SetWidgetDisabledState(WID_UT_PREVIOUS, _tutorial_step == TutorialStep::Welcome);
		this->SetWidgetDisabledState(WID_UT_SHOW, StepButton(_tutorial_step) == INVALID_WIDGET);
		this->SetDirty();
	}

	/** The view and other windows do not tell when they change. */
	const IntervalTimer<TimerWindow> check_interval = {std::chrono::milliseconds(300), [this](auto) {
		this->CheckView();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_tutorial_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_UT_CAPTION), SetStringTip(STR_TUTORIAL_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UT_TEXT), SetFill(1, 0),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UT_STATUS), SetFill(1, 0),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UT_PREVIOUS), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_TUTORIAL_PREVIOUS, STR_TUTORIAL_PREVIOUS_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UT_SHOW), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_TUTORIAL_SHOW, STR_TUTORIAL_SHOW_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UT_NEXT), SetFill(1, 0), SetMinimalSize(0, 14), SetToolTip(STR_TUTORIAL_NEXT_TOOLTIP),
	EndContainer(),
};

static WindowDesc _underground_tutorial_desc(
	WindowPosition::Center, "underground_tutorial", 0, 0,
	WindowClass::UndergroundTutorial, WindowClass::None,
	{},
	_nested_underground_tutorial_widgets
);

/** Show the tutorial, where the player left it. */
void ShowUndergroundTutorialWindow()
{
	ShowUndergroundLayersWindow();
	AllocateWindowDescFront<UndergroundTutorialWindow>(_underground_tutorial_desc, 0);
}
