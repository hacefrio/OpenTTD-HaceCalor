/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file underground_draw.cpp Drawing of rock, tunnels, metro stations and viaducts.
 *
 * The graphics are in underground.grf, made by media/baseset/underground/make_sprites.py.
 * All of them hang on the northern corner of their tile.
 */

#include "stdafx.h"
#include "underground_draw.h"
#include "rock_map.h"
#include "elevated.h"
#include "landscape.h"
#include "slope_func.h"
#include "viewport_func.h"
#include "tilehighlight_func.h"
#include "transparency.h"
#include "company_base.h"
#include "rail_map.h"
#include "road_map.h"
#include "station_base.h"
#include "station_map.h"
#include "cargotype.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "tunnel_map.h"
#include "tunnelbridge_map.h"
#include "newgrf_railtype.h"
#include "pbs.h"
#include "settings_type.h"
#include "vehicle_base.h"
#include "zoom_func.h"

#include "table/sprites.h"

#include <map>

#include "safeguards.h"

bool _underground_see_through = false;
bool _drawing_faded_surface = false;

static constexpr int WALL_HEIGHT = 13; ///< Height of the rock behind a tunnel, in pixels.
static constexpr int DECK_THICKNESS = 5; ///< Thickness of the deck of a viaduct, in pixels.

/**
 * What the rock is like at the depth of a tile.
 * @param tile The underground tile.
 * @return 0 for earth, 1 for rock, 2 for deep stone.
 */
static uint GetRockStratum(TileIndex tile)
{
	const int depth = GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE)) - GetLayerLevel(GetTileLayer(tile));
	return depth <= 3 ? 0 : depth <= 8 ? 1 : 2;
}

/**
 * How much light falls on solid rock: tunnels are lit, stations more, and the rest is dark.
 * @param tile The underground tile.
 * @return 0 for dark to 3 for bright.
 */
static uint GetRockLight(TileIndex tile)
{
	static constexpr int REACH = 2; ///< Tiles that the light reaches.
	if (_cur_dpi->zoom > ZoomLevel::Out2x) return 1;
	const int x = TileX(tile);
	const int y = TileLayerY(tile);
	/* What is built is stored in large blocks; most rock is far from any of them. */
	auto stored = [&](int dx, int dy) {
		const int nx = Clamp<int>(x + dx, 0, Map::MaxX());
		const int ny = Clamp<int>(y + dy, 0, Map::MaxY());
		return Map::IsStored(TileAddXY(tile, nx - x, ny - y));
	};
	if (!stored(-REACH, -REACH) && !stored(REACH, -REACH) && !stored(-REACH, REACH) && !stored(REACH, REACH)) return 0;

	uint light = 0;
	for (int dy = -REACH; dy <= REACH; dy++) {
		for (int dx = -REACH; dx <= REACH; dx++) {
			if (!IsInsideMM(x + dx, 1, Map::MaxX()) || !IsInsideMM(y + dy, 1, Map::MaxY())) continue;
			const TileIndex t = TileAddXY(tile, dx, dy);
			if (!Map::IsStored(t) || IsTileType(t, TileType::Void)) continue;
			if (IsTileType(t, TileType::Rock)) continue;
			const uint near = REACH + 1 - std::max(abs(dx), abs(dy));
			light = std::max(light, IsTileType(t, TileType::Station) ? near + 1 : near);
		}
	}
	return std::min(light, 3U);
}

/**
 * Draw solid rock: by depth, lit by what is near, and striped below what is built on the surface.
 * @param ti The tile.
 */
void DrawSolidRock(const TileInfo *ti)
{
	uint light = GetRockLight(ti->tile);
	if (IsUndergroundBuildToolActive()) light = std::max(light, 1U); // Working light.
	DrawGroundSprite(SPR_UG_ROCK + GetRockStratum(ti->tile) * 4 + light, PAL_NONE);

	switch (GetTileType(TileOnLayer(ti->tile, MAP_LAYER_SURFACE))) {
		case TileType::House:
		case TileType::Industry:
		case TileType::Object:
		case TileType::Road:
		case TileType::Railway:
		case TileType::Station:
		case TileType::TunnelBridge:
			DrawGroundSprite(SPR_UG_FOOTPRINT | (1U << PALETTE_MODIFIER_TRANSPARENT), PALETTE_TO_TRANSPARENT);
			break;
		default: break;
	}

	if (!Map::IsStored(ti->tile) || !IsTileType(ti->tile, TileType::Rock)) return;
	switch (GetRockDeposit(ti->tile)) {
		case RockDeposit::Coal: DrawGroundSprite(SPR_UG_DEPOSIT_COAL, PAL_NONE); break;
		case RockDeposit::Ore: DrawGroundSprite(SPR_UG_DEPOSIT_ORE, PAL_NONE); break;
		default: break;
	}
}

/**
 * What a construction in the air is made of: the choice of the company that owns it.
 * @param tile The tile.
 * @return The number of the style.
 */
static uint GetViaductStyle(TileIndex tile)
{
	const Company *c = Company::GetIfValid(GetTileOwner(tile));
	return c == nullptr ? 0 : std::min<uint>(c->settings.viaduct_style, to_underlying(ViaductStyle::End) - 1);
}

/**
 * Which half of a tile in the air has a deck, when there is only one diagonal rail.
 * @param tile The tile.
 * @return The rail, or Invalid when the whole tile has one.
 */
static Track GetHalfDeckTrack(TileIndex tile)
{
	if (!IsTileType(tile, TileType::Railway) || !IsPlainRail(tile)) return Track::Invalid;
	const TrackBits bits = GetTrackBits(tile);
	for (Track track : {Track::Upper, Track::Lower, Track::Left, Track::Right}) {
		if (bits == TrackBits{track}) return track;
	}
	return Track::Invalid;
}

/**
 * Does the deck of a tile in the air reach one of its sides?
 * @param tile The tile.
 * @param dir The side.
 * @return True when it does.
 */
static bool DeckReaches(TileIndex tile, DiagDirection dir)
{
	switch (GetHalfDeckTrack(tile)) {
		case Track::Upper: return dir == DiagDirection::NE || dir == DiagDirection::NW;
		case Track::Lower: return dir == DiagDirection::SE || dir == DiagDirection::SW;
		case Track::Left: return dir == DiagDirection::NW || dir == DiagDirection::SW;
		case Track::Right: return dir == DiagDirection::NE || dir == DiagDirection::SE;
		default: return true;
	}
}

/**
 * Draw what a construction underground or in the air stands on: dug out rock, or the deck of a viaduct.
 * @param ti The tile.
 */
void DrawConstructionFloor(const TileInfo *ti)
{
	if (IsAirTile(ti->tile)) {
		const uint style = GetViaductStyle(ti->tile);
		const Track half = GetHalfDeckTrack(ti->tile);
		if (half == Track::Invalid) {
			DrawGroundSprite(SPR_UG_DECK + style, PAL_NONE);
		} else {
			if (_view_layer != MAP_LAYER_SURFACE) DrawBelowAirTile(ti->tile);
			DrawGroundSprite(SPR_UG_DECK_HALF + style * 4 + to_underlying(half) - to_underlying(Track::Upper), PAL_NONE);
		}
	} else {
		DrawGroundSprite(SPR_UG_CAVERN + GetRockStratum(ti->tile), PAL_NONE);
	}
}

/**
 * Does solid rock border the underground tile on this side?
 * @param tile The underground tile.
 * @param dir The side.
 * @return True when the rock begins there.
 */
static bool HasUndergroundWall(TileIndex tile, DiagDirection dir)
{
	const TileIndex n = TileAddByDiagDir(tile, dir);
	if (!Map::IsStored(n)) return true; // Untouched rock.
	if (IsTileType(n, TileType::Void)) return true;
	return IsTileType(n, TileType::Rock) && !IsRockExcavated(n);
}

/** Where the things at the sides of a tile stand, by side; the sprites hang on the northern corner. */
static constexpr DiagDirectionIndexArray<SpriteBounds> _side_bounds{{{
	{{0, 0, 0}, {1, TILE_SIZE, WALL_HEIGHT}, {0, 0, 0}}, // NE
	{{0, TILE_SIZE - 1, 0}, {TILE_SIZE, 1, 3}, {0, 1 - static_cast<int>(TILE_SIZE), 0}}, // SE
	{{TILE_SIZE - 1, 0, 0}, {1, TILE_SIZE, 3}, {1 - static_cast<int>(TILE_SIZE), 0, 0}}, // SW
	{{0, 0, 0}, {TILE_SIZE, 1, WALL_HEIGHT}, {0, 0, 0}}, // NW
}}};

/** Sprites at the sides of a tile, by side: the rock around a tunnel. */
static constexpr DiagDirectionIndexArray<SpriteID> _wall_sprites{{{SPR_UG_WALL_NE, SPR_UG_LIP_SE, SPR_UG_LIP_SW, SPR_UG_WALL_NW}}};
/** Sprites at the sides of a tile, by side: the edge of a viaduct. */
static constexpr DiagDirectionIndexArray<SpriteID> _edge_sprites{{{SPR_UG_EDGE_NE, SPR_UG_EDGE_SE, SPR_UG_EDGE_SW, SPR_UG_EDGE_NW}}};

/**
 * Draw the edge of the deck at one side of a tile.
 * @param ti The tile, in the air.
 * @param dir The side.
 */
static void DrawDeckEdge(const TileInfo *ti, DiagDirection dir)
{
	AddSortableSpriteToDraw(_edge_sprites[dir] + GetViaductStyle(ti->tile), PAL_NONE, *ti, _side_bounds[dir]);
}

/**
 * Is there a metro station with its own wall on this tile?
 * @param tile The tile.
 * @return True for the platforms that DrawMetroStation() draws.
 */
static bool IsMetroStationTile(TileIndex tile)
{
	return IsTileType(tile, TileType::Station) && IsRailStation(tile) && !IsCustomStationSpecIndex(tile);
}

/**
 * Draw the sides of a tile that was dug out, or of the deck of a viaduct.
 * @param ti The tile; nothing is drawn on the surface.
 */
void DrawUndergroundWalls(const TileInfo *ti)
{
	if (!IsUndergroundTile(ti->tile)) return;

	if (IsAirTile(ti->tile)) {
		for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
			if (!DeckReaches(ti->tile, dir)) continue;
			const TileIndex next = TileAddByDiagDir(ti->tile, dir);
			if (!IsElevatedTileUsed(next) || !DeckReaches(next, ReverseDiagDir(dir))) DrawDeckEdge(ti, dir);
		}
		return;
	}

	const uint stratum = GetRockStratum(ti->tile);
	const bool lamps = !IsTileType(ti->tile, TileType::Rock) && (TileX(ti->tile) + TileLayerY(ti->tile)) % 4 == 0;
	for (DiagDirection dir = DiagDirection::Begin; dir < DiagDirection::End; dir++) {
		if (!HasUndergroundWall(ti->tile, dir)) continue;
		const bool back = dir == DiagDirection::NE || dir == DiagDirection::NW;
		/* The platform at the back of a metro station has a tiled wall. */
		if (back && IsMetroStationTile(ti->tile) && DiagDirToAxis(dir) != GetRailStationAxis(ti->tile)) continue;
		AddSortableSpriteToDraw(_wall_sprites[dir] + stratum, PAL_NONE, *ti, _side_bounds[dir]);
		if (back && lamps) AddSortableSpriteToDraw(dir == DiagDirection::NE ? SPR_UG_LAMP_NE : SPR_UG_LAMP_NW, PAL_NONE, *ti, _side_bounds[dir]);
	}
}

/**
 * Draw one straight piece of rail without ground below it.
 * @param rti The rail type.
 * @param tile The tile.
 * @param axis Its direction.
 * @param rising The side where it goes up one level, or Invalid when it is flat.
 * @param reserved Draw it as reserved by a train, over the normal one.
 */
static void DrawBareRail(const RailTypeInfo *rti, TileIndex tile, Axis axis, DiagDirection rising, bool reserved)
{
	const PaletteID pal = reserved ? PALETTE_CRASH : PAL_NONE;
	if (rti->UsesOverlay()) {
		const SpriteID base = GetCustomRailSprite(rti, tile, reserved ? RailSpriteType::Overlay : RailSpriteType::Ground);
		if (rising != DiagDirection::Invalid) {
			DrawGroundSprite(base + RailTrackOffset::SlopeNE + to_underlying(rising), pal);
		} else {
			DrawGroundSprite(base + (axis == Axis::X ? RailTrackOffset::X : RailTrackOffset::Y), pal);
		}
	} else if (rising != DiagDirection::Invalid) {
		DrawGroundSprite(rti->base_sprites.single_sloped + to_underlying(rising), pal);
	} else {
		DrawGroundSprite(axis == Axis::X ? rti->base_sprites.single_x : rti->base_sprites.single_y, pal);
	}
}

/**
 * Should reserved rails be shown?
 * @return True when the player chose so.
 */
static bool ShowReservations()
{
	return _game_mode != GameMode::Menu && _settings_client.gui.show_track_reservation;
}

/** How full the platforms of the metro stations are drawn: 0 for empty, to 4. */
static std::map<StationID, uint> _metro_crowds;

/**
 * How full a station in the rock is, from the passengers waiting on each tile of its platforms.
 * @param st The station.
 * @return 0 for empty, to 4.
 */
static uint CountMetroCrowd(const Station *st)
{
	uint waiting = 0;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) waiting += st->goods[cs->Index()].AvailableCount();
	}
	if (waiting == 0) return 0;
	uint tiles = 0;
	for (TileIndex t : st->train_station) {
		if (st->TileBelongsToRailStation(t)) tiles++;
	}
	const uint each = waiting / std::max(1U, tiles);
	return each < 5 ? 1 : each < 15 ? 2 : each < 35 ? 3 : 4;
}

/** Look now and then whether the platforms got fuller or emptier, and draw those again. */
static const IntervalTimer<TimerWindow> _metro_crowd_interval(std::chrono::seconds(1), [](auto) {
	if (_game_mode != GameMode::Normal) {
		_metro_crowds.clear();
		return;
	}
	std::erase_if(_metro_crowds, [](const auto &p) { return !Station::IsValidID(p.first); });
	/* Only the stations that were drawn are here. */
	for (auto &[id, crowd] : _metro_crowds) {
		const Station *st = Station::Get(id);
		const uint now = CountMetroCrowd(st);
		if (now == crowd) continue;
		crowd = now;
		for (TileIndex t : st->train_station) {
			if (st->TileBelongsToRailStation(t)) MarkTileDirtyByTile(t);
		}
	}
});

/**
 * Draw a rail station in the rock: platforms with a tiled wall at the back, stairs, benches and columns.
 * @param ti The tile.
 * @param rti Its rail type.
 * @param palette The colours of the company.
 */
void DrawMetroStation(const TileInfo *ti, const RailTypeInfo *rti, PaletteID palette)
{
	const Axis axis = GetRailStationAxis(ti->tile);
	DrawConstructionFloor(ti);
	DrawBareRail(rti, ti->tile, axis, DiagDirection::Invalid, false);
	if (ShowReservations() && HasStationReservation(ti->tile)) DrawBareRail(rti, ti->tile, axis, DiagDirection::Invalid, true);

	/* The people are always there, also when the platforms are transparent. */
	auto [crowd, added] = _metro_crowds.try_emplace(GetStationIndex(ti->tile));
	if (added) crowd->second = CountMetroCrowd(Station::GetByTile(ti->tile));
	if (crowd->second > 0) {
		const SpriteID people = SPR_UG_METRO_CROWD + (crowd->second - 1) * 4 + (axis == Axis::X ? 0 : 2);
		if (axis == Axis::X) {
			AddSortableSpriteToDraw(people, PAL_NONE, *ti, {{0, 0, 8}, {TILE_SIZE, 4, 6}, {0, 0, -8}});
			AddSortableSpriteToDraw(people + 1, PAL_NONE, *ti, {{0, 12, 8}, {TILE_SIZE, 4, 6}, {0, -12, -8}});
		} else {
			AddSortableSpriteToDraw(people, PAL_NONE, *ti, {{0, 0, 8}, {4, TILE_SIZE, 6}, {0, 0, -8}});
			AddSortableSpriteToDraw(people + 1, PAL_NONE, *ti, {{12, 0, 8}, {4, TILE_SIZE, 6}, {-12, 0, -8}});
		}
	}

	if (IsInvisibilitySet(TransparencyOption::Buildings)) return;
	const bool transparent = IsTransparencySet(TransparencyOption::Buildings);

	/* Between two tracks the platform has no wall, to see both. */
	const bool wall = HasUndergroundWall(ti->tile, axis == Axis::X ? DiagDirection::NW : DiagDirection::NE);
	const bool stairs = GetStationGfx(ti->tile) / 2 == 1;
	const uint back = !wall ? 3 : stairs ? 1 : 0;
	const SpriteID base = SPR_UG_METRO + (axis == Axis::X ? 0 : 4);
	const uint8_t height = wall ? 14 : 4;
	if (axis == Axis::X) {
		AddSortableSpriteToDraw(base + back, palette, *ti, {{0, 0, 0}, {TILE_SIZE, 4, height}, {0, 0, 0}}, transparent);
		AddSortableSpriteToDraw(base + 2, palette, *ti, {{0, 12, 0}, {TILE_SIZE, 4, 14}, {0, -12, 0}}, transparent);
	} else {
		AddSortableSpriteToDraw(base + back, palette, *ti, {{0, 0, 0}, {4, TILE_SIZE, height}, {0, 0, 0}}, transparent);
		AddSortableSpriteToDraw(base + 2, palette, *ti, {{12, 0, 0}, {4, TILE_SIZE, 14}, {-12, 0, 0}}, transparent);
	}
}

/**
 * Height of the lowest construction in the air over a surface tile.
 * @param surface The surface tile.
 * @return How many levels it is above the ground, or 0 when there is none.
 */
static int GetLowestElevated(TileIndex surface)
{
	if (!Map::MayHaveLayers(surface)) return 0;
	const int ground = GetTileMaxZ(surface);
	int height = 0;
	for (uint16_t layer : Map::StoredLayersBelow(surface)) {
		if (GetLayerLevel(layer) < ground) break; // Highest first.
		if (IsElevatedTileUsed(TileOnLayer(surface, layer))) height = GetLayerLevel(layer) - ground;
	}
	return height;
}

/**
 * Draw on the ground the shadow of what is built in the air: the higher it is, the further to the SE it falls.
 * It never leaves this tile, so look for what is above the tiles to the NW.
 * @param ground The surface tile.
 */
void DrawElevatedShadow(const TileInfo *ground)
{
	if (IsHalftileSlope(ground->tileh)) return;
	enum : uint { Whole, HalfSE, HalfNW, None };
	uint shape = None;
	const uint y = TileLayerY(ground->tile);
	if (GetLowestElevated(ground->tile) == 1) shape = HalfSE;
	if (y > 1) {
		const int height = GetLowestElevated(TileAddXY(ground->tile, 0, -1));
		if (height == 1) shape = shape == HalfSE ? Whole : HalfNW;
		if (height >= 2 && height <= 4) shape = Whole;
	}
	if (y > 2 && GetLowestElevated(TileAddXY(ground->tile, 0, -2)) > 4) shape = Whole;
	if (shape == None) return;
	DrawGroundSprite((SPR_UG_SHADOW + SlopeToSpriteOffset(ground->tileh) * 3 + shape) | (1U << PALETTE_MODIFIER_TRANSPARENT), PALETTE_TO_TRANSPARENT);
}

/**
 * Draw the pillars under a construction in the air: two at one end of every tile.
 * @param ground The surface tile below it.
 * @param tile The tile in the air.
 * @param deck_z Height of the construction, in pixels.
 */
void DrawElevatedPillars(const TileInfo *ground, TileIndex tile, int deck_z)
{
	if (IsInvisibilitySet(TransparencyOption::Bridges)) return;
	const bool transparent = IsTransparencySet(TransparencyOption::Bridges);
	const SpriteID base = SPR_UG_PILLAR + GetViaductStyle(tile) * TILE_HEIGHT;
	const bool along_x = GetElevatedAxis(tile) == Axis::X;
	for (int side : {1, 11}) {
		const int x = along_x ? 0 : side;
		const int y = along_x ? side : 0;
		int z = ground->z + GetPartialPixelZ(x + 2, y + 2, ground->tileh);
		for (int left = deck_z - DECK_THICKNESS - z; left > 0;) {
			const int piece = left % TILE_HEIGHT == 0 ? TILE_HEIGHT : left % TILE_HEIGHT;
			AddSortableSpriteToDraw(base + piece - 1, PAL_NONE, ground->x, ground->y, z, {{static_cast<int8_t>(x), static_cast<int8_t>(y), 0}, {4, 4, static_cast<uint8_t>(piece)}, {}}, transparent);
			z += piece;
			left -= piece;
		}
	}
}

/**
 * Draw a ramp up to an elevated construction: the lower end climbs one height level,
 * the upper end is a flat piece of rail or road in the air.
 * @param ti The tile to draw; for the upper end, its height is that of its level.
 */
void DrawElevatedRamp(const TileInfo *ti)
{
	const TileIndex tile = ti->tile;
	const bool lower = IsLayerTunnelLowerEnd(tile);
	const DiagDirection dir = GetTunnelBridgeDirection(tile); // Into the ramp.
	const Axis axis = DiagDirToAxis(dir);
	const uint style = GetViaductStyle(tile);
	/* The sprites of ramps are in the order of the directions, for every style. */
	const uint ramp = style * 4 + to_underlying(dir);

	if (lower) {
		DrawGroundSprite(IsUndergroundTile(tile) ? SPR_UG_DECK + style : SPR_FLAT_BARE_LAND, PAL_NONE);
		DrawGroundSprite(SPR_UG_RAMP + ramp, PAL_NONE);
	} else {
		DrawConstructionFloor(ti);
	}

	if (GetTunnelBridgeTransportType(tile) == TransportType::Road) {
		/* Paved road, before the ones with grass. */
		static constexpr DiagDirectionIndexArray<uint> sloped{{{11, 12, 13, 14}}}; // NE, SE, SW, NW
		DrawGroundSprite(SPR_ROAD_Y - NUM_SLOPES + (lower ? sloped[dir] : (axis == Axis::X ? 1 : 0)), PAL_NONE);
	} else {
		const RailTypeInfo *rti = GetRailTypeInfo(GetRailType(tile));
		const DiagDirection rising = lower ? dir : DiagDirection::Invalid;
		DrawBareRail(rti, tile, axis, rising, false);
		if (ShowReservations() && HasTunnelBridgeReservation(tile)) DrawBareRail(rti, tile, axis, rising, true);
	}

	if (lower) {
		static constexpr SpriteBounds front_x{{0, TILE_SIZE - 1, 0}, {TILE_SIZE, 1, TILE_HEIGHT}, {0, 1 - static_cast<int>(TILE_SIZE), 0}};
		static constexpr SpriteBounds front_y{{TILE_SIZE - 1, 0, 0}, {1, TILE_SIZE, TILE_HEIGHT}, {1 - static_cast<int>(TILE_SIZE), 0, 0}};
		AddSortableSpriteToDraw(SPR_UG_RAMP_FRONT + ramp, PAL_NONE, *ti, axis == Axis::X ? front_x : front_y);
	} else {
		DrawDeckEdge(ti, axis == Axis::X ? DiagDirection::NW : DiagDirection::NE);
		DrawDeckEdge(ti, axis == Axis::X ? DiagDirection::SE : DiagDirection::SW);
	}
}

/**
 * Draw the light of a train or road vehicle on the ground before it, when it is in the rock.
 * @param v The vehicle.
 */
void DrawHeadlight(const Vehicle *v)
{
	if (_cur_dpi->zoom > ZoomLevel::Out2x) return;
	if (!v->IsMovingFront() || v->vehstatus.Test(VehState::Crashed)) return;
	if (!IsUndergroundTile(v->tile) || IsAirTile(v->tile)) return;
	const SpriteID beam = (SPR_UG_BEAM + to_underlying(v->GetMovingDirection())) | (1U << PALETTE_MODIFIER_TRANSPARENT);
	AddSortableSpriteToDraw(beam, PALETTE_UG_LIGHT, v->x_pos, v->y_pos, v->z_pos, {{}, {1, 1, 1}, {}});
}
