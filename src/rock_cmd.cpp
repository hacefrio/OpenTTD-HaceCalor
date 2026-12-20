/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rock_cmd.cpp Handling of underground rock tiles. */

#include "stdafx.h"
#include "rock_map.h"
#include "void_map.h"
#include "tunnel_map.h"
#include "landscape.h"
#include "viewport_func.h"
#include "slope_func.h"
#include "economy_func.h"
#include "command_type.h"

#include "table/strings.h"
#include "table/sprites.h"

#include "safeguards.h"

/** How many times the price of clearing surface rocks it costs to dig out one underground tile. */
static const uint EXCAVATION_PRICE_FACTOR = 4;

/**
 * Fill the underground layer with solid rock, surrounded by a border of void tiles.
 * The border keeps vehicles and constructions from crossing into another layer.
 */
void InitializeUndergroundLayer()
{
	/* A new map always starts with the surface in view. */
	_view_layer = MAP_LAYER_SURFACE;

	for (uint layer = MAP_LAYER_UNDERGROUND; layer < MAP_LAYER_COUNT; layer++) {
		const uint y_start = layer * Map::SizeY();
		for (uint y = 0; y < Map::SizeY(); y++) {
			for (uint x = 0; x < Map::SizeX(); x++) {
				TileIndex tile = TileXY(x, y_start + y);
				if (x == 0 || y == 0 || x == Map::MaxX() || y == Map::MaxY()) {
					MakeVoid(tile);
				} else {
					MakeRock(tile, false);
				}
			}
		}
	}
}

/** @copydoc DrawTileProc */
static void DrawTile_Rock(TileInfo *ti)
{
	if (IsRockExcavated(ti->tile)) {
		DrawGroundSprite(SPR_FLAT_BARE_LAND + SlopeToSpriteOffset(ti->tileh), PALETTE_TO_GREY);
		return;
	}

	/* Show the footprint of what is on the surface above, so you can find your way underground:
	 * brown earth below towns, industries, roads and rails, grey rock elsewhere. */
	const TileIndex above = TileOnLayer(ti->tile, MAP_LAYER_SURFACE);
	switch (GetTileType(above)) {
		case TileType::House:
		case TileType::Industry:
		case TileType::Object:
		case TileType::Road:
		case TileType::Railway:
		case TileType::Station:
		case TileType::TunnelBridge:
			DrawGroundSprite(SPR_FLAT_BARE_LAND + SlopeToSpriteOffset(ti->tileh), PAL_NONE);
			break;

		default:
			DrawGroundSprite(SPR_FLAT_ROCKY_LAND_1 + SlopeToSpriteOffset(ti->tileh), PALETTE_NEWSPAPER);
			break;
	}
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Rock(TileIndex tile, uint x, uint y, [[maybe_unused]] bool ground_vehicle)
{
	auto [tileh, z] = GetTilePixelSlope(tile);
	return z + GetPartialPixelZ(x & 0xF, y & 0xF, tileh);
}

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Rock(TileIndex tile, DoCommandFlags flags)
{
	/* Keep the tile below the entrance of a ramp from the layer above free, trains pass through it. */
	TileIndex above = TileOnLayer(tile, GetTileLayer(tile) - 1);
	if (IsLayerTunnelTile(above) && !IsLayerTunnelLowerEnd(above)) return CommandCost(STR_ERROR_LAYER_TUNNEL_DESCENT_IN_THE_WAY);

	CommandCost cost(ExpensesType::Construction);
	if (!IsRockExcavated(tile)) cost.AddCost(_price[Price::ClearRocks] * EXCAVATION_PRICE_FACTOR);

	if (flags.Test(DoCommandFlag::Execute)) {
		MakeRock(tile, true);
		MarkTileDirtyByTile(tile);
	}
	return cost;
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Rock(TileIndex tile, TileDesc &td)
{
	td.str = IsRockExcavated(tile) ? STR_LAI_ROCK_DESCRIPTION_EXCAVATED : STR_LAI_ROCK_DESCRIPTION_SOLID;
	td.owner[0] = GetTileOwner(tile);
}

/** @copydoc TileLoopProc */
static void TileLoop_Rock(TileIndex)
{
	/* Nothing grows underground. */
}

/** TileTypeProcs definitions for TileType::Rock tiles. */
extern const TileTypeProcs _tile_type_rock_procs = {
	.draw_tile_proc = DrawTile_Rock,
	.get_slope_pixel_z_proc = GetSlopePixelZ_Rock,
	.clear_tile_proc = ClearTile_Rock,
	.get_tile_desc_proc = GetTileDesc_Rock,
	.tile_loop_proc = TileLoop_Rock,
	.terraform_tile_proc = [](TileIndex, DoCommandFlags, int, Slope) { return CommandCost(STR_ERROR_CAN_T_TERRAFORM_UNDERGROUND); },
};
