/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_stops.cpp Choosing where the common stops of the towns go. */

#include "stdafx.h"
#include "town_stops.h"
#include "town.h"
#include "roadstop_base.h"
#include "station_base.h"
#include "road_map.h"
#include "bridge_map.h"
#include "elevated.h"
#include "landscape.h"
#include "tilearea_spiral.h"
#include "vehicle_func.h"
#include "gameplay.h"
#include "openttd.h"
#include "settings_type.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include <map>

#include "safeguards.h"

/**
 * How many common stops a town should have.
 * @param population The people of the town.
 * @return The number of stops.
 */
uint GetWantedTownStops(uint population)
{
	return std::min(1 + population / TOWN_STOP_POPULATION, TOWN_STOP_MAX);
}

/**
 * Can a common stop be put on a tile? It goes on a straight flat piece of town road that
 * continues at both ends, without a tram, one-way traffic or anything above it.
 * @param tile The tile.
 * @return True when it can.
 */
bool CanTownStopBeBuilt(TileIndex tile)
{
	if (!IsValidTile(tile) || !IsNormalRoadTile(tile) || HasRoadWorks(tile)) return false;
	if (GetRoadTypeRoad(tile) == INVALID_ROADTYPE || GetRoadTypeTram(tile) != INVALID_ROADTYPE) return false;
	if (!IsRoadOwner(tile, RoadTramType::Road, OWNER_TOWN) || GetDisallowedRoadDirections(tile).Any()) return false;
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	if (bits != ROAD_X && bits != ROAD_Y) return false;
	if (GetTileSlope(tile) != SLOPE_FLAT || IsBridgeAbove(tile) || IsElevatedAbove(tile)) return false;
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		if (!bits.Any(DiagDirToRoadBits(d))) continue;
		const TileIndex next = TileAddByDiagDir(tile, d);
		if (!IsValidTile(next) || !GetAnyRoadBits(next, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(d)))) return false;
	}
	return EnsureNoVehicleOnGround(tile).Succeeded();
}

/**
 * Find the place for the lorry stop of a common stop: the closest piece of road beside its bus stop.
 * @param bus_tile Where the bus stop is, or will be.
 * @param st The station, or nullptr when it is not there yet.
 * @return The tile, or INVALID_TILE when there is none.
 */
TileIndex FindTownLorryStopTile(TileIndex bus_tile, const Station *st)
{
	TileIndex best = INVALID_TILE;
	uint best_distance = TOWN_LORRY_STOP_DISTANCE + 1;
	for (TileIndex tile : SpiralTileSequence(bus_tile, 2 * TOWN_LORRY_STOP_DISTANCE + 1)) {
		const uint distance = DistanceManhattan(bus_tile, tile);
		if (tile == bus_tile || distance >= best_distance || !CanTownStopBeBuilt(tile)) continue;
		if (st != nullptr) {
			/* Companies may have made the station big. */
			TileArea area = st->spread;
			area.Add(tile);
			if (area.w > _settings_game.station.station_spread || area.h > _settings_game.station.station_spread) continue;
		}
		best = tile;
		best_distance = distance;
	}
	return best;
}

/**
 * Give a common stop a lorry stop, for mail and other cargo.
 * @param st The common stop.
 * @return True when it has one now.
 */
bool AddTownLorryStop(Station *st)
{
	if (st->truck_stops != nullptr) return true;
	if (st->bus_stops == nullptr) return false;
	const TileIndex tile = FindTownLorryStopTile(st->bus_stops->xy, st);
	return tile != INVALID_TILE && MakeTownLorryStop(st, tile);
}

/**
 * Build one more common stop in a town, as close to its centre as possible.
 * @param t The town.
 * @return True when there was a place for it.
 */
bool BuildTownStop(Town *t)
{
	std::vector<TileIndex> others;
	for (const Station *st : Station::Iterate()) {
		if (st->town_stop && st->IsInUse()) others.push_back(st->xy);
	}
	/* Only in the streets of the town: a bigger town has longer ones. */
	const uint size = std::min<uint>(9 + 2 * (t->cache.population / 500), 41) | 1;
	TileIndex bus_only = INVALID_TILE; ///< The best place without room for lorries.
	for (TileIndex tile : SpiralTileSequence(t->xy, size)) {
		if (!CanTownStopBeBuilt(tile)) continue;
		if (ClosestTownFromTile(tile, UINT_MAX) != t) continue;
		if (std::ranges::any_of(others, [&](TileIndex o) { return DistanceManhattan(o, tile) < TOWN_STOP_DISTANCE; })) continue;
		if (FindTownLorryStopTile(tile, nullptr) == INVALID_TILE) {
			if (bus_only == INVALID_TILE) bus_only = tile;
			continue;
		}
		Station *st = MakeTownStop(t, tile);
		if (st != nullptr) AddTownLorryStop(st);
		return st != nullptr;
	}
	return bus_only != INVALID_TILE && MakeTownStop(t, bus_only) != nullptr;
}

/** Give every town that has too few common stops one more, and a lorry stop to those that have none. */
void BuildTownStops()
{
	if (!_gameplay_options.town_stops || _game_mode == GameMode::Editor) return;
	std::map<TownID, uint> count;
	for (Station *st : Station::Iterate()) {
		if (!st->town_stop || !st->IsInUse()) continue;
		count[st->town->index]++;
		AddTownLorryStop(st);
	}
	for (Town *t : Town::Iterate()) {
		if (count[t->index] < GetWantedTownStops(t->cache.population)) BuildTownStop(t);
	}
}
