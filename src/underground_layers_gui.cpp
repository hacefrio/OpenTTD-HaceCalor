/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_layers_gui.cpp Window to pick the shown map layer and build ramps between layers. */

#include "stdafx.h"
#include "auto_route.h"
#include "build_ghost.h"
#include "window_gui.h"
#include "window_func.h"
#include "viewport_func.h"
#include "tilehighlight_func.h"
#include "command_func.h"
#include "tunnelbridge_cmd.h"
#include "landscape_cmd.h"
#include "error.h"
#include "rail_gui.h"
#include "rail.h"
#include "toolbar_gui.h"
#include "strings_func.h"
#include "company_func.h"
#include "map_func.h"
#include "zoom_func.h"
#include "tile_map.h"
#include "rock_map.h"
#include "rail_map.h"
#include "road_map.h"
#include "road_func.h"
#include "gfx_func.h"
#include "tilehighlight_type.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "station_base.h"
#include "tunnel_map.h"
#include "depot_map.h"
#include "gui.h"

#include "widgets/underground_layers_widget.h"

#include "table/sprites.h"
#include "table/strings.h"

#include "underground_economy.h"
#include "network/network.h"

#include "elevated.h"
#include "underground_draw.h"
#include "settings_cmd.h"
#include "ramp_tool.h"
#include "core/geometry_func.hpp"
#include "section_copy.h"
#include "build_plan.h"
#include "company_base.h"
#include "undo.h"
#include "construction_hooks.h"
#include "underground_tutorial.h"
#include "gameplay_cmd.h"
#include "textbuf_gui.h"
#include "dropdown_func.h"
#include "dropdown_type.h"
#include "error.h"

#include <chrono>

#include "safeguards.h"

void CcBuildRailTunnel(Commands, const CommandCost &result, TileIndex tile);

/**
 * Small window just above the status bar that says the view is underground.
 * A window and not a drawing on the view, so scrolling the view does not smear it.
 */
struct UndergroundIndicatorWindow : Window {
	UndergroundIndicatorWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
	}

	static std::string Text()
	{
		return GetString(STR_UNDERGROUND_VIEW_INDICATOR, _view_layer == MAP_LAYER_SURFACE ? 0 : GetLayerLevel(_view_layer));
	}

	Point OnInitialPosition(int16_t sm_width, int16_t sm_height, [[maybe_unused]] int window_number) override
	{
		return {(_screen.width - sm_width) / 2, GetMainViewBottom() - sm_height - ScaleGUITrad(4)};
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_UL_INDICATOR) return;
		/* Room for the deepest level number, so the window does not have to grow. */
		const Dimension d = GetStringBoundingBox(GetString(STR_UNDERGROUND_VIEW_INDICATOR, -888));
		size.width = std::max(size.width, d.width + ScaleGUITrad(8));
		size.height = std::max(size.height, d.height + ScaleGUITrad(8));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_UL_INDICATOR) return;
		GfxFillRect(r, PC_BLACK);
		DrawStringMultiLine(r, Text(), TextColour::FromString, {AlignmentH::Centre, AlignmentV::Middle});
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_indicator_widgets = {
	NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_INDICATOR),
};

static WindowDesc _underground_indicator_desc(
	WindowPosition::Manual, {}, 0, 0,
	WindowClass::UndergroundLayers, WindowClass::None,
	{WindowDefaultFlag::NoFocus, WindowDefaultFlag::NoClose},
	_nested_underground_indicator_widgets
);

/** Show the underground indicator while the view is underground, and hide it on the surface. */
static void UpdateUndergroundIndicator()
{
	const bool underground = _game_mode == GameMode::Normal && _view_layer != MAP_LAYER_SURFACE;
	Window *w = FindWindowById(WindowClass::UndergroundLayers, 1);
	if (underground && w == nullptr) {
		new UndergroundIndicatorWindow(_underground_indicator_desc, 1);
	} else if (!underground && w != nullptr) {
		w->Close();
	}
}

/**
 * Find what a ramp at \a tile would carry: the single rail, road or tram that leads to it.
 * Rail is preferred; with nothing leading to it, it is rail, so the error asks for a rail.
 * @param tile Where the ramp starts.
 * @return What the ramp carries.
 */
static RampWay DetectRampWay(TileIndex tile)
{
	RampWay way;
	if (IsValidDiagDirection(FindLayerTunnelDirection(tile, TransportType::Rail))) return way;
	for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
		DiagDirection dir = FindLayerTunnelDirection(tile, TransportType::Road, rtt);
		if (!IsValidDiagDirection(dir)) continue;
		way.transport = TransportType::Road;
		way.rtt = rtt;
		way.roadtype = GetRoadType(TileAddByDiagDir(tile, ReverseDiagDir(dir)), rtt);
		if (way.roadtype == INVALID_ROADTYPE) way.roadtype = rtt == RoadTramType::Road ? _last_built_roadtype : _last_built_tramtype;
		return way;
	}
	/* In the plan mode the ramp can continue road that is only planned. */
	if (_build_plan_mode && !IsValidDiagDirection(FindPlannedRampDirection(_local_company, tile, false))) {
		RoadType planned = INVALID_ROADTYPE;
		if (IsValidDiagDirection(FindPlannedRampDirection(_local_company, tile, true, &planned)) && planned != INVALID_ROADTYPE) {
			way.transport = TransportType::Road;
			way.roadtype = planned;
			way.rtt = GetRoadTramType(planned);
		}
	}
	return way;
}

/** Find the upper end of a ramp up; in the plan mode planned rail and road can lead to it too. */
static CommandCost FindRampUp(TileIndex tile, TileIndex &start, DiagDirection &direction, const RampWay &way)
{
	const DiagDirection planned = _build_plan_mode ? FindPlannedRampDirection(_local_company, tile, way.transport == TransportType::Road) : DiagDirection::Invalid;
	return FindLayerRampUp(tile, start, direction, way.transport, way.rtt, planned);
}

/** Test building a ramp from its upper end. */
static CommandCost TestRamp(const RampWay &way, TileIndex start, DiagDirection direction)
{
	if (way.transport == TransportType::Road) return Command<Commands::BuildLayerRoadTunnel>::Do(DoCommandFlag::Auto, start, way.roadtype, direction);
	return Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Auto, start, _last_built_railtype, direction);
}

/** Build a ramp from its upper end. */
static void PostRamp(const RampWay &way, TileIndex start, DiagDirection direction)
{
	if (way.transport == TransportType::Road) {
		Command<Commands::BuildLayerRoadTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, CcBuildRailTunnel, start, way.roadtype, direction);
	} else {
		Command<Commands::BuildLayerTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, CcBuildRailTunnel, start, _last_built_railtype, direction);
	}
}

/**
 * Build a ramp that starts at a clicked tile.
 * @param way What it carries.
 * @param tile The tile right after the end of the rail or road.
 * @param up Whether it goes up instead of down.
 */
void PlaceRamp(const RampWay &way, TileIndex tile, bool up)
{
	if (!up) {
		PostRamp(way, tile, DiagDirection::Invalid);
		return;
	}
	/* A ramp up is built from its upper end, one level up. */
	TileIndex start;
	DiagDirection direction;
	CommandCost found = FindRampUp(tile, start, direction, way);
	if (found.Failed()) {
		ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE), TileX(tile) * TILE_SIZE, TileY(tile) * TILE_SIZE, found);
		return;
	}
	PostRamp(way, start, direction);
}

/**
 * Mark where a ramp from the tile under the cursor comes out, and show its cost or why it cannot be built.
 * @param w The window that shows the tooltip.
 * @param way What it carries.
 * @param tile The tile under the cursor.
 * @param up Whether it goes up instead of down.
 * @param[in,out] last_tile The tile of the tooltip shown last, so it is not shown again for the same tile.
 */
void PreviewRamp(Window *w, const RampWay &way, TileIndex tile, bool up, TileIndex &last_tile)
{
	if (!up) {
		ShowLayerRampPreview(w, tile, TestRamp(way, tile, DiagDirection::Invalid), last_tile);
		return;
	}
	/* Mark the clicked tile and the tile where the ramp comes out one level up. */
	TileIndex start;
	DiagDirection direction;
	CommandCost cost = FindRampUp(tile, start, direction, way);
	if (cost.Succeeded()) cost = TestRamp(way, start, direction);
	const TileIndex shown_top = start == INVALID_TILE ? tile : TileOnLayer(start, GetTileLayer(tile));
	VpSetPresizeRange(tile, cost.Succeeded() ? shown_top : tile);

	if (tile == last_tile) return;
	last_tile = tile;
	if (cost.Succeeded()) {
		const bool to_surface = GetTileLayer(start) == MAP_LAYER_SURFACE;
		GuiShowTooltips(w, to_surface ? GetEncodedString(STR_LAYER_RAMP_UP_PREVIEW_SURFACE, cost.GetCost()) : GetEncodedString(STR_LAYER_RAMP_UP_PREVIEW, GetLayerLevel(GetTileLayer(start)), cost.GetCost()), TooltipCloseCondition::ExitViewport);
	} else {
		StringID error = cost.GetErrorMessage() == INVALID_STRING_ID ? STR_ERROR_SITE_UNSUITABLE_FOR_TUNNEL : cost.GetErrorMessage();
		GuiShowTooltips(w, GetEncodedString(STR_LAYER_RAMP_PREVIEW_ERROR, error), TooltipCloseCondition::ExitViewport);
	}
}

/**
 * Get the name of the level that is shown, for the construction toolbars.
 * @return The surface, or the number of the level.
 */
std::string GetViewLevelText()
{
	if (_view_layer == MAP_LAYER_SURFACE) return GetString(STR_UL_SURFACE);
	return GetString(STR_LEVEL_TOOLS_LEVEL, GetLayerLevel(_view_layer));
}

/**
 * Get the room needed for any text of GetViewLevelText, so the toolbar keeps its size.
 * @return The size.
 */
Dimension GetViewLevelTextSize()
{
	return maxdim(GetStringBoundingBox(GetString(STR_UL_SURFACE)), GetStringBoundingBox(GetString(STR_LEVEL_TOOLS_LEVEL, -888)));
}

/** Window to choose the shown height level and build entrances and ramps. */
struct UndergroundLayersWindow : Window {
	std::vector<std::string> template_names{}; ///< Names of the saved templates, while the list is open.
	TileIndex ramp_preview_tile = INVALID_TILE; ///< Tile of the last ramp preview.
	TileIndex paste_tile = INVALID_TILE; ///< Tile of the last preview of pasting.
	std::chrono::steady_clock::time_point paste_next{}; ///< Not before this time another preview of pasting is made.
	std::map<uint, TileIndex> built_near; ///< Layers with constructions near the centre of the view.
	std::map<uint, TileIndex> built_all; ///< Layers with constructions anywhere on the map.

	/** The buttons of each tab. */
	static constexpr std::pair<WidgetID, WidgetID> TAB_BUTTONS[] = {
		{WID_UL_GHOSTS, WID_UL_TAB_VIEW}, {WID_UL_XRAY, WID_UL_TAB_VIEW}, {WID_UL_PREV_BUILT, WID_UL_TAB_VIEW}, {WID_UL_NEXT_BUILT, WID_UL_TAB_VIEW},
		{WID_UL_SECTION, WID_UL_TAB_VIEW}, {WID_UL_WORKS, WID_UL_TAB_VIEW},
		{WID_UL_RAMP, WID_UL_TAB_BUILD}, {WID_UL_RAMP_UP, WID_UL_TAB_BUILD}, {WID_UL_RAIL, WID_UL_TAB_BUILD}, {WID_UL_DIG, WID_UL_TAB_BUILD},
		{WID_UL_AUTO_TUNNEL, WID_UL_TAB_BUILD}, {WID_UL_AUTO_VIADUCT, WID_UL_TAB_BUILD}, {WID_UL_VENT, WID_UL_TAB_BUILD}, {WID_UL_RENEW, WID_UL_TAB_BUILD},
		{WID_UL_STYLE, WID_UL_TAB_BUILD}, {WID_UL_SEE_THROUGH, WID_UL_TAB_VIEW},
		{WID_UL_COPY, WID_UL_TAB_COPY}, {WID_UL_PASTE, WID_UL_TAB_COPY}, {WID_UL_ROTATE, WID_UL_TAB_COPY}, {WID_UL_MIRROR, WID_UL_TAB_COPY},
		{WID_UL_SAVE_TEMPLATE, WID_UL_TAB_COPY}, {WID_UL_TEMPLATES, WID_UL_TAB_COPY},
		{WID_UL_PLAN_MODE, WID_UL_TAB_PLAN}, {WID_UL_PLAN_BUILD, WID_UL_TAB_PLAN}, {WID_UL_PLAN_CLEAR, WID_UL_TAB_PLAN},
	};

	static inline WidgetID tab = WID_UL_TAB_BUILD; ///< The open tab; kept when the window is closed.

	/** Open a tab. A chosen tool stays chosen. */
	void SelectTab(WidgetID new_tab)
	{
		tab = new_tab;
		this->UpdateTabs();
		this->SetDirty();
	}

	void UpdateTabs()
	{
		for (WidgetID w = WID_UL_TAB_VIEW; w <= WID_UL_TAB_PLAN; w++) this->SetWidgetLoweredState(w, w == tab);
		this->GetWidget<NWidgetStacked>(WID_UL_TAB_PAGES)->SetDisplayedPlane(tab - WID_UL_TAB_VIEW);
	}

	/** Show the buttons that stay pressed as they are: tabs and options, but not the construction tools. */
	void UpdateToggles()
	{
		this->UpdateTabs();
		this->SetWidgetLoweredState(WID_UL_SURFACE, _view_layer == MAP_LAYER_SURFACE);
		this->SetWidgetLoweredState(WID_UL_GHOSTS, _underground_show_ghosts);
		this->SetWidgetLoweredState(WID_UL_XRAY, _underground_xray);
		this->SetWidgetLoweredState(WID_UL_SEE_THROUGH, _underground_see_through);
		this->SetWidgetLoweredState(WID_UL_PLAN_MODE, _build_plan_mode);
	}

	static constexpr uint NEAR_RADIUS = 48; ///< How far from the centre of the view "near" reaches, in tiles.

	/** Look again for the levels with constructions; the view may have moved. */
	void UpdateBuiltLevels()
	{
		const TileIndex centre = GetMainViewCentreTile();
		auto near = FindBuiltLayersNear(centre, NEAR_RADIUS);
		auto all = FindBuiltLayersNear(centre, std::max(Map::SizeX(), Map::SizeY()));
		if (near == this->built_near && all == this->built_all) return;
		this->built_near = std::move(near);
		this->built_all = std::move(all);
		this->UpdateBuiltButtons();
		this->SetWidgetDirty(WID_UL_BUILT);
	}

	void UpdateBuiltButtons()
	{
		/* Higher levels have lower layer numbers; the surface is layer 0. */
		const bool higher = !this->built_all.empty() && _view_layer != MAP_LAYER_SURFACE && this->built_all.begin()->first < _view_layer;
		const bool deeper = !this->built_all.empty() && this->built_all.rbegin()->first > _view_layer;
		this->SetWidgetDisabledState(WID_UL_PREV_BUILT, !higher);
		this->SetWidgetDisabledState(WID_UL_NEXT_BUILT, !deeper);
		this->SetWidgetDirty(WID_UL_PREV_BUILT);
		this->SetWidgetDirty(WID_UL_NEXT_BUILT);
	}

	/**
	 * Go to the next level with constructions, higher or deeper. Levels near the view come first,
	 * so the camera stays; otherwise the camera moves to the construction elsewhere on the map.
	 * @param deeper True to go down, false to go up.
	 */
	void GoToBuiltLevel(bool deeper)
	{
		this->UpdateBuiltLevels();
		for (const auto *levels : {&this->built_near, &this->built_all}) {
			std::optional<std::pair<uint, TileIndex>> target;
			if (deeper) {
				auto it = levels->upper_bound(_view_layer);
				if (it != levels->end()) target = *it;
			} else {
				auto it = levels->lower_bound(_view_layer);
				if (it != levels->begin()) target = *std::prev(it);
			}
			if (!target.has_value()) continue;
			SetViewLayer(target->first);
			if (levels == &this->built_all) ScrollMainWindowToTile(target->second, true);
			return;
		}
	}

	std::string BuiltLevelsText() const
	{
		if (this->built_near.empty()) {
			return GetString(this->built_all.empty() ? STR_UL_BUILT_NONE : STR_UL_BUILT_NONE_NEAR);
		}
		std::string list;
		int shown = 0;
		for (const auto &[layer, tile] : this->built_near) {
			if (shown == 8) {
				list += ", ...";
				break;
			}
			if (shown > 0) list += ", ";
			const std::string level = fmt::format("{}", GetLayerLevel(layer));
			list += (layer == _view_layer) ? "[" + level + "]" : level;
			shown++;
		}
		return GetString(STR_UL_BUILT, list);
	}

	bool gauge_dragging = false; ///< Whether the mouse button went down on the gauge and is still held.

	/** Height of the ground in the centre of the view. */
	static int CentreGround()
	{
		return GetTileZ(TileOnLayer(GetMainViewCentreTile(), MAP_LAYER_SURFACE));
	}

	/**
	 * Levels shown on the gauge, from the top down: a little air above the ground,
	 * the levels with constructions nearby, the shown level and the sea level.
	 * @return The highest and the lowest level shown.
	 */
	std::pair<int, int> GaugeRange() const
	{
		const int ground = CentreGround();
		int top = ground + 1;
		int bottom = std::min(0, ground - 4) - 1;
		auto include = [&](int level) {
			top = std::max(top, level + 1);
			bottom = std::min(bottom, level - 1);
		};
		for (const auto &[layer, tile] : this->built_near) include(GetLayerLevel(layer));
		if (_view_layer != MAP_LAYER_SURFACE) include(GetLayerLevel(_view_layer));
		return {std::min(top, Map::TopLevel()), std::max(bottom, Map::BottomLevel())};
	}

	/** Width of the column with the level numbers. */
	static int GaugeLabelWidth()
	{
		return GetStringBoundingBox("-888", FontSize::Small).width + ScaleGUITrad(4);
	}

	/** Part of the gauge with the "surface" box. */
	static Rect GaugeSurfaceBox(const Rect &r)
	{
		return r.WithHeight(GetCharacterHeight(FontSize::Small) + ScaleGUITrad(4));
	}

	/** Part of the gauge with the coloured column of levels. */
	static Rect GaugeBar(const Rect &r)
	{
		Rect bar = r;
		bar.top = GaugeSurfaceBox(r).bottom + ScaleGUITrad(3);
		bar.left += GaugeLabelWidth();
		return bar;
	}

	/** Top pixel row of a level on the gauge bar. */
	static int GaugeRowTop(const Rect &bar, std::pair<int, int> range, int level)
	{
		const int rows = range.first - range.second + 1;
		return bar.top + (range.first - level) * bar.Height() / rows;
	}

	/** Bottom pixel row of a level on the gauge bar. */
	static int GaugeRowBottom(const Rect &bar, std::pair<int, int> range, int level)
	{
		return std::max(GaugeRowTop(bar, range, level), GaugeRowTop(bar, range, level - 1) - 1);
	}

	/**
	 * Which level is at a height on the gauge?
	 * @param y Pixel row, relative to the window.
	 * @return The level, or std::nullopt for the surface box.
	 */
	std::optional<int> GaugeLevelAt(int y) const
	{
		const Rect r = this->GetWidget<NWidgetBase>(WID_UL_GAUGE)->GetCurrentRect();
		const Rect bar = GaugeBar(r);
		if (y < bar.top) return std::nullopt;
		const auto range = this->GaugeRange();
		const int rows = range.first - range.second + 1;
		const int index = Clamp((y - bar.top) * rows / std::max(1, bar.Height()), 0, rows - 1);
		return range.first - index;
	}

	/** Show the level at a height on the gauge. */
	void GaugeGoTo(int y)
	{
		const std::optional<int> level = this->GaugeLevelAt(y);
		const uint layer = level.has_value() && IsValidUndergroundLevel(*level) ? GetLevelLayer(*level) : MAP_LAYER_SURFACE;
		if (layer != _view_layer) SetViewLayer(layer);
	}

	void DrawGauge(const Rect &r) const
	{
		const int small = GetCharacterHeight(FontSize::Small);
		const Rect box = GaugeSurfaceBox(r);
		GfxFillRect(box, PC_GRASS_LAND);
		DrawString(box.left, box.right, box.top + ScaleGUITrad(2), STR_UL_GAUGE_SURFACE, TextColour::White, AlignmentH::Centre, false, FontSize::Small);
		if (_view_layer == MAP_LAYER_SURFACE) DrawRectOutline(box, PC_YELLOW, ScaleGUITrad(2));

		const Rect bar = GaugeBar(r);
		const auto range = this->GaugeRange();
		const auto [top, bottom] = range;
		const int ground = CentreGround();
		const int current = _view_layer == MAP_LAYER_SURFACE ? INT_MAX : GetLayerLevel(_view_layer);

		for (int level = top; level >= bottom; level--) {
			const PixelColour colour = level >= ground ? PC_BLACK : (level < 0 ? PC_DARK_GREY : PC_GREY);
			GfxFillRect(bar.left, GaugeRowTop(bar, range, level), bar.right, GaugeRowBottom(bar, range, level), colour);
		}

		/* Levels with constructions nearby: an orange mark on the right. */
		const int mark_left = bar.right - bar.Width() / 3;
		for (const auto &[layer, tile] : this->built_near) {
			const int level = GetLayerLevel(layer);
			if (level > top || level < bottom) continue;
			const int y0 = GaugeRowTop(bar, range, level), y1 = GaugeRowBottom(bar, range, level);
			GfxFillRect(mark_left, y0 + (y1 > y0 + 2 ? 1 : 0), bar.right, y1 - (y1 > y0 + 2 ? 1 : 0), PC_ORANGE);
		}

		/* The ground in the centre of the view, and the sea level. */
		if (ground - 1 >= bottom && ground <= top) {
			const int y = GaugeRowTop(bar, range, ground - 1);
			GfxFillRect(bar.left, y - ScaleGUITrad(1), bar.right, y + ScaleGUITrad(1), PC_GREEN);
		}
		if (-1 >= bottom && 0 <= top) {
			const int y = GaugeRowTop(bar, range, -1);
			GfxFillRect(bar.left, y - ScaleGUITrad(1), bar.right, y, PC_LIGHT_BLUE);
		}

		/* Level numbers, as many as fit, and always the shown level, the ground and the sea. */
		const int rows = top - bottom + 1;
		int step = 1;
		for (int s : {1, 2, 5, 10, 20, 50, 100}) {
			step = s;
			if (s * bar.Height() / rows >= small) break;
		}
		int last_label_bottom = INT_MIN;
		for (int level = top; level >= bottom; level--) {
			const bool special = level == current || level == ground || level == 0;
			if (level % step != 0 && !special) continue;
			const int y = (GaugeRowTop(bar, range, level) + GaugeRowBottom(bar, range, level)) / 2 - small / 2;
			if (y < last_label_bottom && !special) continue;
			const TextColour colour = level == current ? TextColour::White : (level == ground ? TextColour::Green : (level == 0 ? TextColour::LightBlue : TextColour::Black));
			DrawString(r.left, bar.left - ScaleGUITrad(2), y, fmt::format("{}", level), colour, AlignmentH::End, false, FontSize::Small);
			last_label_bottom = y + small;
		}

		/* The shown level. */
		if (current != INT_MAX && current <= top && current >= bottom) {
			DrawRectOutline({bar.left, GaugeRowTop(bar, range, current), bar.right, GaugeRowBottom(bar, range, current)}, PC_YELLOW, ScaleGUITrad(2));
		}
	}

	bool marks_shown = false; ///< Whether the red marks for rock that cannot be used are shown.
	TileIndex cursor_tile = INVALID_TILE; ///< Tile described by the cursor tooltip.
	const Window *cursor_tip = nullptr; ///< The tooltip window this window opened; only compared, never used.

	/** Redraw the view when a build tool is picked or put away, to show or hide the red marks. */
	void UpdateBuildMarks()
	{
		const bool shown = _game_mode == GameMode::Normal && _view_layer != MAP_LAYER_SURFACE && IsUndergroundBuildToolActive();
		if (shown == this->marks_shown) return;
		this->marks_shown = shown;
		MarkWholeScreenDirty();
	}

	/**
	 * Describe an underground tile for the cursor tooltip.
	 * @param tile The tile, on the shown layer.
	 * @return The text.
	 */
	static EncodedString CursorText(TileIndex tile)
	{
		const int level = GetLayerLevel(GetTileLayer(tile));
		const int ground = GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE));
		if (level >= ground) {
			/* In the air: a viaduct on pillars, if they can stand here. */
			if (Map::IsStored(tile) && !IsTileType(tile, TileType::Rock)) return GetEncodedString(STR_UL_CURSOR_AIR_BUILT, level, level - GetTileMaxZ(TileOnLayer(tile, MAP_LAYER_SURFACE)));
			const CommandCost space = CheckUndergroundSpace(tile);
			if (space.Failed()) return GetEncodedString(STR_UL_CURSOR_AIR, level, ground, space.GetErrorMessage());
			return GetEncodedString(STR_UL_CURSOR_AIR_FREE, level, level - GetTileMaxZ(TileOnLayer(tile, MAP_LAYER_SURFACE)), GetElevatedSupportCost(tile));
		}

		const bool stored = Map::IsStored(tile);
		const int rock_above = ground - level - 1;
		const StringID vent = IsVentilated(tile) ? STR_UL_CURSOR_VENT_YES : STR_UL_CURSOR_VENT_NO;
		if (stored && !IsTileType(tile, TileType::Rock)) {
			StringID built;
			switch (GetTileType(tile)) {
				case TileType::Railway: built = IsRailDepot(tile) ? STR_UL_CURSOR_DEPOT : STR_UL_CURSOR_RAIL; break;
				case TileType::Road: built = IsRoadDepot(tile) ? STR_UL_CURSOR_DEPOT : STR_UL_CURSOR_ROAD; break;
				case TileType::Station: built = STR_UL_CURSOR_STATION; break;
				case TileType::TunnelBridge: built = STR_UL_CURSOR_RAMP; break;
				default: built = STR_UL_CURSOR_BUILT; break;
			}
			return GetEncodedString(STR_UL_CURSOR, level, built, rock_above, vent);
		}

		const bool excavated = stored && IsRockExcavated(tile);
		StringID kind = excavated ? STR_UL_CURSOR_EXCAVATED : STR_UL_CURSOR_ROCK;
		if (stored && !excavated && GetRockDeposit(tile) != RockDeposit::None) kind = GetRockDeposit(tile) == RockDeposit::Coal ? STR_UL_CURSOR_DEPOSIT_COAL : STR_UL_CURSOR_DEPOSIT_ORE;
		const CommandCost space = CheckUndergroundSpace(tile);
		if (space.Failed()) return GetEncodedString(STR_UL_CURSOR_BLOCKED, level, kind, rock_above, space.GetErrorMessage(), vent);
		if (excavated) return GetEncodedString(STR_UL_CURSOR, level, kind, rock_above, vent);
		return GetEncodedString(IsUnderWater(tile) ? STR_UL_CURSOR_DIG_WATER : STR_UL_CURSOR_DIG, level, kind, rock_above, GetExcavationCost(tile), vent);
	}

	/** Show what is under the cursor while looking underground. */
	void UpdateCursorInfo()
	{
		const Window *tip = FindWindowById(WindowClass::ToolTips, 0);
		/* Leave the tooltips of others alone, such as button help or the ramp preview. */
		if (tip != nullptr && tip != this->cursor_tip) {
			this->cursor_tile = INVALID_TILE;
			return;
		}
		auto hide = [&]() {
			if (tip != nullptr) CloseWindowById(WindowClass::ToolTips, 0);
			this->cursor_tip = nullptr;
			this->cursor_tile = INVALID_TILE;
		};
		if (_game_mode != GameMode::Normal || _view_layer == MAP_LAYER_SURFACE || !_cursor.in_window || IsLeftButtonDown()) return hide();

		Window *w = FindWindowFromPt(_cursor.pos.x, _cursor.pos.y);
		if (w == nullptr || w->window_class != WindowClass::MainWindow || IsPtInWindowViewport(w, _cursor.pos.x, _cursor.pos.y) == nullptr) return hide();
		const Point pt = GetTileBelowCursor();
		if (pt.x < 0 || pt.y < 0) return hide();
		const TileIndex tile = TileVirtXY(pt.x, pt.y);
		if (!IsValidTile(tile) || GetTileLayer(tile) != _view_layer) return hide();

		if (tile == this->cursor_tile && tip != nullptr) return;
		this->cursor_tile = tile;
		GuiShowTooltips(this, CursorText(tile), TooltipCloseCondition::ExitViewport);
		this->cursor_tip = FindWindowById(WindowClass::ToolTips, 0);
	}

	/** Follow the cursor and the build tools often, so it feels immediate. */
	const IntervalTimer<TimerWindow> cursor_interval = {std::chrono::milliseconds(100), [this](auto) {
		UpdateUndergroundIndicator();
		this->UpdateBuildMarks();
		this->UpdateCursorInfo();
	}};

	/** The view can move without telling this window, so look again now and then. */
	const IntervalTimer<TimerWindow> built_interval = {std::chrono::milliseconds(700), [this](auto) {
		this->UpdateBuiltLevels();
		this->SetWidgetDirty(WID_UL_LEVEL);
		this->SetWidgetDirty(WID_UL_GAUGE);
	}};

	UndergroundLayersWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->UpdateTabs();
		this->FinishInitNested(window_number);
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
			{
				const int level = GetLayerLevel(_view_layer);
				const int ground = GetTileZ(TileOnLayer(GetMainViewCentreTile(), MAP_LAYER_SURFACE));
				return GetString(level >= ground ? STR_UL_LEVEL_ABOVE_GROUND : STR_UL_LEVEL, level, ground);
			}
			case WID_UL_STYLE: {
				const Company *c = Company::GetIfValid(_local_company);
				return GetString(STR_UL_STYLE, STR_CONFIG_SETTING_VIADUCT_STYLE_CONCRETE + (c == nullptr ? 0 : c->settings.viaduct_style));
			}
			case WID_UL_TAB_PLAN:
				/* The plan mode changes what all tools do, so it can be seen from the other tabs too. */
				return GetString(_build_plan_mode ? STR_UL_TAB_PLAN_ON : STR_UL_TAB_PLAN);
			case WID_UL_RAMP:
				if (_view_layer == MAP_LAYER_SURFACE) return GetString(STR_UL_RAMP_SURFACE);
				return GetString(STR_UL_RAMP, GetLayerLevel(_view_layer) - 1);
			case WID_UL_RAMP_UP:
				if (_view_layer == MAP_LAYER_SURFACE) return GetString(STR_UL_RAMP_UP_SURFACE);
				return GetString(STR_UL_RAMP_UP, GetLayerLevel(_view_layer) + 1);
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
			case WID_UL_GAUGE:
				size.width = std::max<uint>({size.width, static_cast<uint>(GaugeLabelWidth() + ScaleGUITrad(30)), GetStringBoundingBox(STR_UL_GAUGE_SURFACE, FontSize::Small).width + ScaleGUITrad(8)});
				break;
			case WID_UL_BUILT:
				size.width = std::max<uint>(size.width, width);
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.framerect.Vertical());
				break;
			case WID_UL_LEVEL:
				size.width = std::max<uint>(size.width, width);
				size.height = std::max<uint>(size.height, GetCharacterHeight(FontSize::Normal) * 3 + WidgetDimensions::scaled.framerect.Vertical());
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_UL_GAUGE:
				this->DrawGauge(r);
				break;
			case WID_UL_BUILT:
				DrawString(r.Shrink(WidgetDimensions::scaled.framerect), this->BuiltLevelsText(), TextColour::Black, AlignmentH::Centre);
				break;
			case WID_UL_HELP:
				DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), HelpText(_view_layer), TextColour::Black);
				break;
			case WID_UL_LEVEL:
				DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), this->GetWidgetString(WID_UL_LEVEL, STR_NULL), TextColour::Black, {AlignmentH::Centre, AlignmentV::Middle});
				break;
		}
	}

	/** Buttons that build, which a spectator or a company that went bankrupt cannot do. */
	static constexpr WidgetID BUILD_BUTTONS[] = {
		WID_UL_RAMP, WID_UL_RAMP_UP, WID_UL_RAIL, WID_UL_DIG, WID_UL_VENT, WID_UL_AUTO_TUNNEL, WID_UL_AUTO_VIADUCT,
		WID_UL_PASTE, WID_UL_PLAN_MODE, WID_UL_PLAN_BUILD, WID_UL_PLAN_CLEAR, WID_UL_UNDO, WID_UL_REDO, WID_UL_RENEW,
	};

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (!Company::IsValidID(_local_company) && std::ranges::find(BUILD_BUTTONS, widget) != std::end(BUILD_BUTTONS)) return;
		switch (widget) {
			case WID_UL_TAB_VIEW:
			case WID_UL_TAB_BUILD:
			case WID_UL_TAB_COPY:
			case WID_UL_TAB_PLAN:
				this->SelectTab(widget);
				break;

			case WID_UL_UP: ViewLevelUp(1); break;
			case WID_UL_DOWN: ViewLevelDown(1); break;
			case WID_UL_GAUGE:
				this->gauge_dragging = true;
				this->GaugeGoTo(pt.y);
				break;
			case WID_UL_SURFACE: SetViewLayer(MAP_LAYER_SURFACE); break;
			case WID_UL_GHOSTS:
				_underground_show_ghosts = !_underground_show_ghosts;
				this->SetWidgetLoweredState(WID_UL_GHOSTS, _underground_show_ghosts);
				this->SetWidgetDirty(WID_UL_GHOSTS);
				MarkWholeScreenDirty();
				break;
			case WID_UL_PREV_BUILT: this->GoToBuiltLevel(false); break;
			case WID_UL_NEXT_BUILT: this->GoToBuiltLevel(true); break;

			case WID_UL_RAMP:
				HandlePlacePushButton(this, WID_UL_RAMP, SPR_CURSOR_TUNNEL_RAIL, HT_SPECIAL);
				break;

			case WID_UL_VENT:
				HandlePlacePushButton(this, WID_UL_VENT, SPR_CURSOR_TRANSMITTER, HT_RECT);
				break;

			case WID_UL_DIG:
				HandlePlacePushButton(this, WID_UL_DIG, ANIMCURSOR_DEMOLISH, HT_RECT);
				break;

			case WID_UL_AUTO_TUNNEL:
				if (_view_layer != MAP_LAYER_SURFACE) SetViewLayer(MAP_LAYER_SURFACE);
				HandlePlacePushButton(this, WID_UL_AUTO_TUNNEL, SPR_CURSOR_TUNNEL_RAIL, HT_RECT);
				break;

			case WID_UL_AUTO_VIADUCT:
				if (_view_layer != MAP_LAYER_SURFACE) SetViewLayer(MAP_LAYER_SURFACE);
				HandlePlacePushButton(this, WID_UL_AUTO_VIADUCT, SPR_CURSOR_BRIDGE, HT_RECT);
				break;

			case WID_UL_COPY:
				HandlePlacePushButton(this, WID_UL_COPY, SPR_CURSOR_MOUSE, HT_RECT);
				break;

			case WID_UL_PASTE:
				if (_section_clipboard.Empty()) break;
				if (HandlePlacePushButton(this, WID_UL_PASTE, SPR_CURSOR_RAIL_STATION, HT_RECT)) {
					SetTileSelectSize(_section_clipboard.width, _section_clipboard.height);
				}
				break;

			case WID_UL_MIRROR:
				if (_section_clipboard.Empty()) break;
				MirrorSection(_section_clipboard);
				this->paste_tile = INVALID_TILE;
				if (this->IsWidgetLowered(WID_UL_PASTE)) {
					SetTileSelectSize(_section_clipboard.width, _section_clipboard.height);
				} else {
					ShowErrorMessage(GetEncodedString(STR_UL_MIRROR_DONE), {}, WarningLevel::Info);
				}
				break;

			case WID_UL_SAVE_TEMPLATE:
				if (_section_clipboard.Empty()) {
					ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATE_NOTHING), {}, WarningLevel::Info);
					break;
				}
				ShowQueryString({}, STR_UL_TEMPLATE_NAME_QUERY, 32, this, CS_ALPHANUMERAL, {});
				break;

			case WID_UL_TEMPLATES: {
				this->template_names = ListSectionTemplates();
				if (this->template_names.empty()) {
					ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATES_NONE, GetSectionTemplateDir()), {}, WarningLevel::Info);
					break;
				}
				DropDownList list;
				for (size_t i = 0; i < this->template_names.size(); i++) {
					list.push_back(MakeDropDownListStringItem(std::string(this->template_names[i]), static_cast<int>(i)));
				}
				ShowDropDownList(this, std::move(list), -1, WID_UL_TEMPLATES);
				break;
			}

			case WID_UL_PLAN_MODE:
				SetBuildPlanMode(!_build_plan_mode);
				if (_build_plan_mode) ShowErrorMessage(GetEncodedString(STR_UL_PLAN_MODE_ON), {}, WarningLevel::Info);
				break;

			case WID_UL_PLAN_BUILD: {
				if (!Company::IsValidID(_local_company)) break;
				if (IsShiftPressed()) {
					const PlanBuildResult r = EstimateBuildPlan(_local_company);
					ShowErrorMessage(GetEncodedString(STR_UL_PLAN_ESTIMATE, r.cost, r.built, r.failed), {}, WarningLevel::Info);
					break;
				}
				const PlanBuildResult r = BuildThePlan(_local_company);
				if (!IsPlanBeingSent()) ShowErrorMessage(GetEncodedString(STR_UL_PLAN_BUILT, r.built, r.failed), {}, WarningLevel::Info);
				break;
			}

			case WID_UL_PLAN_CLEAR:
				if (Company::IsValidID(_local_company)) ForgetBuildPlan(_local_company);
				break;

			case WID_UL_REDO:
				RedoBuild();
				break;

			case WID_UL_UNDO:
				Command<Commands::UndoBuild>::Post(STR_ERROR_UNDO_FAILED, static_cast<uint8_t>(1));
				break;

			case WID_UL_RENEW:
				HandlePlacePushButton(this, WID_UL_RENEW, SPR_CURSOR_MOUSE, HT_RECT);
				break;

			case WID_UL_ROTATE:
				if (_section_clipboard.Empty()) break;
				RotateSection(_section_clipboard);
				this->paste_tile = INVALID_TILE;
				if (this->IsWidgetLowered(WID_UL_PASTE)) {
					SetTileSelectSize(_section_clipboard.width, _section_clipboard.height);
				} else {
					ShowErrorMessage(GetEncodedString(STR_UL_ROTATE_DONE, _section_clipboard.width, _section_clipboard.height), {}, WarningLevel::Info);
				}
				break;

			case WID_UL_SEE_THROUGH:
				_underground_see_through = !_underground_see_through;
				this->SetWidgetLoweredState(WID_UL_SEE_THROUGH, _underground_see_through);
				this->SetWidgetDirty(WID_UL_SEE_THROUGH);
				if (_underground_see_through) SetViewLayer(MAP_LAYER_SURFACE);
				MarkWholeScreenDirty();
				break;

			case WID_UL_STYLE: {
				const Company *c = Company::GetIfValid(_local_company);
				if (c == nullptr) break;
				DropDownList list;
				for (uint i = 0; i < to_underlying(ViaductStyle::End); i++) list.push_back(MakeDropDownListStringItem(STR_CONFIG_SETTING_VIADUCT_STYLE_CONCRETE + i, i));
				ShowDropDownList(this, std::move(list), c->settings.viaduct_style, WID_UL_STYLE);
				break;
			}

			case WID_UL_XRAY:
				_underground_xray = !_underground_xray;
				this->SetWidgetLoweredState(WID_UL_XRAY, _underground_xray);
				this->SetWidgetDirty(WID_UL_XRAY);
				MarkWholeScreenDirty();
				break;

			case WID_UL_RAMP_UP:
				HandlePlacePushButton(this, WID_UL_RAMP_UP, SPR_CURSOR_TUNNEL_RAIL, HT_SPECIAL);
				break;

			case WID_UL_RAIL:
				ShowBuildRailToolbar(_last_built_railtype);
				break;

			case WID_UL_SECTION:
				ShowUndergroundSectionWindow();
				break;

			case WID_UL_WORKS:
				ShowUndergroundWorksWindow();
				break;

			case WID_UL_TUTORIAL:
				ShowUndergroundTutorialWindow();
				break;
		}
	}

	void OnMouseLoop() override
	{
		if (!this->gauge_dragging) return;
		if (!IsLeftButtonDown()) {
			this->gauge_dragging = false;
			return;
		}
		this->GaugeGoTo(_cursor.pos.y - this->top);
	}

	void OnMouseWheel(int wheel, WidgetID widget) override
	{
		if (widget != WID_UL_GAUGE || wheel == 0) return;
		if (wheel > 0) {
			ViewLevelDown(1);
		} else {
			ViewLevelUp(1);
		}
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_UL_GAUGE) return false;
		GuiShowTooltips(this, GetEncodedString(STR_UL_GAUGE_TOOLTIP), close_cond);
		return true;
	}

	void OnPlaceObject([[maybe_unused]] Point pt, TileIndex tile) override
	{
		if (this->IsWidgetLowered(WID_UL_VENT)) {
			Command<Commands::BuildVentShaft>::Post(STR_ERROR_CAN_T_BUILD_VENT_SHAFT, TileOnLayer(tile, MAP_LAYER_SURFACE));
			return;
		}
		if (this->IsWidgetLowered(WID_UL_DIG) || this->IsWidgetLowered(WID_UL_COPY) || this->IsWidgetLowered(WID_UL_RENEW)) {
			VpStartPlaceSizing(tile, VPM_X_AND_Y, DDSP_DEMOLISH_AREA);
			return;
		}
		if (this->IsWidgetLowered(WID_UL_PASTE)) {
			this->Paste(tile);
			return;
		}
		if (this->IsWidgetLowered(WID_UL_AUTO_TUNNEL) || this->IsWidgetLowered(WID_UL_AUTO_VIADUCT)) {
			VpStartPlaceSizing(tile, VPM_X_OR_Y, DDSP_PLACE_RAIL);
			return;
		}
		PlaceRamp(DetectRampWay(tile), tile, this->IsWidgetLowered(WID_UL_RAMP_UP));
	}

	void OnPlaceDrag(ViewportPlaceMethod select_method, [[maybe_unused]] ViewportDragDropSelectionProcess select_proc, Point pt) override
	{
		VpSelectTilesWithMethod(pt.x, pt.y, select_method);
	}

	void OnPlaceMouseUp([[maybe_unused]] ViewportPlaceMethod select_method, ViewportDragDropSelectionProcess select_proc, Point pt, TileIndex start_tile, TileIndex end_tile) override
	{
		if (pt.x == -1) return;
		if (select_proc == DDSP_PLACE_RAIL && start_tile == end_tile && (this->IsWidgetLowered(WID_UL_AUTO_TUNNEL) || this->IsWidgetLowered(WID_UL_AUTO_VIADUCT))) {
			/* A click marks a point of a way with curves; dragging builds a straight one. */
			AutoRouteClick(end_tile, _last_built_railtype, this->IsWidgetLowered(WID_UL_AUTO_VIADUCT));
			return;
		}
		if (select_proc == DDSP_PLACE_RAIL && this->IsWidgetLowered(WID_UL_AUTO_TUNNEL)) {
			/* Two levels below the lower end, or four with Ctrl. */
			Command<Commands::BuildAutoTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, TileOnLayer(start_tile, MAP_LAYER_SURFACE), TileOnLayer(end_tile, MAP_LAYER_SURFACE), _last_built_railtype, IsCtrlPressed() ? 4 : 2);
			return;
		}
		if (select_proc == DDSP_PLACE_RAIL && this->IsWidgetLowered(WID_UL_AUTO_VIADUCT)) {
			/* Just over the highest ground between both ends, or one level higher with Ctrl. */
			Command<Commands::BuildAutoViaduct>::Post(STR_ERROR_CAN_T_BUILD_VIADUCT_HERE, TileOnLayer(start_tile, MAP_LAYER_SURFACE), TileOnLayer(end_tile, MAP_LAYER_SURFACE), _last_built_railtype, IsCtrlPressed() ? 1 : 0);
			return;
		}
		if (select_proc != DDSP_DEMOLISH_AREA) return;
		if (this->IsWidgetLowered(WID_UL_COPY)) {
			this->Copy(start_tile, end_tile);
			return;
		}
		if (this->IsWidgetLowered(WID_UL_RENEW)) {
			Command<Commands::RenewTrack>::Post(STR_ERROR_CAN_T_RENEW_TRACK, TileOnLayer(end_tile, _view_layer), TileOnLayer(start_tile, _view_layer));
			return;
		}
		Command<Commands::DigUnderground>::Post(STR_ERROR_UNDERGROUND_CAN_T_DIG, end_tile, start_tile, IsCtrlPressed());
	}

	/** Show below the mouse what pasting would build there: blue what fits and red what does not. */
	void PreviewPaste()
	{
		if (!this->IsWidgetLowered(WID_UL_PASTE) || _section_clipboard.Empty() || _thd.drawstyle == HT_NONE) {
			if (this->paste_tile != INVALID_TILE) ClearBuildGhost();
			this->paste_tile = INVALID_TILE;
			return;
		}
		const TileIndex tile = TileOnLayer(TileVirtXY(_thd.pos.x, _thd.pos.y), _view_layer);
		const auto now = std::chrono::steady_clock::now();
		const bool moved = tile != this->paste_tile;
		/* Also when the mouse rests: something may be built there meanwhile. */
		if (now < this->paste_next || (!moved && now < this->paste_next + std::chrono::seconds(1))) return;
		this->paste_tile = tile;

		uint outside;
		std::vector<bool> ok;
		const std::vector<PlacedPiece> pieces = PlaceSection(_section_clipboard, tile, &outside);
		const SectionPasteResult r = EstimatePieces(pieces, &ok);
		BuildGhost ghost;
		AddGhostPieces(ghost, pieces, ok);
		SetBuildGhost(std::move(ghost));
		if (moved) GuiShowTooltips(this, GetEncodedString(STR_UL_PASTE_PREVIEW, r.cost, r.built, r.failed + outside), TooltipCloseCondition::ExitViewport);
		/* A big section must not hold up the game: rest five times as long as it took. */
		this->paste_next = std::chrono::steady_clock::now() + (std::chrono::steady_clock::now() - now) * 5;
	}

	void OnRealtimeTick([[maybe_unused]] uint delta_ms) override
	{
		this->PreviewPaste();
		if (this->IsWidgetLowered(WID_UL_AUTO_TUNNEL) || this->IsWidgetLowered(WID_UL_AUTO_VIADUCT)) {
			AutoRouteHover(this, _last_built_railtype, this->IsWidgetLowered(WID_UL_AUTO_VIADUCT));
		}
	}

	/** Copy the rail, signals, depots, roads and ramps of a rectangle of the shown level. */
	void Copy(TileIndex start_tile, TileIndex end_tile)
	{
		SectionClipboard clip = CopySection(TileOnLayer(start_tile, _view_layer), end_tile);
		if (clip.Empty()) {
			ShowErrorMessage(GetEncodedString(STR_UL_COPY_NOTHING), {}, WarningLevel::Info);
			return;
		}
		ShowErrorMessage(GetEncodedString(STR_UL_COPY_DONE, clip.pieces.size(), clip.width, clip.height), {}, WarningLevel::Info);
		_section_clipboard = std::move(clip);
		ResetObjectToPlace();
		this->SetWidgetsDisabledState(false, WID_UL_PASTE, WID_UL_ROTATE, WID_UL_MIRROR);
		this->SetDirty();
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value() || str->empty()) return;
		if (SaveSectionTemplate(_section_clipboard, *str)) {
			ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATE_SAVED, *str, GetSectionTemplateDir()), {}, WarningLevel::Info);
		} else {
			ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATE_SAVE_FAILED), {}, WarningLevel::Error);
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_UL_STYLE) {
			if (index >= 0) Command<Commands::ChangeCompanySetting>::Post("company.viaduct_style", index);
			return;
		}
		if (widget != WID_UL_TEMPLATES || index < 0 || index >= static_cast<int>(this->template_names.size())) return;
		SectionClipboard clip;
		if (!LoadSectionTemplate(this->template_names[index], clip)) {
			ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATE_LOAD_FAILED), {}, WarningLevel::Error);
			return;
		}
		_section_clipboard = std::move(clip);
		ShowErrorMessage(GetEncodedString(STR_UL_TEMPLATE_LOADED, this->template_names[index], _section_clipboard.pieces.size(), _section_clipboard.width, _section_clipboard.height), {}, WarningLevel::Info);
		this->SetWidgetsDisabledState(false, WID_UL_PASTE, WID_UL_ROTATE, WID_UL_MIRROR);
		this->SetDirty();
	}

	/** Build the copied section with its north corner at a tile of the shown level; with Shift only show the cost. */
	void Paste(TileIndex tile)
	{
		const TileIndex north = TileOnLayer(tile, _view_layer);
		const int x = TileX(TileOnLayer(tile, MAP_LAYER_SURFACE)) * TILE_SIZE;
		const int y = TileY(TileOnLayer(tile, MAP_LAYER_SURFACE)) * TILE_SIZE;
		if (IsShiftPressed()) {
			const SectionPasteResult r = EstimatePasteSection(_section_clipboard, north);
			ShowErrorMessage(GetEncodedString(STR_UL_PASTE_ESTIMATE, r.cost, r.built, r.failed), {}, WarningLevel::Info, x, y);
			return;
		}
		UndoGroup undo_group;
		const SectionPasteResult r = PasteSection(_section_clipboard, north);
		if (r.failed > 0 && !_networking) ShowErrorMessage(GetEncodedString(STR_UL_PASTE_DONE, r.built, r.failed), {}, WarningLevel::Info, x, y);
	}

	void OnPlacePresize([[maybe_unused]] Point pt, TileIndex tile) override
	{
		if (!this->IsWidgetLowered(WID_UL_RAMP) && !this->IsWidgetLowered(WID_UL_RAMP_UP)) return;
		PreviewRamp(this, DetectRampWay(tile), tile, this->IsWidgetLowered(WID_UL_RAMP_UP), this->ramp_preview_tile);
	}

	void OnPlaceObjectAbort() override
	{
		AutoRouteReset();
		if (this->paste_tile != INVALID_TILE) ClearBuildGhost();
		this->paste_tile = INVALID_TILE;
		this->RaiseButtons();
		this->UpdateToggles();
		this->ramp_preview_tile = INVALID_TILE;
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->UpdateToggles();
		/* The window may have been opened before there was a company: enable everything, then disable what can't be used. */
		for (WidgetID w : BUILD_BUTTONS) this->EnableWidget(w);
		this->SetWidgetDisabledState(WID_UL_UP, _view_layer != MAP_LAYER_SURFACE && GetLayerLevel(_view_layer) >= Map::TopLevel());
		this->SetWidgetDisabledState(WID_UL_DIG, _view_layer == MAP_LAYER_SURFACE);
		this->SetWidgetsDisabledState(_section_clipboard.Empty(), WID_UL_PASTE, WID_UL_ROTATE, WID_UL_MIRROR);
		const bool has_plan = Company::IsValidID(_local_company) && GetBuildPlanPieces(_local_company) > 0;
		this->SetWidgetsDisabledState(!has_plan, WID_UL_PLAN_BUILD, WID_UL_PLAN_CLEAR);
		this->SetWidgetDisabledState(WID_UL_UNDO, GetUndoCount() == 0);
		this->SetWidgetDisabledState(WID_UL_REDO, GetRedoCount() == 0);
		if (_view_layer == MAP_LAYER_SURFACE && this->IsWidgetLowered(WID_UL_DIG)) ResetObjectToPlace();
		this->SetWidgetsDisabledState(_view_layer >= Map::DeepestLayer(), WID_UL_DOWN, WID_UL_RAMP);
		/* On the surface the ramp up leads to an elevated construction, on pillars. */
		this->SetWidgetDisabledState(WID_UL_RAMP_UP, false);
		this->SetWidgetDisabledState(WID_UL_STYLE, !Company::IsValidID(_local_company));
		this->SetWidgetLoweredState(WID_UL_SEE_THROUGH, _underground_see_through);
		if (_view_layer >= Map::DeepestLayer() && this->IsWidgetLowered(WID_UL_RAMP)) ResetObjectToPlace();
		if (!Company::IsValidID(_local_company)) {
			for (WidgetID w : BUILD_BUTTONS) this->DisableWidget(w);
		}
		this->built_near.clear();
		this->built_all.clear();
		this->UpdateBuiltLevels();
		this->UpdateBuiltButtons();
		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_layers_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_UL_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
	NWidget(NWID_HORIZONTAL), SetPIP(2, 2, 0),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_GAUGE), SetMinimalSize(56, 0), SetFill(0, 1),
	NWidget(NWID_VERTICAL),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_LEVEL), SetFill(1, 0),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_UP), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_UP, STR_UL_UP_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_UL_DOWN), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_DOWN, STR_UL_DOWN_TOOLTIP),
		EndContainer(),
		NWidget(WWT_TEXTBTN, Colours::Brown, WID_UL_SURFACE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_SURFACE, STR_UL_SURFACE_TOOLTIP),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_TEXTBTN, Colours::Orange, WID_UL_TAB_VIEW), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TAB_VIEW, STR_UL_TAB_VIEW_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Orange, WID_UL_TAB_BUILD), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TAB_BUILD, STR_UL_TAB_BUILD_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Orange, WID_UL_TAB_COPY), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TAB_COPY, STR_UL_TAB_COPY_TOOLTIP),
			NWidget(WWT_TEXTBTN, Colours::Orange, WID_UL_TAB_PLAN), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TAB_PLAN, STR_UL_TAB_PLAN_TOOLTIP),
		EndContainer(),
		NWidget(NWID_SELECTION, Colours::Invalid, WID_UL_TAB_PAGES),
			NWidget(NWID_VERTICAL),
				NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_BUILT), SetFill(1, 0),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_PREV_BUILT), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_PREV_BUILT, STR_UL_PREV_BUILT_TOOLTIP),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_NEXT_BUILT), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_NEXT_BUILT, STR_UL_NEXT_BUILT_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_GHOSTS), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_GHOSTS, STR_UL_GHOSTS_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_XRAY), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_XRAY, STR_UL_XRAY_TOOLTIP),
				EndContainer(),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_SEE_THROUGH), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_SEE_THROUGH, STR_UL_SEE_THROUGH_TOOLTIP),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_SECTION), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_SECTION, STR_UL_SECTION_TOOLTIP),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_WORKS), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_WORKS, STR_UL_WORKS_TOOLTIP),
				EndContainer(),
			EndContainer(),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_RAMP), SetFill(1, 0), SetMinimalSize(0, 16), SetToolTip(STR_UL_RAMP_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_RAMP_UP), SetFill(1, 0), SetMinimalSize(0, 16), SetToolTip(STR_UL_RAMP_UP_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_RAIL), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_RAIL, STR_UL_RAIL_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_DIG), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_DIG, STR_UL_DIG_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_AUTO_TUNNEL), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_AUTO_TUNNEL, STR_UL_AUTO_TUNNEL_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_AUTO_VIADUCT), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_AUTO_VIADUCT, STR_UL_AUTO_VIADUCT_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_VENT), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_VENT, STR_UL_VENT_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_RENEW), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_RENEW, STR_UL_RENEW_TOOLTIP),
				EndContainer(),
				NWidget(WWT_DROPDOWN, Colours::Grey, WID_UL_STYLE), SetFill(1, 0), SetMinimalSize(0, 14), SetToolTip(STR_UL_STYLE_TOOLTIP),
			EndContainer(),
			NWidget(NWID_VERTICAL),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_COPY), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_COPY, STR_UL_COPY_TOOLTIP),
					NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_PASTE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_PASTE, STR_UL_PASTE_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_ROTATE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_ROTATE, STR_UL_ROTATE_TOOLTIP),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_MIRROR), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_MIRROR, STR_UL_MIRROR_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_SAVE_TEMPLATE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_SAVE_TEMPLATE, STR_UL_SAVE_TEMPLATE_TOOLTIP),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_TEMPLATES), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TEMPLATES, STR_UL_TEMPLATES_TOOLTIP),
				EndContainer(),
			EndContainer(),
			NWidget(NWID_VERTICAL),
				NWidget(WWT_TEXTBTN, Colours::Grey, WID_UL_PLAN_MODE), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_PLAN_MODE, STR_UL_PLAN_MODE_TOOLTIP),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_PLAN_BUILD), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_PLAN_BUILD, STR_UL_PLAN_BUILD_TOOLTIP),
					NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_PLAN_CLEAR), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_PLAN_CLEAR, STR_UL_PLAN_CLEAR_TOOLTIP),
				EndContainer(),
			EndContainer(),
		EndContainer(),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_UNDO), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_UNDO, STR_UL_UNDO_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Grey, WID_UL_REDO), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_REDO, STR_UL_REDO_TOOLTIP),
		EndContainer(),
		NWidget(WWT_PUSHTXTBTN, Colours::Green, WID_UL_TUTORIAL), SetFill(1, 0), SetMinimalSize(0, 14), SetStringTip(STR_UL_TUTORIAL, STR_UL_TUTORIAL_TOOLTIP),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_UL_HELP), SetFill(1, 0),
	EndContainer(),
	EndContainer(),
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

/**
 * Show the window of the levels with the tab that has a button.
 * @param button The button.
 */
void ShowUndergroundLayersButton(WidgetID button)
{
	ShowUndergroundLayersWindow();
	auto *w = dynamic_cast<UndergroundLayersWindow *>(FindWindowById(WindowClass::UndergroundLayers, 0));
	if (w == nullptr) return;
	auto it = std::ranges::find(UndergroundLayersWindow::TAB_BUTTONS, button, &std::pair<WidgetID, WidgetID>::first);
	if (it != std::end(UndergroundLayersWindow::TAB_BUTTONS)) w->SelectTab(it->second);
}

/** List of the underground works of the local company: stations, ramps, depots and ventilation shafts. */
struct UndergroundWorksWindow : Window {
	/** One line of the list. */
	struct Work {
		TileIndex tile; ///< Where it is.
		int level; ///< Its height level; for ramps the upper end; INT_MAX for the surface.
		std::string text; ///< What to show.
	};
	std::vector<Work> works; ///< The list, highest level first.
	uint stations = 0, ramps = 0, depots = 0, shafts = 0; ///< Totals.
	Scrollbar *vscroll = nullptr;

	UndergroundWorksWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_UW_SCROLLBAR);
		this->FinishInitNested(number);
		this->Rebuild();
	}

	/** Look for the works again. */
	void Rebuild()
	{
		this->works.clear();
		this->stations = this->ramps = this->depots = this->shafts = 0;
		const CompanyID me = _local_company;
		for (const Station *st : Station::Iterate()) {
			if (st->owner != me || !IsUndergroundTile(st->xy)) continue;
			const int level = GetLayerLevel(GetTileLayer(st->xy));
			this->works.push_back({st->xy, level, GetString(STR_UW_STATION, level, st->index)});
			this->stations++;
		}
		for (TileIndex t : Map::IterateUnderground()) {
			const TileType type = GetTileType(t);
			if (type == TileType::TunnelBridge && IsLayerTunnelTile(t) && GetTileOwner(t) == me && !IsLayerTunnelLowerEnd(t)) {
				const int level = GetLayerLevel(GetTileLayer(t));
				const uint other = GetLayerTunnelOtherLayer(t);
				const StringID str = other == MAP_LAYER_SURFACE ? STR_UW_RAMP_SURFACE : STR_UW_RAMP;
				this->works.push_back({t, level, GetString(str, level, other == MAP_LAYER_SURFACE ? 0 : GetLayerLevel(other))});
				this->ramps++;
			} else if (type == TileType::TunnelBridge && IsLayerTunnelTile(t) && GetTileOwner(t) == me && GetLayerTunnelOtherLayer(t) == MAP_LAYER_SURFACE) {
				/* The lower end of a ramp from the surface: list its entrance. */
				this->works.push_back({GetOtherTunnelEnd(t), INT_MAX - 1, GetString(STR_UW_RAMP_FROM_SURFACE, GetLayerLevel(GetTileLayer(t)))});
				this->ramps++;
			} else if ((type == TileType::Railway && IsRailDepot(t)) || (type == TileType::Road && IsRoadDepot(t))) {
				if (GetTileOwner(t) != me) continue;
				const int level = GetLayerLevel(GetTileLayer(t));
				this->works.push_back({t, level, GetString(STR_UW_DEPOT, level)});
				this->depots++;
			}
		}
		for (TileIndex t : _vent_shafts) {
			if (GetTileOwner(t) != me) continue;
			this->works.push_back({t, INT_MAX, GetString(STR_UW_SHAFT)});
			this->shafts++;
		}
		std::stable_sort(this->works.begin(), this->works.end(), [](const Work &a, const Work &b) { return a.level > b.level; });
		this->vscroll->SetCount(this->works.size());
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_UW_SUMMARY) return GetString(STR_UW_SUMMARY, this->stations, this->ramps, this->depots, this->shafts);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		if (widget != WID_UW_LIST) return;
		resize.height = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		size.height = 12 * resize.height;
		size.width = std::max<uint>(size.width, ScaleGUITrad(360));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_UW_LIST) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const int row = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		if (this->works.empty()) {
			DrawString(ir, STR_UW_EMPTY, TextColour::Black);
			return;
		}
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->works);
		for (auto it = first; it != last; ++it) {
			DrawString(ir.left, ir.right, ir.top, it->text, TextColour::Black);
			ir.top += row;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		if (widget != WID_UW_LIST) return;
		auto it = this->vscroll->GetScrolledItemFromWidget(this->works, pt.y, this, WID_UW_LIST, WidgetDimensions::scaled.framerect.top);
		if (it == this->works.end()) return;
		const TileIndex tile = it->tile;
		if (GetTileLayer(tile) != _view_layer) SetViewLayer(GetTileLayer(tile));
		if (IsCtrlPressed()) {
			ShowExtraViewportWindow(tile);
		} else {
			ScrollMainWindowToTile(tile);
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_UW_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	/** The works change while playing: look again now and then. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_works_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_UW_CAPTION), SetStringTip(STR_UW_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_UW_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_UW_SCROLLBAR), SetToolTip(STR_UW_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_UW_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown),
			NWidget(WWT_TEXT, Colours::Invalid, WID_UW_SUMMARY), SetFill(1, 0), SetResize(1, 0), SetPadding(2),
		EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _underground_works_desc(
	WindowPosition::Automatic, "underground_works", 0, 0,
	WindowClass::UndergroundWorks, WindowClass::None,
	{},
	_nested_underground_works_widgets
);

/** Show the list of the underground works of the local company. */
void ShowUndergroundWorksWindow()
{
	AllocateWindowDescFront<UndergroundWorksWindow>(_underground_works_desc, 0);
}
