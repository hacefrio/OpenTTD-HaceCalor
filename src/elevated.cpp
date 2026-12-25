/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file elevated.cpp Elevated constructions.
 *
 * The map has a layer for every height level, also for the levels above the ground: there
 * the layer is air. Rails, roads and stations built in the air stand on pillars: from the
 * surface they are drawn above the ground, and ramps lead up to them from flat land.
 */

#include "stdafx.h"
#include "elevated.h"
#include "map_func.h"
#include "tile_map.h"
#include "rock_map.h"
#include "bridge_map.h"
#include "rail_map.h"
#include "road_map.h"
#include "tunnel_map.h"
#include "tunnelbridge_map.h"
#include "station_map.h"
#include "settings_type.h"
#include "economy_func.h"
#include "viewport_func.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "train.h"
#include "roadveh.h"
#include "rail.h"
#include "road.h"
#include "landscape.h"
#include "underground_draw.h"
#include "slope_func.h"
#include "timer/timer_game_tick.h"
#include "table/strings.h"
#include "table/sprites.h"

#include "safeguards.h"

/**
 * Is this tile of an underground layer in the air: at or above the ground at its place?
 * @param tile A tile on any layer.
 * @return True for tiles of a layer above the ground; false on the surface and in the rock.
 */
bool IsAirTile(TileIndex tile)
{
	if (!IsUndergroundTile(tile)) return false;
	return GetLayerLevel(GetTileLayer(tile)) >= GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE));
}

/**
 * Is something built on this tile of a layer? Untouched air or rock is free.
 * @param tile The tile; it does not have to be stored.
 * @return True when there is a construction.
 */
bool IsElevatedTileUsed(TileIndex tile)
{
	if (!Map::IsStored(tile)) return false;
	if (IsTileType(tile, TileType::Void)) return false;
	return !IsTileType(tile, TileType::Rock) || IsBridgeAbove(tile);
}

/**
 * Is this tile an end of a ramp up to an elevated construction?
 * Its upper end is in the air; its lower end is on the surface or also in the air.
 * @param tile The tile.
 * @return True for both ends of such a ramp.
 */
bool IsElevatedRampEnd(TileIndex tile)
{
	if (!IsLayerTunnelTile(tile)) return false;
	if (!IsLayerTunnelLowerEnd(tile)) return IsAirTile(tile);
	return IsAirTile(GetOtherTunnelEnd(tile));
}

/**
 * Can pillars stand on this surface tile? Only on land that is open, or has trees, water, rails or roads.
 * @param surface The surface tile.
 * @return True when pillars may stand there.
 */
static bool CanCarryPillars(TileIndex surface)
{
	if (IsBridgeAbove(surface)) return false;
	switch (GetTileType(surface)) {
		case TileType::Clear:
		case TileType::Trees:
		case TileType::Water:
			return true;
		case TileType::Railway:
			return !IsRailDepot(surface);
		case TileType::Road:
			return !IsRoadDepot(surface);
		case TileType::TunnelBridge:
			return IsTunnel(surface);
		default:
			return false;
	}
}

/**
 * Check whether something can be built on a tile in the air: it must be at least one height
 * level above the highest corner of the ground, not higher than a bridge may be, and its pillars
 * must stand on open land, trees, water, rails or roads.
 * @param tile The tile, on a layer above the ground there.
 * @return Success, or the reason it cannot be built.
 */
CommandCost CheckElevatedSpace(TileIndex tile)
{
	const TileIndex surface = TileOnLayer(tile, MAP_LAYER_SURFACE);
	const int level = GetLayerLevel(GetTileLayer(tile));
	const int top = GetTileMaxZ(surface);
	if (level < top + 1) return CommandCost(STR_ERROR_ELEVATED_TOO_LOW);
	if (level > top + static_cast<int>(_settings_game.construction.max_bridge_height)) return CommandCost(STR_ERROR_ELEVATED_TOO_HIGH);
	if (!CanCarryPillars(surface)) return CommandCost(STR_ERROR_ELEVATED_NOTHING_TO_STAND_ON);
	return CommandCost();
}

/**
 * Price of the pillars of one elevated tile: more for higher ones.
 * @param tile The tile in the air.
 * @return The price.
 */
Money GetElevatedSupportCost(TileIndex tile)
{
	const int height = std::max(1, GetLayerLevel(GetTileLayer(tile)) - GetTileMaxZ(TileOnLayer(tile, MAP_LAYER_SURFACE)));
	return _price[Price::BuildBridge] * height;
}

/**
 * Is there an elevated construction above this surface tile?
 * @param surface The surface tile.
 * @return True when something is built in the air above it.
 */
bool IsElevatedAbove(TileIndex surface)
{
	if (IsUndergroundTile(surface)) return false;
	const int ground = GetTileZ(surface);
	for (uint16_t layer : Map::StoredLayersBelow(surface)) {
		if (GetLayerLevel(layer) < ground) break; // Highest first: the rest is in the rock.
		if (IsElevatedTileUsed(TileOnLayer(surface, layer))) return true;
	}
	return false;
}

/**
 * Check that nothing is built in the air above a surface tile, before putting a building there.
 * @param surface The surface tile.
 * @return Success, or the error.
 */
CommandCost CheckNoElevatedAbove(TileIndex surface)
{
	if (IsElevatedAbove(surface)) return CommandCost(STR_ERROR_ELEVATED_IN_THE_WAY);
	return CommandCost();
}

/**
 * Check that raising the ground of a tile leaves room below the elevated constructions above it.
 * @param surface The surface tile.
 * @param new_max_z The new height of its highest corner.
 * @return Success, or the error.
 */
CommandCost CheckElevatedClearance(TileIndex surface, int new_max_z)
{
	if (IsUndergroundTile(surface)) return CommandCost();
	for (uint16_t layer : Map::StoredLayersBelow(surface)) {
		const int level = GetLayerLevel(layer);
		if (level < GetTileZ(surface)) break;
		if (level < new_max_z + 1 && IsElevatedTileUsed(TileOnLayer(surface, layer))) return CommandCost(STR_ERROR_ELEVATED_IN_THE_WAY);
	}
	return CommandCost();
}

/**
 * How far above the ground the highest elevated construction over a tile is, in pixels; to know whether it can be seen.
 * @param surface The surface tile.
 * @return The height in pixels, 0 when nothing is built above it.
 */
int GetElevatedPixelRise(TileIndex surface)
{
	if (IsUndergroundTile(surface) || !Map::MayHaveLayers(surface)) return 0;
	const int ground = GetTileZ(surface);
	for (uint16_t layer : Map::StoredLayersBelow(surface)) {
		const int level = GetLayerLevel(layer);
		if (level < ground) break;
		if (IsElevatedTileUsed(TileOnLayer(surface, layer))) return (level - ground + 1) * TILE_HEIGHT;
	}
	return 0;
}

/**
 * Which way the pillars under an elevated tile face: along its rail, road or platform.
 * @param tile The tile in the air.
 * @return The axis.
 */
Axis GetElevatedAxis(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::Railway:
			if (IsPlainRail(tile) && GetTrackBits(tile) == TrackBits{Track::Y}) return Axis::Y;
			return Axis::X;
		case TileType::Road:
			if (IsNormalRoad(tile) && GetAllRoadBits(tile) == ROAD_Y) return Axis::Y;
			return Axis::X;
		case TileType::Station:
			return HasStationRail(tile) ? GetRailStationAxis(tile) : Axis::X;
		case TileType::TunnelBridge:
			return DiagDirToAxis(GetTunnelBridgeDirection(tile));
		default:
			return Axis::X;
	}
}

/**
 * How far to move something of a layer, in viewport coordinates, to get to where it is seen from the surface.
 * @param layer The layer it is on.
 * @return The shift to add to its own viewport coordinates.
 */
Point GetSurfaceShift(uint layer)
{
	return RemapCoords(0, -static_cast<int>(layer * Map::SizeY() * TILE_SIZE), GetLayerLevel(layer) * static_cast<int>(TILE_HEIGHT));
}

/**
 * Is what stands on this tile of a layer drawn in the view of the surface?
 * @param tile The tile, on any layer.
 * @return True in the air, and also in the rock while the surface is see-through; false for the surface itself.
 */
bool IsSeenFromSurface(TileIndex tile)
{
	return IsUndergroundTile(tile) && (_underground_see_through || IsAirTile(tile));
}

/** Trains and road vehicles that are not on the surface, for drawing them from there. By number: they may be gone while the game is paused. */
struct LayerVehicle {
	VehicleID id; ///< The vehicle.
	Point pt; ///< About where it is seen, in viewport coordinates: most are out of view, and that can be told without looking at them.
};
static std::vector<LayerVehicle> _layer_vehicles;
static uint64_t _layer_vehicles_tick = UINT64_MAX; ///< Tick the list was made at.

/** Start a new list of the vehicles on the layers. The loop over all vehicles fills it: another one for every frame is slow in a big game. */
void StartLayerVehicles()
{
	_layer_vehicles.clear();
	_layer_vehicles_tick = TimerGameTick::counter;
}

/**
 * Put a train or road vehicle in the list of those on the layers.
 * @param v The vehicle; it is not on the surface.
 */
void AddLayerVehicle(const Vehicle *v)
{
	const uint layer = GetTileLayer(v->tile);
	_layer_vehicles.emplace_back(v->index, RemapCoords(v->x_pos, v->y_pos - static_cast<int>(layer * Map::SizeY() * TILE_SIZE), v->z_pos + GetLayerLevel(layer) * static_cast<int>(TILE_HEIGHT)));
}

/** Collect the vehicles on the layers when the game did not do it in its last tick, for example after loading. */
static void CollectLayerVehicles()
{
	if (_layer_vehicles_tick == TimerGameTick::counter) return;
	StartLayerVehicles();
	for (const Vehicle *v : Vehicle::Iterate()) {
		if ((v->type == VehicleType::Train || v->type == VehicleType::Road) && IsUndergroundTile(v->tile)) AddLayerVehicle(v);
	}
}

/**
 * Draw the vehicles that drive on elevated constructions, seen from the surface.
 * They are on the layer of their height level; shift them onto the surface, at that height.
 * @param dpi Rectangle being drawn.
 */
void ViewportAddElevatedVehicles(DrawPixelInfo *dpi)
{
	CollectLayerVehicles();
	if (_layer_vehicles.empty()) return;
	const int band = static_cast<int>(Map::SizeY() * TILE_SIZE);
	const int margin = 64 * ZOOM_BASE;
	for (const auto &[id, about] : _layer_vehicles) {
		/* Twice the margin, as it may have moved a bit since. */
		if (about.x < dpi->left - 2 * margin || about.x > dpi->left + dpi->width + 2 * margin) continue;
		if (about.y < dpi->top - 2 * margin || about.y > dpi->top + dpi->height + 2 * margin) continue;
		const Vehicle *v = Vehicle::GetIfValid(id);
		if (v == nullptr || (v->type != VehicleType::Train && v->type != VehicleType::Road) || !IsUndergroundTile(v->tile)) continue;
		if (v->vehstatus.Test(VehState::Hidden) || !v->sprite_cache.sprite_seq.IsValid()) continue;
		const uint layer = GetTileLayer(v->tile);
		const int x = v->x_pos;
		const int y = v->y_pos - static_cast<int>(layer) * band;
		const int z = v->z_pos + GetLayerLevel(layer) * static_cast<int>(TILE_HEIGHT);
		const Point pt = RemapCoords(x, y, z);
		if (pt.x < dpi->left - margin || pt.x > dpi->left + dpi->width + margin) continue;
		if (pt.y < dpi->top - margin || pt.y > dpi->top + dpi->height + margin) continue;
		if (!IsSeenFromSurface(v->tile)) continue;

		if (v->sprite_cache.revalidate_before_draw) {
			/* The same as in ViewportAddVehicles(). */
			VehicleSpriteSeq seq;
			v->GetImage(v->direction, EngineImageType::OnMap, &seq);
			if (seq.IsValid() && v->sprite_cache.sprite_seq != seq) {
				v->sprite_cache.sprite_seq = seq;
				v->UpdateBoundingBoxCoordinates(false);
			}
			v->sprite_cache.revalidate_before_draw = false;
		}

		PaletteID pal = PAL_NONE;
		if (v->vehstatus.Test(VehState::DefaultPalette)) pal = v->vehstatus.Test(VehState::Crashed) ? PALETTE_CRASH : GetVehiclePalette(v);
		const bool shadowed = v->vehstatus.Test(VehState::Shadow);
		StartSpriteCombine();
		for (uint i = 0; i < v->sprite_cache.sprite_seq.count; ++i) {
			PaletteID pal2 = v->sprite_cache.sprite_seq.seq[i].pal;
			if (!pal2 || v->vehstatus.Test(VehState::Crashed)) pal2 = pal;
			AddSortableSpriteToDraw(v->sprite_cache.sprite_seq.seq[i].sprite, pal2, x, y, z, v->bounds, shadowed);
		}
		EndSpriteCombine();
	}
}
