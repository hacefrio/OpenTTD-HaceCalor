/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll_gui.cpp Window of a toll booth: fee, income and the towns it connects. */

#include "stdafx.h"
#include "road_toll.h"
#include "command_func.h"
#include "company_func.h"
#include "gfx_func.h"
#include "gui.h"
#include "zoom_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "map_func.h"
#include "road_cmd.h"
#include "sound_func.h"
#include "strings_func.h"
#include "tile_map.h"
#include "town.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"

#include "widgets/road_toll_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** Window of one toll booth. */
struct TollBoothWindow : Window {
	TollTraffic traffic{}; ///< What the booth sees of the roads around it.

	TollBoothWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->UpdateTraffic();
		this->InitNested(window_number);
		this->owner = this->Booth() != nullptr ? this->Booth()->owner : INVALID_OWNER;
		this->UpdateButtons();
	}

	TileIndex Tile() const { return TileIndex(static_cast<uint32_t>(this->window_number)); }
	const TollBooth *Booth() const { return GetTollBooth(this->Tile()); }

	void UpdateTraffic()
	{
		const TollBooth *tb = GetTollBooth(TileIndex(static_cast<uint32_t>(this->window_number)));
		if (tb != nullptr) this->traffic = GetTollTraffic(tb->tile, tb->fee_level);
	}

	void UpdateButtons()
	{
		const TollBooth *tb = this->Booth();
		const bool mine = tb != nullptr && tb->owner == _local_company;
		this->SetWidgetsDisabledState(!mine, WID_TB_FEE_BEST, WID_TB_REMOVE);
		for (uint8_t k = 0; k < to_underlying(TollFeeKind::End); k++) {
			const WidgetID base = WID_TB_FEE_LABEL + 4 * k;
			const uint8_t level = mine ? tb->GetLevel(static_cast<TollFeeKind>(k)) : 0;
			this->SetWidgetDisabledState(base + 1, !mine || level == 0);
			this->SetWidgetDisabledState(base + 2, !mine);
			this->SetWidgetDisabledState(base + 3, !mine || level >= TOLL_MAX_LEVEL);
		}
	}

	/** One side of the booth, in words. */
	std::string SideText(TownID biggest, uint32_t population) const
	{
		if (biggest == TownID::Invalid()) return GetString(STR_TOLL_SIDE_NONE);
		return GetString(STR_TOLL_SIDE_TOWNS, biggest, population);
	}

	std::vector<std::string> Lines() const
	{
		std::vector<std::string> lines;
		const TollBooth *tb = this->Booth();
		if (tb == nullptr) return lines;

		const Money fee = GetTollFee(tb->fee_level);
		lines.push_back(GetString(STR_TOLL_VEHICLES, tb->vehicles_this_year, tb->vehicle_income_this_year, tb->vehicles_last_year, tb->vehicle_income_last_year));
		lines.push_back(GetString(STR_TOLL_CARS, tb->cars_this_year, tb->car_income_this_year, tb->cars_last_year, tb->car_income_last_year));
		lines.push_back(GetString(STR_TOLL_SIDE, 1, this->SideText(this->traffic.biggest_a, this->traffic.population_a)));
		lines.push_back(GetString(STR_TOLL_SIDE, 2, this->SideText(this->traffic.biggest_b, this->traffic.population_b)));
		lines.push_back(GetString(STR_TOLL_ESTIMATE, this->traffic.cars, fee * this->traffic.cars, this->traffic.cars_free));
		if (this->traffic.other_booths > 0) lines.push_back(GetString(STR_TOLL_SHARED, this->traffic.other_booths));
		if (const Town *t = GetTollTown(tb->tile); t == nullptr) {
			lines.push_back(GetString(STR_TOLL_OPINION_NONE));
		} else if (const int change = GetTollTownRatingChange(*tb); change < 0) {
			lines.push_back(GetString(STR_TOLL_OPINION_BAD, t->index, -change));
		} else {
			lines.push_back(GetString(STR_TOLL_OPINION_GOOD, t->index));
		}
		lines.push_back(GetString(tb->owner == _local_company ? STR_TOLL_HINT : STR_TOLL_NOT_OWNER));
		return lines;
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TB_FEE_LABEL || widget == WID_TB_BUS_LABEL || widget == WID_TB_TRUCK_LABEL) {
			const TollBooth *tb = this->Booth();
			const uint8_t k = static_cast<uint8_t>((widget - WID_TB_FEE_LABEL) / 4);
			const uint8_t level = tb != nullptr ? tb->GetLevel(static_cast<TollFeeKind>(k)) : 0;
			const StringID name = k == 0 ? STR_TOLL_KIND_CARS : k == 1 ? STR_TOLL_KIND_BUSES : STR_TOLL_KIND_TRUCKS;
			if (level == 0) return GetString(STR_TOLL_KIND_FREE, name);
			return GetString(STR_TOLL_KIND_FEE, name, GetTollFee(level), level * 100 / TOLL_NORMAL_LEVEL[k]);
		}
		if (widget == WID_TB_CAPTION) {
			const TollBooth *tb = this->Booth();
			return GetString(STR_TOLL_CAPTION, tb != nullptr ? tb->owner : CompanyID::Invalid());
		}
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_TB_INFO) return;
		size.width = std::max<uint>(size.width, ScaleGUITrad(420));
		size.height = std::max<uint>(size.height, 11 * GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical());
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_TB_INFO) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		for (const std::string &line : this->Lines()) {
			ir.top = DrawStringMultiLine(ir, line, TextColour::Black) + ScaleGUITrad(2);
			if (ir.top >= ir.bottom) break;
		}
	}

	void SetFee(TollFeeKind kind, int level)
	{
		const TollBooth *tb = this->Booth();
		if (tb == nullptr) return;
		level = std::clamp(level, 0, static_cast<int>(TOLL_MAX_LEVEL));
		if (level == tb->GetLevel(kind)) return;
		Command<Commands::SetTollFee>::Post(STR_ERROR_CAN_T_CHANGE_TOLL, this->Tile(), kind, static_cast<uint8_t>(level));
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		const TollBooth *tb = this->Booth();
		if (tb == nullptr) return;
		const int step = IsCtrlPressed() ? 5 : 1;
		if (widget >= WID_TB_FEE_LABEL && widget <= WID_TB_TRUCK_UP) {
			const uint8_t k = static_cast<uint8_t>((widget - WID_TB_FEE_LABEL) / 4);
			const TollFeeKind kind = static_cast<TollFeeKind>(k);
			switch ((widget - WID_TB_FEE_LABEL) % 4) {
				case 1: this->SetFee(kind, tb->GetLevel(kind) - step); break;
				case 2: this->SetFee(kind, TOLL_NORMAL_LEVEL[k]); break;
				case 3: this->SetFee(kind, tb->GetLevel(kind) + step); break;
				default: break;
			}
			return;
		}
		switch (widget) {
			case WID_TB_FEE_BEST: this->SetFee(TollFeeKind::Cars, TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL / 2); break;

			case WID_TB_GRAPH:
				ShowTollGraph(this->Tile());
				break;

			case WID_TB_GOTO: {
				const TileIndex tile = this->Tile();
				if (GetTileLayer(tile) != _view_layer) SetViewLayer(GetTileLayer(tile));
				if (IsCtrlPressed()) {
					ShowExtraViewportWindow(tile);
				} else {
					ScrollMainWindowToTile(tile);
				}
				break;
			}

			case WID_TB_REMOVE:
				Command<Commands::RemoveTollBooth>::Post(STR_ERROR_CAN_T_REMOVE_TOLL, this->Tile());
				break;
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		if (this->Booth() == nullptr) {
			this->Close();
			return;
		}
		this->UpdateTraffic();
		this->UpdateButtons();
		this->SetDirty();
	}

	void OnPaint() override
	{
		this->UpdateButtons();
		this->DrawWidgets();
	}

	/** Refresh the traffic now and then, towns grow. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		this->UpdateTraffic();
		this->SetDirty();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_toll_booth_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Grey),
		NWidget(WWT_CAPTION, Colours::Grey, WID_TB_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Grey),
		NWidget(WWT_STICKYBOX, Colours::Grey),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey, WID_TB_INFO), SetFill(1, 1), EndContainer(),
	NWidget(WWT_PANEL, Colours::Grey),
	NWidget(NWID_VERTICAL), SetPIP(0, 1, 0), SetPadding(2),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXT, Colours::Invalid, WID_TB_FEE_LABEL), SetFill(1, 0), SetResize(1, 0), SetMinimalSize(200, 12),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_FEE_DOWN), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_DOWN, STR_TOLL_FEE_DOWN_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_FEE_NORMAL), SetMinimalSize(60, 12), SetStringTip(STR_TOLL_FEE_NORMAL, STR_TOLL_FEE_NORMAL_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_FEE_UP), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_UP, STR_TOLL_FEE_UP_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXT, Colours::Invalid, WID_TB_BUS_LABEL), SetFill(1, 0), SetResize(1, 0), SetMinimalSize(200, 12),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_BUS_DOWN), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_DOWN, STR_TOLL_FEE_DOWN_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_BUS_NORMAL), SetMinimalSize(60, 12), SetStringTip(STR_TOLL_FEE_NORMAL, STR_TOLL_FEE_NORMAL_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_BUS_UP), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_UP, STR_TOLL_FEE_UP_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_TEXT, Colours::Invalid, WID_TB_TRUCK_LABEL), SetFill(1, 0), SetResize(1, 0), SetMinimalSize(200, 12),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_TRUCK_DOWN), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_DOWN, STR_TOLL_FEE_DOWN_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_TRUCK_NORMAL), SetMinimalSize(60, 12), SetStringTip(STR_TOLL_FEE_NORMAL, STR_TOLL_FEE_NORMAL_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_TRUCK_UP), SetMinimalSize(20, 12), SetStringTip(STR_TOLL_FEE_UP, STR_TOLL_FEE_UP_TOOLTIP),
	EndContainer(),
	EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_FEE_BEST), SetFill(1, 0), SetStringTip(STR_TOLL_FEE_BEST, STR_TOLL_FEE_BEST_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_GRAPH), SetFill(1, 0), SetStringTip(STR_TOLL_GRAPH, STR_TOLL_GRAPH_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_GOTO), SetFill(1, 0), SetStringTip(STR_TOLL_GOTO, STR_TOLL_GOTO_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_TB_REMOVE), SetFill(1, 0), SetStringTip(STR_TOLL_REMOVE, STR_TOLL_REMOVE_TOOLTIP),
	EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Grey),
	EndContainer(),
};

static WindowDesc _toll_booth_desc(
	WindowPosition::Automatic, "toll_booth", 0, 0,
	WindowClass::TollBooth, WindowClass::None,
	{},
	_nested_toll_booth_widgets
);

/**
 * Open the window of a toll booth.
 * @param tile Tile of the booth.
 */
void ShowTollBoothWindow(TileIndex tile)
{
	if (GetTollBooth(tile) == nullptr) return;
	AllocateWindowDescFront<TollBoothWindow>(_toll_booth_desc, tile.base());
}

/**
 * Callback after building a toll booth: open its window.
 * @param result Result of the command.
 * @param tile Tile of the booth.
 */
void CcBuildTollBooth(Commands, const CommandCost &result, TileIndex tile)
{
	if (result.Failed()) return;
	if (_settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, tile);
	ShowTollBoothWindow(tile);
}
