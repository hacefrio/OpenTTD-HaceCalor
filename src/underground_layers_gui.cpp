/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_layers_gui.cpp Window to pick the shown map layer and build ramps between layers. */

#include "stdafx.h"
#include "window_gui.h"
#include "window_func.h"
#include "viewport_func.h"
#include "tilehighlight_func.h"
#include "command_func.h"
#include "tunnelbridge_cmd.h"
#include "rail_gui.h"
#include "rail.h"
#include "toolbar_gui.h"
#include "strings_func.h"
#include "company_func.h"
#include "map_func.h"
#include "zoom_func.h"
#include "tile_map.h"

#include "widgets/underground_layers_widget.h"

#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

void CcBuildRailTunnel(Commands, const CommandCost &result, TileIndex tile);

/** Window to choose the shown height level and build entrances and ramps. */
struct UndergroundLayersWindow : Window {
	TileIndex ramp_preview_tile = INVALID_TILE; ///< Tile of the last ramp preview.

	UndergroundLayersWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
		this->OnInvalidateData();
	}

	Point OnInitialPosition([[maybe_unused]] int16_t sm_width, [[maybe_unused]] int16_t sm_height, [[maybe_unused]] int window_number) override
	{
		/* Left edge, just below the main toolbar, where the build toolbars do not go. */
		return {0, GetMainViewTop() + 40};
	}

	static StringID HelpString(uint layer)
	{
		if (layer == MAP_LAYER_SURFACE) return STR_UL_HELP_SURFACE;
		if (layer >= Map::DeepestLayer()) return STR_UL_HELP_DEEPEST;
		return STR_UL_HELP_UNDERGROUND;
	}

	static std::string HelpText(uint layer)
	{
		const int level = layer == MAP_LAYER_SURFACE ? 0 : GetLayerLevel(layer);
		return GetString(HelpString(layer), level, level - 1);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_UL_LEVEL:
				if (_view_layer == MAP_LAYER_SURFACE) return GetString(STR_UL_LEVEL_SURFACE);
				return GetString(STR_UL_LEVEL, GetLayerLevel(_view_layer), GetTileZ(GetMainViewCentreTile()));
			case WID_UL_RAMP:
				if (_view_layer == MAP_LAYER_SURFACE) return GetString(STR_UL_RAMP_SURFACE);
				return GetString(STR_UL_RAMP, GetLayerLevel(_view_layer) - 1);
			default:
				return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		const int width = ScaleGUITrad(250);
		switch (widget) {
			case WID_UL_HELP: {
				size.width = std::max<uint>(size.width, width);
				int height = 0;
				for (uint layer : {MAP_LAYER_SURFACE, MAP_LAYER_UNDERGROUND, Map::DeepestLayer()}) {
					height = std::max(height, GetStringHeight(HelpText(layer), width - WidgetDimensions::scaled.framerect.Horizontal()));
				}
				size.height = std::max<uint>(size.height, height + WidgetDimensions::scaled.framerect.Vertical());
				break;
			}
			case WID_UL_LEVEL:
				size.width = std::max<uint>(size.width, width);
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) * 2 + WidgetDimensions::scaled.framerect.Vertical());
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_UL_HELP:
				DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), HelpText(_view_layer), TextColour::Black);
				break;
			case WID_UL_LEVEL:
				DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), this->GetWidgetString(WID_UL_LEVEL, STR_NULL), TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle});
				break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_UL_UP: ViewLevelUp(1); break;
			case WID_UL_DOWN: ViewLevelDown(1); break;
			case WID_UL_UP5: ViewLevelUp(5); break;
			case WID_UL_DOWN5: ViewLevelDown(5); break;
			case WID_UL_SURFACE: SetViewLayer(MAP_LAYER_SURFACE); break;

			case WID_UL_RAMP:
				HandlePlacePushButton(this, WID_UL_RAMP, SPR_CURSOR_TUNNEL_RAIL, HT_SPECIAL);
				break;

			case WID_UL_RAIL:
				ShowBuildRailToolbar(_last_built_railtype);
				break;
		}
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		Command<Commands::BuildLayerTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, CcBuildRailTunnel, tile, _last_built_railtype, DiagDirection::Invalid);
	}

	void OnPlacePresize([[maybe_unused]] Point pt, TileIndex tile) override
	{
		PreviewLayerRamp(this, tile, _last_built_railtype, this->ramp_preview_tile);
	}

	void OnPlaceObjectAbort() override
	{
		this->RaiseButtons();
		this->ramp_preview_tile = INVALID_TILE;
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->SetWidgetLoweredState(WID_UL_SURFACE, _view_layer == MAP_LAYER_SURFACE);
		this->SetWidgetsDisabledState(_view_layer == MAP_LAYER_SURFACE, WID_UL_UP, WID_UL_UP5);
		this->SetWidgetsDisabledState(_view_layer >= Map::DeepestLayer(), WID_UL_DOWN, WID_UL_DOWN5, WID_UL_RAMP);
		if (_view_layer >= Map::DeepestLayer() && this->IsWidgetLowered(WID_UL_RAMP)) ResetObjectToPlace();
		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_layers_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_UL_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_LEVEL), SetFill(1, 0),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_UP), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_UP, STR_UL_UP_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_DOWN), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_DOWN, STR_UL_DOWN_TOOLTIP),
		EndContainer(),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_UP5), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_UP5, STR_UL_UP_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_DOWN5), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_DOWN5, STR_UL_DOWN_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Brown, WID_UL_SURFACE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_SURFACE, STR_UL_SURFACE_TOOLTIP),
		EndContainer(),
		NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_RAMP), SetFill(1, 0), SetMinimalSize(0, 16), SetToolTip(STR_UL_RAMP_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_RAIL), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_RAIL, STR_UL_RAIL_TOOLTIP),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_HELP), SetFill(1, 0),
	EndContainer(),
};

static WindowDesc _underground_layers_desc(
	WindowPosition::Manual, "underground_layers", 0, 0,
	WindowClass::UndergroundLayers, WindowClass::None,
	{},
	_nested_underground_layers_widgets
);

/** Show the window to choose the shown height level and build entrances and ramps. */
void ShowUndergroundLayersWindow()
{
	AllocateWindowDescFront<UndergroundLayersWindow>(_underground_layers_desc, 0);
}
