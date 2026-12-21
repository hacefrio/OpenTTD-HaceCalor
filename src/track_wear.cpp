/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file track_wear.cpp Rail wears out with every train passing; worn rail slows trains down until it is renewed.
 */

#include "stdafx.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "map_func.h"
#include "rail_map.h"
#include "company_func.h"
#include "economy_func.h"
#include "viewport_func.h"
#include "table/strings.h"

#include "command_func.h"

#include "safeguards.h"

std::map<TileIndex, uint16_t> _track_wear; ///< Trains passed each worn tile since its rail was built or renewed.

/**
 * A train entered a tile: the rail wears a bit.
 * @param tile The tile.
 */
void NoteTrackPass(TileIndex tile)
{
	if (!_gameplay_options.track_wear || !IsPlainRailTile(tile)) return;
	uint16_t &wear = _track_wear[tile];
	if (wear < UINT16_MAX) wear++;
	if (wear == TRACK_WEAR_WORN || wear == TRACK_WEAR_VERY_WORN) MarkTileDirtyByTile(tile);
}

/**
 * How fast trains may go on a tile, because of the wear of its rail.
 * @param tile The tile.
 * @return Percent of the speed they could go.
 */
uint GetTrackWearSpeedPercent(TileIndex tile)
{
	if (!_gameplay_options.track_wear || _track_wear.empty()) return 100;
	auto it = _track_wear.find(tile);
	if (it == _track_wear.end()) return 100;
	if (it->second >= TRACK_WEAR_VERY_WORN) return 50;
	if (it->second >= TRACK_WEAR_WORN) return 75;
	return 100;
}

/**
 * How worn the rail of a tile is.
 * @param tile The tile.
 * @return 0 for new rail, 100 or more for very worn rail.
 */
uint GetTrackWearPercent(TileIndex tile)
{
	auto it = _track_wear.find(tile);
	if (it == _track_wear.end()) return 0;
	return it->second * 100u / TRACK_WEAR_VERY_WORN;
}

/**
 * How many tiles of rail of a company are worn.
 * @param company The company.
 * @param[out] worst When not nullptr, the most worn of them.
 * @return The number of worn tiles.
 */
uint CountWornTracks(CompanyID company, TileIndex *worst)
{
	uint count = 0;
	uint16_t most = 0;
	for (const auto &[tile, wear] : _track_wear) {
		if (wear < TRACK_WEAR_WORN || !IsPlainRailTile(tile) || GetTileOwner(tile) != company) continue;
		count++;
		if (wear > most) {
			most = wear;
			if (worst != nullptr) *worst = tile;
		}
	}
	return count;
}

/** Once a month: forget the wear of tiles without rail. */
void TrackWearMonthlyLoop()
{
	std::erase_if(_track_wear, [](const auto &entry) { return !IsPlainRailTile(entry.first); });
}

/**
 * Renew the worn rail of an area: trains go at full speed on it again.
 * @param flags Operation to perform.
 * @param tile One corner of the area.
 * @param start_tile The other corner, on the same level.
 * @return The cost of this operation or an error.
 */
CommandCost CmdRenewTrack(DoCommandFlags flags, TileIndex tile, TileIndex start_tile)
{
	if (tile >= Map::TotalSize() || start_tile >= Map::TotalSize() || GetTileLayer(tile) != GetTileLayer(start_tile)) return CMD_ERROR;
	const uint layer = GetTileLayer(tile);
	const TileIndex a = TileOnLayer(tile, MAP_LAYER_SURFACE);
	const TileIndex b = TileOnLayer(start_tile, MAP_LAYER_SURFACE);
	const uint x0 = std::min(TileX(a), TileX(b)), x1 = std::max(TileX(a), TileX(b));
	const uint y0 = std::min(TileY(a), TileY(b)), y1 = std::max(TileY(a), TileY(b));

	CommandCost cost(ExpensesType::Construction);
	std::vector<TileIndex> renewed;
	for (auto it = _track_wear.lower_bound(TileOnLayer(TileXY(x0, y0), layer)); it != _track_wear.end(); ++it) {
		const TileIndex t = it->first;
		if (GetTileLayer(t) != layer) break;
		const TileIndex s = TileOnLayer(t, MAP_LAYER_SURFACE);
		if (TileY(s) > y1) break;
		if (TileX(s) < x0 || TileX(s) > x1 || TileY(s) < y0) continue;
		if (it->second == 0 || !IsPlainRailTile(t) || GetTileOwner(t) != _current_company) continue;
		/* Half the price of new rail, more for very worn rail. */
		const uint tracks = GetTrackBits(t).Count();
		cost.AddCost(_price[Price::BuildRail] * tracks * std::min<uint>(it->second, TRACK_WEAR_VERY_WORN * 2) / (TRACK_WEAR_VERY_WORN * 2));
		renewed.push_back(t);
	}
	if (renewed.empty()) return CommandCost(STR_ERROR_NOTHING_TO_RENEW);

	if (flags.Test(DoCommandFlag::Execute)) {
		for (TileIndex t : renewed) {
			_track_wear.erase(t);
			MarkTileDirtyByTile(t);
		}
	}
	return cost;
}
