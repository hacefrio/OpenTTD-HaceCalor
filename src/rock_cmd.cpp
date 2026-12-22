/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rock_cmd.cpp Handling of underground rock tiles. */

#include "stdafx.h"
#include "rock_map.h"
#include "road_map.h"
#include "void_map.h"
#include "tunnel_map.h"
#include "landscape.h"
#include "viewport_func.h"
#include "slope_func.h"
#include "economy_func.h"
#include "command_func.h"
#include "tilehighlight_func.h"
#include "rail.h"
#include "rail_map.h"
#include "track_func.h"
#include "station_map.h"
#include "tunnelbridge_map.h"
#include "bridge.h"
#include "bridge_map.h"
#include "water_map.h"
#include "landscape_cmd.h"
#include "tilearea_type.h"
#include "station_base.h"
#include "cargotype.h"
#include "elevated.h"

#include "table/strings.h"
#include "table/sprites.h"

#include "safeguards.h"

/** How many times the price of clearing surface rocks it costs to dig out one underground tile. */
static const uint EXCAVATION_PRICE_FACTOR = 4;
/** Every this many levels deeper below the surface, digging costs the base price once more. */
static const int EXCAVATION_DEPTH_STEP = 4;
/** How many times dearer it is to dig below water: it must be kept out. */
static const uint UNDERWATER_PRICE_FACTOR = 3;

/**
 * Is there water on the surface above an underground tile?
 * @param tile The underground tile.
 * @return True below sea, rivers, canals and coasts.
 */
bool IsUnderWater(TileIndex tile)
{
	/* A viaduct over the water is above it, not below. */
	return IsTileType(TileOnLayer(tile, MAP_LAYER_SURFACE), TileType::Water) && !IsAirTile(tile);
}

/**
 * Price to dig out one underground tile: dearer the deeper it is below the surface, and much dearer under water.
 * @param tile The underground tile.
 * @return The price.
 */
Money GetExcavationCost(TileIndex tile)
{
	const int depth = std::max(1, GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE)) - GetLayerLevel(GetTileLayer(tile)));
	Money cost = _price[Price::ClearRocks] * EXCAVATION_PRICE_FACTOR;
	cost += cost * (depth - 1) / EXCAVATION_DEPTH_STEP;
	if (IsUnderWater(tile)) cost *= UNDERWATER_PRICE_FACTOR;
	return cost;
}

bool _underground_xray = true; ///< Show from the surface, as blue lines, what is built below it.

/**
 * Prepare the underground for a new map: nothing is stored until something is dug.
 */
void InitializeUndergroundLayer()
{
	/* A new map always starts with the surface in view. */
	_view_layer = MAP_LAYER_SURFACE;
}

/**
 * Set up a tile of a new underground page: solid rock, with a border of void tiles around each layer.
 * The border keeps vehicles and constructions from crossing into another layer.
 * @param tile The underground tile.
 */
void InitializeUndergroundTile(TileIndex tile)
{
	const uint x = TileX(tile);
	const uint y = TileLayerY(tile);
	if (x == 0 || y == 0 || x == Map::MaxX() || y == Map::MaxY()) {
		MakeVoid(tile);
	} else {
		MakeRock(tile, false);
	}
}

static void DrawRockSurfaceFootprint(TileInfo *ti);

bool _underground_show_ghosts = true; ///< Show the rails of the levels right above and below the shown one.

/**
 * The rails on an underground tile, as shown in the ghost of a neighbouring level.
 * @param tile The tile; it does not have to be stored.
 * @return The tracks, or none.
 */
static TrackBits GetGhostTracks(TileIndex tile)
{
	if (!Map::IsStored(tile)) return TrackBits{};
	switch (GetTileType(tile)) {
		case TileType::Railway:
			return IsRailDepot(tile) ? TrackBits{DiagDirToDiagTrack(GetRailDepotDirection(tile))} : GetTrackBits(tile);
		case TileType::Station:
			return HasStationRail(tile) ? TrackBits{AxisToTrack(GetRailStationAxis(tile))} : TrackBits{};
		case TileType::TunnelBridge:
			return GetTunnelBridgeTransportType(tile) != TransportType::Water ? TrackBits{DiagDirToDiagTrack(GetTunnelBridgeDirection(tile))} : TrackBits{};
		case TileType::Rock:
			/* The middle of a bridge through a cavern. */
			return IsBridgeAbove(tile) ? TrackBits{AxisToTrack(GetBridgeAxis(tile))} : TrackBits{};
		case TileType::Road: {
			/* Roads are shown with the same straight shapes as rails. */
			if (IsRoadDepot(tile)) return TrackBits{DiagDirToDiagTrack(GetRoadDepotDirection(tile))};
			const RoadBits bits = GetAllRoadBits(tile);
			TrackBits tracks{};
			if (bits.Any(ROAD_X)) tracks.Set(Track::X);
			if (bits.Any(ROAD_Y)) tracks.Set(Track::Y);
			return tracks;
		}
		default:
			return TrackBits{};
	}
}

/**
 * Draw the shape of the rails of a tile.
 * @param tile The tile, on any level.
 * @param pal The colour.
 * @param z_offset How far to raise (or sink, when negative) them, in pixels.
 */
static void DrawTracks(TileIndex tile, PaletteID pal, int z_offset)
{
	const TrackBits tracks = GetGhostTracks(tile);
	if (tracks.None()) return;

	/* Only the shape matters; the plain rail sprites exist for every rail type. */
	const auto &sprites = GetRailTypeInfo(RAILTYPE_RAIL)->base_sprites;
	const std::pair<Track, SpriteID> pieces[] = {
		{Track::X, sprites.single_x}, {Track::Y, sprites.single_y},
		{Track::Upper, sprites.single_n}, {Track::Lower, sprites.single_s},
		{Track::Left, sprites.single_w}, {Track::Right, sprites.single_e},
	};
	for (const auto &[track, sprite] : pieces) {
		if (!tracks.Test(track)) continue;
		DrawGroundSpriteAt(sprite, pal, 0, 0, z_offset);
	}
}

/**
 * Draw the rails of another level as a blue ghost, raised for the level above, sunk for the level below.
 * @param tile The tile on the other level.
 * @param z_offset How far to raise (or sink, when negative) the ghost, in pixels.
 */
static void DrawGhostTracks(TileIndex tile, int z_offset)
{
	/* Blue, unlike anything real underground: grey rock, grey rails, red marks. */
	DrawTracks(tile, PALETTE_SEL_TILE_BLUE, z_offset);
}

/**
 * Draw the ghosts of the levels right above and below an underground tile.
 * @param ti The tile.
 */
static void DrawNeighbourGhosts(const TileInfo *ti)
{
	if (!_underground_show_ghosts) return;
	const uint layer = GetTileLayer(ti->tile);
	const int lift = TILE_HEIGHT / 2;
	if (layer > MAP_LAYER_UNDERGROUND) DrawGhostTracks(TileOnLayer(ti->tile, layer - 1), lift);
	if (layer + 1 < Map::LayerCount()) DrawGhostTracks(TileOnLayer(ti->tile, layer + 1), -lift);
}

/**
 * Is the player using a tool that builds on tiles (rails, stations, signals, ...)?
 * Then the underground shows where it cannot be built.
 * @return True when such a tool is active.
 */
bool IsUndergroundBuildToolActive()
{
	return (_thd.place_mode & HT_DRAG_MASK) != HT_NONE;
}

/**
 * Draw the land below a tile in the air, darkened, to find your way while building on pillars.
 * Everything is drawn flat, on the tile that is right above it: brown where no pillar can stand.
 * @param surface The surface tile.
 */
static void DrawGroundBelowAir(TileIndex surface)
{
	switch (GetTileType(surface)) {
		case TileType::Water:
			DrawGroundSprite(SPR_FLAT_WATER_TILE, PAL_NONE);
			break;

		case TileType::House:
		case TileType::Industry:
		case TileType::Object:
		case TileType::Station:
			DrawGroundSprite(SPR_FLAT_BARE_LAND, PAL_NONE);
			break;

		case TileType::Road:
			if (IsNormalRoad(surface)) {
				const RoadBits bits = GetAllRoadBits(surface);
				/* The sprites of a road along Y, along X and a crossing. */
				DrawGroundSprite(SPR_ROAD_Y + (bits == ROAD_X ? 1 : bits == ROAD_Y ? 0 : 2), PAL_NONE);
			} else {
				DrawGroundSprite(SPR_FLAT_BARE_LAND, PAL_NONE);
			}
			break;

		default:
			DrawGroundSprite(SPR_FLAT_GRASS_TILE, PAL_NONE);
			break;
	}
	/* The shade; the same tile again, see-through. */
	DrawGroundSprite(SPR_FLAT_BARE_LAND | (1U << PALETTE_MODIFIER_TRANSPARENT), PALETTE_TO_TRANSPARENT);
	/* Rail after it, so it stands out. */
	if (IsTileType(surface, TileType::Railway) || IsTileType(surface, TileType::TunnelBridge)) DrawTracks(surface, PAL_NONE, 0);
}

/**
 * Draw the ground of a rock tile. At a height level where the surface above is lower
 * than the tile, there is no earth: draw it black (open air), so the
 * outline of the hills at this height shows. Inside the earth, show the footprint of
 * what is built on the surface above, so you can find your way underground: brown earth
 * below towns, industries, roads and rails, grey rock elsewhere.
 * @param ti The tile.
 * @param excavated Whether the rock was dug out.
 */
static void DrawRockGround(TileInfo *ti, bool excavated)
{
	const TileIndex above = TileOnLayer(ti->tile, MAP_LAYER_SURFACE);
	if (GetLayerLevel(GetTileLayer(ti->tile)) >= GetTileZ(above)) {
		if (_view_shows_ground) {
			DrawGroundBelowAir(above);
		} else {
			DrawGroundSprite(SPR_FLAT_BARE_LAND, PALETTE_ALL_BLACK);
		}
		/* While building: the air where pillars can stand is outlined, the rest marked red. */
		if (IsUndergroundBuildToolActive()) {
			DrawGroundSprite(SPR_SELECT_TILE, CheckUndergroundSpace(ti->tile).Failed() ? PALETTE_SEL_TILE_RED : PALETTE_SEL_TILE_BLUE);
		}
		DrawNeighbourGhosts(ti);
		return;
	}

	if (excavated) {
		DrawGroundSprite(SPR_FLAT_BARE_LAND + SlopeToSpriteOffset(ti->tileh), PALETTE_NEWSPAPER);
	} else {
		DrawRockSurfaceFootprint(ti);
		/* Mineral deposits: stones in the rock. */
		if (Map::IsStored(ti->tile) && IsTileType(ti->tile, TileType::Rock)) {
			switch (GetRockDeposit(ti->tile)) {
				case RockDeposit::Coal: DrawGroundSprite(SPR_FLAT_ROCKY_LAND_1 + SlopeToSpriteOffset(ti->tileh), PAL_NONE); break;
				case RockDeposit::Ore: DrawGroundSprite(SPR_FLAT_ROCKY_LAND_2 + SlopeToSpriteOffset(ti->tileh), PAL_NONE); break;
				default: break;
			}
		}
	}

	/* While building, mark in red the rock that cannot be used: too close to another tunnel or below a ramp. */
	if (IsUndergroundBuildToolActive() && CheckUndergroundSpace(ti->tile).Failed()) {
		DrawGroundSprite(SPR_SELECT_TILE + SlopeToSpriteOffset(ti->tileh), PALETTE_SEL_TILE_RED);
	}
	DrawNeighbourGhosts(ti);
}

/**
 * Draw untouched rock, brown where something is built on the surface above.
 * @param ti The tile.
 */
static void DrawRockSurfaceFootprint(TileInfo *ti)
{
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

/** @copydoc DrawTileProc */
static void DrawTile_Rock(TileInfo *ti)
{
	DrawRockGround(ti, IsRockExcavated(ti->tile));
	/* A bridge through a dug-out cavern. */
	DrawBridgeMiddle(ti, {});
}

/**
 * Draw an underground tile that was never dug and is not stored: solid rock, or the void border of the layer.
 * @param ti The tile.
 */
void DrawUntouchedRock(TileInfo *ti)
{
	const uint x = TileX(ti->tile);
	const uint y = TileLayerY(ti->tile);
	if (x == 0 || y == 0 || x == Map::MaxX() || y == Map::MaxY()) return;
	DrawRockGround(ti, false);
}

/** @copydoc GetSlopePixelZProc */
static int GetSlopePixelZ_Rock(TileIndex tile, uint x, uint y, [[maybe_unused]] bool ground_vehicle)
{
	auto [tileh, z] = GetTilePixelSlope(tile);
	return z + GetPartialPixelZ(x & 0xF, y & 0xF, tileh);
}

/**
 * Is something built on this underground tile? Untouched and dug-out rock count as free.
 * @param tile The tile; it does not have to be stored.
 * @return True when there is a construction.
 */
static bool IsUndergroundTileUsed(TileIndex tile)
{
	if (!Map::IsStored(tile)) return false;
	if (IsTileType(tile, TileType::Void)) return false;
	/* Dug-out rock with a bridge over it is in use too. */
	return !IsTileType(tile, TileType::Rock) || IsBridgeAbove(tile);
}

/**
 * Is something built underground below this surface tile, at the given height level or higher?
 * Lowering the terrain to that level would leave it without ground above.
 * @param surface The surface tile.
 * @param level The lowest level that would lose its ground.
 * @return True when there is a construction in the way.
 */
bool IsUndergroundBuiltFromLevel(TileIndex surface, int level)
{
	for (uint16_t layer : Map::StoredLayersBelow(surface)) {
		if (GetLayerLevel(layer) >= level && IsUndergroundTileUsed(TileOnLayer(surface, layer))) return true;
	}
	return false;
}

/**
 * Find the underground layers with constructions in a square around a tile.
 * Only the stored pages are looked at, so this is cheap even on a big map.
 * @param centre Centre of the square, on any layer.
 * @param radius Half the size of the square, in tiles.
 * @return For each layer with a construction: one of its tiles, the one closest to the centre.
 */
std::map<uint, TileIndex> FindBuiltLayersNear(TileIndex centre, uint radius)
{
	std::map<uint, TileIndex> found;
	std::map<uint, uint> best_distance;
	const TileIndex c = TileOnLayer(centre, MAP_LAYER_SURFACE);
	const uint cx = TileX(c), cy = TileY(c);
	const uint x0 = cx > radius ? cx - radius : 0, y0 = cy > radius ? cy - radius : 0;
	const uint x1 = std::min(cx + radius, Map::MaxX()), y1 = std::min(cy + radius, Map::MaxY());
	const uint mask = ~(UNDERGROUND_PAGE_SIZE - 1);

	/* The closest pages first: once a layer is found, pages further away need no look. */
	struct Page {
		uint distance; ///< Distance of its closest tile to the centre.
		uint x, y; ///< Its first tile.
	};
	std::vector<Page> pages;
	auto distance_to = [](uint c, uint first) { return c < first ? first - c : (c >= first + UNDERGROUND_PAGE_SIZE ? c - (first + UNDERGROUND_PAGE_SIZE - 1) : 0); };
	for (uint py = y0 & mask; py <= y1; py += UNDERGROUND_PAGE_SIZE) {
		for (uint px = x0 & mask; px <= x1; px += UNDERGROUND_PAGE_SIZE) {
			if (Map::StoredLayersBelow(TileXY(px, py)).empty()) continue;
			pages.emplace_back(distance_to(cx, px) + distance_to(cy, py), px, py);
		}
	}
	std::ranges::stable_sort(pages, {}, &Page::distance);

	for (const auto &[page_distance, px, py] : pages) {
		for (uint16_t layer : Map::StoredLayersBelow(TileXY(px, py))) {
			auto known = best_distance.find(layer);
			uint best = known == best_distance.end() ? UINT_MAX : known->second;
			if (best <= page_distance) continue;
			for (uint y = std::max(py, y0); y < std::min(py + UNDERGROUND_PAGE_SIZE, y1 + 1); y++) {
				for (uint x = std::max(px, x0); x < std::min(px + UNDERGROUND_PAGE_SIZE, x1 + 1); x++) {
					const uint d = Delta(x, cx) + Delta(y, cy);
					if (d >= best) continue;
					const TileIndex t = TileOnLayer(TileXY(x, y), layer);
					if (!IsUndergroundTileUsed(t)) continue;
					best = d;
					best_distance[layer] = d;
					found[layer] = t;
				}
			}
		}
	}
	return found;
}

/**
 * Is this tile below the entrance of a ramp that goes down to its layer?
 * The trains of that ramp pass through it.
 * @param entrance The tile that may be a ramp entrance.
 * @param layer The layer of the tile below it.
 * @return True when the trains of the ramp pass here.
 */
static bool IsBelowRampEntrance(TileIndex entrance, uint layer)
{
	if (!Map::IsStored(entrance) || !IsLayerTunnelTile(entrance) || IsLayerTunnelLowerEnd(entrance)) return false;
	return GetLayerTunnelOtherLayer(entrance) == layer;
}

/**
 * Check whether something can be built on an underground tile: there must be ground above it,
 * the height levels right above and below must be free (a train needs room), and it must not
 * be where the trains of a ramp go down.
 * @param tile The underground tile.
 * @return Success, or the reason it cannot be used.
 */
CommandCost CheckUndergroundSpace(TileIndex tile)
{
	const uint layer = GetTileLayer(tile);
	const int level = GetLayerLevel(layer);
	const TileIndex surface = TileOnLayer(tile, MAP_LAYER_SURFACE);

	if (level >= GetTileZ(surface)) {
		/* In the air: an elevated construction on pillars. */
		CommandCost elevated = CheckElevatedSpace(tile);
		if (elevated.Failed()) return elevated;
	} else {
		/* Below water, a level of rock must be left to keep the water out. */
		if (IsTileType(surface, TileType::Water) && level >= GetTileZ(surface) - 1) return CommandCost(STR_ERROR_UNDERGROUND_WATER_ABOVE);
	}

	if (IsBelowRampEntrance(surface, layer)) return CommandCost(STR_ERROR_LAYER_TUNNEL_DESCENT_IN_THE_WAY);
	if (layer > MAP_LAYER_UNDERGROUND) {
		const TileIndex above = TileOnLayer(tile, layer - 1);
		if (IsBelowRampEntrance(above, layer)) return CommandCost(STR_ERROR_LAYER_TUNNEL_DESCENT_IN_THE_WAY);
		if (IsUndergroundTileUsed(above)) return CommandCost(STR_ERROR_UNDERGROUND_TOO_CLOSE);
	}
	if (layer + 1 < Map::LayerCount() && IsUndergroundTileUsed(TileOnLayer(tile, layer + 1))) {
		return CommandCost(STR_ERROR_UNDERGROUND_TOO_CLOSE);
	}
	return CommandCost();
}

/** @copydoc ClearTileProc */
static CommandCost ClearTile_Rock(TileIndex tile, DoCommandFlags flags)
{
	CommandCost space = CheckUndergroundSpace(tile);
	if (space.Failed()) return space;

	CommandCost cost(ExpensesType::Construction);
	/* Untouched rock is not stored; do not store it just to look at it. */
	if (IsAirTile(tile)) {
		/* Nothing to dig in the air: the pillars are paid for instead. */
		if (!Map::IsStored(tile) || !IsRockExcavated(tile)) cost.AddCost(GetElevatedSupportCost(tile));
	} else if (!Map::IsStored(tile) || !IsRockExcavated(tile)) {
		cost.AddCost(GetExcavationCost(tile));
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		MakeRock(tile, true);
		MarkTileDirtyByTile(tile);
	}
	return cost;
}

/**
 * Dig out the solid rock of an area on one underground level, leaving everything else alone.
 * @param flags For this command.
 * @param tile End tile of the area.
 * @param start_tile Start tile of the area.
 * @param diagonal Whether the area is a diagonal rectangle.
 * @return The cost of this operation or an error.
 */
CommandCost CmdDigUnderground(DoCommandFlags flags, TileIndex tile, TileIndex start_tile, bool diagonal)
{
	if (!IsValidTile(tile) || !IsValidTile(start_tile) || !IsUndergroundTile(tile) || GetTileLayer(tile) != GetTileLayer(start_tile)) return CMD_ERROR;

	CommandCost cost(ExpensesType::Construction);
	CommandCost last_error(STR_ERROR_UNDERGROUND_NOTHING_TO_DIG);
	bool had_success = false;
	for (TileIndex t : CreateOrthoDiagonalArea(tile, start_tile, diagonal)) {
		if (!IsTileType(t, TileType::Rock) || (Map::IsStored(t) && IsRockExcavated(t)) || IsBridgeAbove(t) || IsAirTile(t)) continue;
		CommandCost ret = ClearTile_Rock(t, DoCommandFlags{flags}.Reset(DoCommandFlag::Execute));
		if (ret.Failed()) {
			last_error = std::move(ret);
			continue;
		}
		if (flags.Test(DoCommandFlag::Execute)) ClearTile_Rock(t, flags);
		cost.AddCost(ret.GetCost());
		had_success = true;
	}
	return had_success ? cost : last_error;
}

/**
 * From the surface, draw as blue lines what is built on the underground levels below a tile.
 * @param ti The surface tile.
 */
uint8_t GetUndergroundXrayTracks(TileIndex tile)
{
	TrackBits tracks{};
	const int ground = GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE));
	for (uint16_t layer : Map::StoredLayersBelow(tile)) {
		if (GetLayerLevel(layer) >= ground) continue; // In the air: drawn as it is, not as x-ray.
		tracks.Set(GetGhostTracks(TileOnLayer(tile, layer)));
	}
	return tracks.base();
}

void DrawUndergroundXray(const TileInfo *ti)
{
	if (!_underground_xray) return;
	const TrackBits tracks{GetUndergroundXrayTracks(ti->tile)};
	if (tracks.None()) return;
	/* A blue outline that follows the ground marks the tile, so it is not mistaken for a real rail. */
	DrawGroundSprite(SPR_SELECT_TILE + SlopeToSpriteOffset(ti->tileh), PALETTE_SEL_TILE_BLUE);
	if (ti->tileh != SLOPE_FLAT) return;
	const auto &sprites = GetRailTypeInfo(RAILTYPE_RAIL)->base_sprites;
	const std::pair<Track, SpriteID> pieces[] = {
		{Track::X, sprites.single_x}, {Track::Y, sprites.single_y},
		{Track::Upper, sprites.single_n}, {Track::Lower, sprites.single_s},
		{Track::Left, sprites.single_w}, {Track::Right, sprites.single_e},
	};
	for (const auto &[track, sprite] : pieces) {
		if (tracks.Test(track)) DrawGroundSpriteAt(sprite, PALETTE_SEL_TILE_BLUE, 0, 0, 0);
	}
}

/** @copydoc GetTileDescProc */
static void GetTileDesc_Rock(TileIndex tile, TileDesc &td)
{
	td.str = IsRockExcavated(tile) ? STR_LAI_ROCK_DESCRIPTION_EXCAVATED : STR_LAI_ROCK_DESCRIPTION_SOLID;
	if (!IsRockExcavated(tile) && GetRockDeposit(tile) != RockDeposit::None) {
		td.str = STR_LAI_ROCK_DESCRIPTION_DEPOSIT;
		const CargoType cargo = GetRockDepositCargo(GetRockDeposit(tile));
		td.dparam = (IsValidCargoType(cargo) ? CargoSpec::Get(cargo)->name : STR_EMPTY).base();
	}
	td.owner[0] = GetTileOwner(tile);
}

/**
 * The cargo a mineral deposit gives.
 * @param deposit The deposit.
 * @return The cargo, or #INVALID_CARGO when the climate has no bulk cargo.
 */
CargoType GetRockDepositCargo(RockDeposit deposit)
{
	CargoType cargo = GetCargoTypeByLabel(deposit == RockDeposit::Ore ? CT_IRON_ORE : CT_COAL);
	if (IsValidCargoType(cargo)) return cargo;
	/* Other climates: the first, or the second, bulk cargo. */
	int wanted = deposit == RockDeposit::Ore ? 1 : 0;
	CargoType first = INVALID_CARGO;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (!cs->classes.Test(CargoClass::Bulk)) continue;
		if (first == INVALID_CARGO) first = cs->Index();
		if (wanted-- == 0) return cs->Index();
	}
	return first;
}

/** @copydoc TileLoopProc */
static void TileLoop_Rock(TileIndex tile)
{
	/* A mineral deposit is mined by stations of the same level whose catchment reaches it. */
	if (IsRockExcavated(tile)) return;
	const RockDeposit deposit = GetRockDeposit(tile);
	if (deposit == RockDeposit::None) return;
	const CargoType cargo = GetRockDepositCargo(deposit);
	if (!IsValidCargoType(cargo)) return;
	const uint layer = GetTileLayer(tile);
	const TileIndex above = TileOnLayer(tile, MAP_LAYER_SURFACE);
	StationList stations;
	for (Station *st : Station::Iterate()) {
		if (st->spread.IsEmpty() || GetTileLayer(st->xy) != layer) continue;
		if (st->TileIsInCatchment(above)) stations.insert(st);
	}
	if (stations.empty()) return;
	MoveGoodsToStation(cargo, DEPOSIT_PRODUCTION, Source{Source::Invalid, SourceType::Industry}, stations);
}

/**
 * Scatter mineral deposits through the rock of a new map: blobs of coal and ore at random depths.
 */
void GenerateUndergroundDeposits()
{
	if (Map::LayerCount() <= 1) return;
	const uint count = std::max<uint>(4, Map::SizeX() * Map::SizeY() / 4096);
	for (uint i = 0; i < count; i++) {
		const uint x = 4 + RandomRange(Map::SizeX() - 8);
		const uint y = 4 + RandomRange(Map::SizeY() - 8);
		const TileIndex centre = TileXY(x, y);
		const int ground = GetTileZ(centre);
		/* At least two levels of rock above, and not below the deepest level. */
		const int top = std::min(ground - 3, Map::TopLevel());
		const int bottom = Map::BottomLevel();
		if (top < bottom) continue;
		const int level = bottom + static_cast<int>(RandomRange(static_cast<uint32_t>(top - bottom + 1)));
		const uint layer = GetLevelLayer(level);
		const RockDeposit deposit = (i % 2 == 0) ? RockDeposit::Coal : RockDeposit::Ore;
		const int radius = 1 + static_cast<int>(RandomRange(3));
		for (int dx = -radius; dx <= radius; dx++) {
			for (int dy = -radius; dy <= radius; dy++) {
				if (dx * dx + dy * dy > radius * radius + 1) continue;
				const TileIndex surface = TileXY(x + dx, y + dy);
				if (GetTileZ(surface) <= level + 1 || IsTileType(surface, TileType::Water)) continue;
				const TileIndex t = TileOnLayer(surface, layer);
				if (!IsTileType(t, TileType::Rock) || IsRockExcavated(t)) continue;
				SetRockDeposit(t, deposit);
			}
		}
	}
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
