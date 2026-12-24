/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_section_gui.cpp Side cut of the terrain and the underground along a line through the centre of the view. */

#include "stdafx.h"
#include "window_gui.h"
#include "window_func.h"
#include "viewport_func.h"
#include "strings_func.h"
#include "gfx_func.h"
#include "map_func.h"
#include "road_map.h"
#include "bridge_map.h"
#include "road_func.h"
#include "tile_map.h"
#include "zoom_func.h"
#include "rail_map.h"
#include "tunnel_map.h"
#include "train.h"
#include "rock_map.h"
#include "palette_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"

#include "widgets/underground_section_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/** Side cut of the terrain and the underground along a line through the centre of the view. */
struct UndergroundSectionWindow : Window {
	Axis axis = Axis::Y; ///< Direction of the line.
	int span = 64; ///< Number of tiles along the line.

	UndergroundSectionWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->InitNested(window_number);
	}

	/**
	 * The surface tile of a column of the cut. Columns go from left to right on the screen:
	 * along the x axis that is from south-west to north-east, along the y axis from north-west to south-east.
	 * @param column The column, from 0.
	 * @return The tile, or INVALID_TILE beyond the map.
	 */
	TileIndex ColumnTile(int column) const
	{
		const TileIndex centre = TileOnLayer(GetMainViewCentreTile(), MAP_LAYER_SURFACE);
		const int offset = column - this->span / 2;
		int x = TileX(centre);
		int y = TileY(centre);
		if (this->axis == Axis::X) {
			x -= offset;
		} else {
			y += offset;
		}
		if (x < 1 || y < 1 || x >= static_cast<int>(Map::MaxX()) || y >= static_cast<int>(Map::MaxY())) return INVALID_TILE;
		return TileXY(x, y);
	}

	/** Is something built on this underground tile? */
	static bool IsUsed(TileIndex tile)
	{
		if (!Map::IsStored(tile) || IsTileType(tile, TileType::Void)) return false;
		return !IsTileType(tile, TileType::Rock) || IsBridgeAbove(tile);
	}

	/** Height level of a tile: the ground for the surface, its own level underground. */
	static int TileLevel(TileIndex tile)
	{
		return IsUndergroundTile(tile) ? GetLayerLevel(GetTileLayer(tile)) : GetTileZ(tile);
	}

	/**
	 * Column of a tile in the cut.
	 * @param tile The tile, on any layer.
	 * @param centre The tile in the centre of the view.
	 * @return The column, or -1 when it is not on the line.
	 */
	int ColumnOf(TileIndex tile, TileIndex centre) const
	{
		const int x = TileX(tile), y = TileY(tile);
		const int cx = TileX(centre), cy = TileY(centre);
		if (x < 1 || y < 1 || x >= static_cast<int>(Map::MaxX()) || y >= static_cast<int>(Map::MaxY())) return -1;
		if (this->axis == Axis::X ? y != cy : x != cx) return -1;
		const int column = (this->axis == Axis::X ? cx - x : y - cy) + this->span / 2;
		return IsInsideMM(column, 0, this->span) ? column : -1;
	}

	/**
	 * Levels shown: a little sky above the highest ground, down to below the deepest construction,
	 * the shown level and the sea.
	 * @return The highest and the lowest level.
	 */
	std::pair<int, int> Range() const
	{
		int top = 1;
		int bottom = -1;
		for (int column = 0; column < this->span; column++) {
			const TileIndex tile = this->ColumnTile(column);
			if (tile == INVALID_TILE) continue;
			top = std::max(top, GetTileMaxZ(tile) + 2);
			for (uint16_t layer : Map::StoredLayersBelow(tile)) {
				if (IsUsed(TileOnLayer(tile, layer))) bottom = std::min(bottom, GetLayerLevel(layer) - 1);
			}
		}
		if (_view_layer != MAP_LAYER_SURFACE) bottom = std::min(bottom, GetLayerLevel(_view_layer) - 1);
		bottom = std::min(bottom, top - 12);
		return {std::min(top, Map::TopLevel()), std::max(bottom, Map::BottomLevel())};
	}

	/** Width of the column with the level numbers. */
	static int LabelWidth()
	{
		return GetStringBoundingBox("-888", FontSize::Small).width + ScaleGUITrad(4);
	}

	/** The part of the graph widget with the picture. */
	static Rect PlotRect(const Rect &r)
	{
		Rect plot = r.Shrink(WidgetDimensions::scaled.framerect);
		plot.left += LabelWidth();
		plot.bottom -= GetCharacterHeight(FontSize::Small) + ScaleGUITrad(2);
		return plot;
	}

	int ColumnLeft(const Rect &plot, int column) const
	{
		return plot.left + column * plot.Width() / this->span;
	}

	static int RowTop(const Rect &plot, std::pair<int, int> range, int level)
	{
		const int rows = range.first - range.second + 1;
		return plot.top + (range.first - level) * plot.Height() / rows;
	}

	/** The rectangle of one tile at one level. */
	Rect Cell(const Rect &plot, std::pair<int, int> range, int column, int level) const
	{
		Rect cell;
		cell.left = this->ColumnLeft(plot, column);
		cell.right = std::max(cell.left, this->ColumnLeft(plot, column + 1) - 1);
		cell.top = RowTop(plot, range, level);
		cell.bottom = std::max(cell.top, RowTop(plot, range, level - 1) - 1);
		return cell;
	}

	static Point Centre(const Rect &r)
	{
		return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
	}

	/** Draw a ramp: a line from this end to its other end. */
	void DrawRamp(const Rect &plot, std::pair<int, int> range, TileIndex tile, int column) const
	{
		const Point from = Centre(this->Cell(plot, range, column, TileLevel(tile)));
		const TileIndex other = GetOtherTunnelEnd(tile);
		const int other_column = this->ColumnOf(other, GetMainViewCentreTile());
		if (other_column < 0) {
			GfxFillRect(from.x - ScaleGUITrad(2), from.y - ScaleGUITrad(2), from.x + ScaleGUITrad(2), from.y + ScaleGUITrad(2), PC_YELLOW);
			return;
		}
		const Point to = Centre(this->Cell(plot, range, other_column, TileLevel(other)));
		GfxDrawLine(from.x, from.y, to.x, to.y, PC_YELLOW, ScaleGUITrad(2));
	}

	/** Draw what is built on one underground tile. */
	void DrawConstruction(const Rect &plot, std::pair<int, int> range, TileIndex tile, int column) const
	{
		const Rect cell = this->Cell(plot, range, column, TileLevel(tile));
		const int third = std::max(1, cell.Height() / 3);
		switch (GetTileType(tile)) {
			case TileType::Railway:
				if (IsRailDepot(tile)) {
					GfxFillRect(cell.Shrink(0, third / 2), PC_BARE_LAND);
				} else if (GetTrackBits(tile).Test(AxisToTrack(this->axis))) {
					GfxFillRect(cell.left, cell.top + third, cell.right, cell.bottom - third, PC_WHITE);
				} else {
					/* Rails across the line or curves: a short piece. */
					const Point c = Centre(cell);
					GfxFillRect(c.x - third, cell.top + third, c.x + third, cell.bottom - third, PC_WHITE);
				}
				break;
			case TileType::Road:
				if (IsRoadDepot(tile)) {
					GfxFillRect(cell.Shrink(0, third / 2), PC_BARE_LAND);
				} else if ((GetAnyRoadBits(tile, RoadTramType::Road) | GetAnyRoadBits(tile, RoadTramType::Tram)).Any(AxisToRoadBits(this->axis))) {
					GfxFillRect(cell.left, cell.top + third, cell.right, cell.bottom - third, PC_DARK_BLUE);
				} else {
					/* A road across the line: a short piece. */
					const Point c = Centre(cell);
					GfxFillRect(c.x - third, cell.top + third, c.x + third, cell.bottom - third, PC_DARK_BLUE);
				}
				break;
			case TileType::Station:
				GfxFillRect(cell, PC_ORANGE);
				break;
			case TileType::TunnelBridge:
				if (IsTunnel(tile)) {
					this->DrawRamp(plot, range, tile, column);
				} else {
					/* A bridge head: the deck starts in the upper part of its level. */
					GfxFillRect(cell.left, cell.top, cell.right, cell.top + third - 1, PC_WHITE);
				}
				break;
			case TileType::Rock:
				/* The deck of a bridge through a cavern. */
				if (IsBridgeAbove(tile)) GfxFillRect(cell.left, cell.top, cell.right, cell.top + third - 1, PC_WHITE);
				break;
			default:
				GfxFillRect(cell.Shrink(third / 2), PC_LIGHT_BLUE);
				break;
		}
	}

	void DrawGraph(const Rect &r) const
	{
		const Rect plot = PlotRect(r);
		const auto range = this->Range();
		const auto [top, bottom] = range;
		const int small = GetCharacterHeight(FontSize::Small);

		GfxFillRect(plot, PC_BLACK);

		/* Terrain: rock below the ground, darker below sea level, the top green. */
		for (int column = 0; column < this->span; column++) {
			const TileIndex tile = this->ColumnTile(column);
			if (tile == INVALID_TILE) continue;
			const int z_max = GetTileMaxZ(tile);
			for (int level = std::min(z_max - 1, top); level >= bottom; level--) {
				const PixelColour colour = level < 0 ? PC_DARK_GREY : PC_GREY;
				GfxFillRect(this->Cell(plot, range, column, level), colour);
			}
			const int ground_y = RowTop(plot, range, z_max - 1);
			const Rect cell = this->Cell(plot, range, column, z_max - 1);
			const bool water = IsTileType(tile, TileType::Water);
			GfxFillRect(cell.left, ground_y - ScaleGUITrad(1), cell.right, ground_y, water ? PC_WATER : PC_GRASS_LAND);

			/* On the surface: towns and rails, and the entrances to the underground. */
			const int mark = std::max(2, ScaleGUITrad(3));
			switch (GetTileType(tile)) {
				case TileType::House: GfxFillRect(cell.left, ground_y - mark * 2, cell.right, ground_y - ScaleGUITrad(2), PC_DARK_RED); break;
				case TileType::Railway: GfxFillRect(cell.left, ground_y - mark, cell.right, ground_y - ScaleGUITrad(2), PC_WHITE); break;
				case TileType::Road: GfxFillRect(cell.left, ground_y - mark, cell.right, ground_y - ScaleGUITrad(2), PC_DARK_GREY); break;
				case TileType::Station: GfxFillRect(cell.left, ground_y - mark * 2, cell.right, ground_y - ScaleGUITrad(2), PC_ORANGE); break;
				default: break;
			}
			if (IsLayerTunnelTile(tile)) this->DrawRamp(plot, range, tile, column);

			/* Underground constructions at their level. */
			for (uint16_t layer : Map::StoredLayersBelow(tile)) {
				const int level = GetLayerLevel(layer);
				if (level > top || level < bottom) continue;
				const TileIndex below = TileOnLayer(tile, layer);
				if (IsUsed(below)) this->DrawConstruction(plot, range, below, column);
			}
		}

		/* Trains and road vehicles, in red. */
		const TileIndex centre = GetMainViewCentreTile();
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (v->type != VehicleType::Train && v->type != VehicleType::Road) continue;
			const int column = this->ColumnOf(v->tile, centre);
			if (column < 0) continue;
			const int level = IsUndergroundTile(v->tile) ? GetLayerLevel(GetTileLayer(v->tile)) : GetTileZ(v->tile);
			if (level > top || level < bottom) continue;
			const Rect cell = this->Cell(plot, range, column, level);
			const int h = std::max(2, cell.Height() / 3);
			GfxFillRect(cell.left, cell.top + h, cell.right, cell.bottom - h + 1, PC_RED);
		}

		/* Sea level, the shown level and the centre of the view. */
		if (-1 >= bottom && 0 <= top) {
			const int y = RowTop(plot, range, -1);
			GfxFillRect(plot.left, y, plot.right, y, PC_LIGHT_BLUE);
		}
		if (_view_layer != MAP_LAYER_SURFACE) {
			const int level = GetLayerLevel(_view_layer);
			if (level <= top && level >= bottom) {
				const Rect row = {plot.left, RowTop(plot, range, level), plot.right, std::max(RowTop(plot, range, level), RowTop(plot, range, level - 1) - 1)};
				DrawRectOutline(row, PC_YELLOW);
			}
		}
		const int centre_x = Centre(this->Cell(plot, range, this->span / 2, top)).x;
		GfxDrawLine(centre_x, plot.top, centre_x, plot.bottom, PC_WHITE, 1, 2);

		/* Level numbers. */
		const int rows = top - bottom + 1;
		int step = 1;
		for (int s : {1, 2, 5, 10, 20, 50, 100}) {
			step = s;
			if (s * plot.Height() / rows >= small) break;
		}
		const int current = _view_layer == MAP_LAYER_SURFACE ? INT_MAX : GetLayerLevel(_view_layer);
		for (int level = top; level >= bottom; level--) {
			if (level % step != 0 && level != current) continue;
			const Rect cell = this->Cell(plot, range, 0, level);
			const TextColour colour = level == current ? TextColour::Yellow : (level == 0 ? TextColour::LightBlue : TextColour::Black);
			DrawString(r.left, plot.left - ScaleGUITrad(2), Centre(cell).y - small / 2, fmt::format("{}", level), colour, AlignmentH::End, false, FontSize::Small);
		}

		/* Which way the line goes. */
		const int label_y = plot.bottom + ScaleGUITrad(2);
		const bool along_x = this->axis == Axis::X;
		DrawString(plot.left, plot.right, label_y, along_x ? STR_US_SOUTH_WEST : STR_US_NORTH_WEST, TextColour::Black, AlignmentH::Start, false, FontSize::Small);
		DrawString(plot.left, plot.right, label_y, STR_US_CENTRE, TextColour::Black, AlignmentH::Centre, false, FontSize::Small);
		DrawString(plot.left, plot.right, label_y, along_x ? STR_US_NORTH_EAST : STR_US_SOUTH_EAST, TextColour::Black, AlignmentH::End, false, FontSize::Small);
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_US_AXIS: return GetString(this->axis == Axis::X ? STR_US_AXIS_X : STR_US_AXIS_Y);
			case WID_US_ZOOM: return GetString(STR_US_ZOOM, this->span);
			default: return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget != WID_US_GRAPH) return;
		size.width = std::max<uint>(size.width, ScaleGUITrad(520));
		size.height = std::max<uint>(size.height, ScaleGUITrad(260));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_US_GRAPH) this->DrawGraph(r);
	}

	void OnClick(Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_US_AXIS:
				this->axis = OtherAxis(this->axis);
				this->ReInit();
				break;

			case WID_US_ZOOM:
				this->span = this->span == 32 ? 64 : (this->span == 64 ? 128 : 32);
				this->ReInit();
				break;

			case WID_US_GRAPH: {
				/* Go to the tile and level that was clicked. */
				const Rect plot = PlotRect(this->GetWidget<NWidgetBase>(WID_US_GRAPH)->GetCurrentRect());
				if (pt.x < plot.left || pt.x > plot.right || pt.y < plot.top || pt.y > plot.bottom) break;
				const int column = Clamp((pt.x - plot.left) * this->span / std::max(1, plot.Width()), 0, this->span - 1);
				const auto range = this->Range();
				const int rows = range.first - range.second + 1;
				const int level = range.first - Clamp((pt.y - plot.top) * rows / std::max(1, plot.Height()), 0, rows - 1);
				const TileIndex tile = this->ColumnTile(column);
				if (tile == INVALID_TILE) break;
				const uint layer = (level < GetTileZ(tile) && IsValidUndergroundLevel(level)) ? GetLevelLayer(level) : MAP_LAYER_SURFACE;
				SetViewLayer(layer);
				ScrollMainWindowToTile(TileOnLayer(tile, layer));
				break;
			}
		}
	}

	bool OnTooltip([[maybe_unused]] Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_US_GRAPH) return false;
		GuiShowTooltips(this, GetEncodedString(STR_US_TOOLTIP), close_cond);
		return true;
	}

	/** Follow the view and the trains. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::milliseconds(300), [this](auto) {
		this->SetWidgetDirty(WID_US_GRAPH);
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_underground_section_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_US_CAPTION), SetStringTip(STR_US_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(WWT_EMPTY, Colours::Invalid, WID_US_GRAPH), SetFill(1, 1),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_US_AXIS), SetFill(1, 0), SetMinimalSize(0, 14), SetToolTip(STR_US_AXIS_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_US_ZOOM), SetFill(1, 0), SetMinimalSize(0, 14), SetToolTip(STR_US_ZOOM_TOOLTIP),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _underground_section_desc(
	WindowPosition::Automatic, "underground_section", 0, 0,
	WindowClass::UndergroundSection, WindowClass::None,
	{},
	_nested_underground_section_widgets
);

/** Show the side cut of the terrain and the underground. */
void ShowUndergroundSectionWindow()
{
	AllocateWindowDescFront<UndergroundSectionWindow>(_underground_section_desc, 0);
}
