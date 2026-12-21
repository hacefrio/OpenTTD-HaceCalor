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
#include "company_base.h"
#include "window_func.h"
#include "economy_func.h"
#include "viewport_func.h"
#include "table/strings.h"

#include "command_func.h"

#include "safeguards.h"

std::map<TileIndex, uint16_t> _track_wear; ///< Trains passed each worn tile since its rail was built or renewed.
std::map<CompanyID, TrackRenewal> _track_renewal; ///< Automatic renewal of each company that changed it.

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

/**
 * What renewing the rail of a tile costs: half the price of new rail when very worn, up to all of it.
 * @param tile The tile, with plain rail.
 * @param wear Trains passed.
 * @return The cost.
 */
static Money GetTrackRenewCost(TileIndex tile, uint16_t wear)
{
	return _price[Price::BuildRail] * GetTrackBits(tile).Count() * std::min<uint>(wear, TRACK_WEAR_VERY_WORN * 2) / (TRACK_WEAR_VERY_WORN * 2);
}

/** The rail of a company worn at least a percentage, the most worn first. */
static std::vector<std::pair<TileIndex, uint16_t>> FindTrackToRenew(CompanyID company, uint8_t percent)
{
	std::vector<std::pair<TileIndex, uint16_t>> found;
	for (const auto &[tile, wear] : _track_wear) {
		if (wear * 100u / TRACK_WEAR_VERY_WORN < percent || !IsPlainRailTile(tile) || GetTileOwner(tile) != company) continue;
		found.emplace_back(tile, wear);
	}
	/* By tile for equal wear, so every client of a network game agrees. */
	std::ranges::sort(found, [](const auto &a, const auto &b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
	return found;
}

/** The rail of a tile is new again. */
static void RenewTile(TileIndex tile)
{
	_track_wear.erase(tile);
	MarkTileDirtyByTile(tile);
}

/**
 * The settings of the automatic renewal of a company.
 * @param company The company.
 * @return The settings; the defaults, turned off, when it never changed them.
 */
TrackRenewal GetTrackRenewal(CompanyID company)
{
	auto it = _track_renewal.find(company);
	return it == _track_renewal.end() ? TrackRenewal{} : it->second;
}

/**
 * Add up the wear of the rail of a company.
 * @param company The company.
 * @param percent Rail this worn is due to be renewed.
 * @return The totals.
 */
TrackWearSummary GetTrackWearSummary(CompanyID company, uint8_t percent)
{
	TrackWearSummary s;
	uint16_t most = 0;
	for (const auto &[tile, wear] : _track_wear) {
		if (wear == 0 || !IsPlainRailTile(tile) || GetTileOwner(tile) != company) continue;
		s.tiles++;
		if (wear >= TRACK_WEAR_WORN) s.worn++;
		if (wear >= TRACK_WEAR_VERY_WORN) s.very_worn++;
		if (wear * 100u / TRACK_WEAR_VERY_WORN >= percent) {
			s.due++;
			s.due_cost += GetTrackRenewCost(tile, wear);
		}
		if (wear > most) {
			most = wear;
			s.worst = tile;
		}
	}
	return s;
}

/** Once a month: forget the wear of tiles without rail, and renew the rail of companies that want so. */
void TrackWearMonthlyLoop()
{
	std::erase_if(_track_wear, [](const auto &entry) { return !IsPlainRailTile(entry.first); });
	std::erase_if(_track_renewal, [](const auto &entry) { return !Company::IsValidID(entry.first); });

	for (auto &[company, renewal] : _track_renewal) {
		renewal.spent_last_month = 0;
		renewal.renewed_last_month = 0;
		if (!renewal.enabled || !_gameplay_options.track_wear) continue;
		/* Within the budget, and never with money the company does not have. */
		const Money limit = std::min<Money>(renewal.budget, Company::Get(company)->money);
		for (const auto &[tile, wear] : FindTrackToRenew(company, renewal.percent)) {
			const Money cost = GetTrackRenewCost(tile, wear);
			if (renewal.spent_last_month + cost > limit) break;
			renewal.spent_last_month += cost;
			renewal.renewed_last_month++;
			RenewTile(tile);
		}
		if (renewal.spent_last_month > 0) SubtractMoneyFromCompany(company, CommandCost(ExpensesType::Construction, renewal.spent_last_month));
	}
	InvalidateWindowClassesData(WindowClass::TrackMaintenance);
}

/**
 * Renew all rail of the company that is worn enough.
 * @param flags Operation to perform.
 * @param percent Renew rail worn at least this much.
 * @return The cost of this operation or an error.
 */
CommandCost CmdRenewAllTrack(DoCommandFlags flags, uint8_t percent)
{
	if (percent < TRACK_RENEWAL_MIN_PERCENT || percent > TRACK_RENEWAL_MAX_PERCENT) return CMD_ERROR;
	const auto due = FindTrackToRenew(_current_company, percent);
	if (due.empty()) return CommandCost(STR_ERROR_NOTHING_TO_RENEW);
	CommandCost cost(ExpensesType::Construction);
	for (const auto &[tile, wear] : due) cost.AddCost(GetTrackRenewCost(tile, wear));
	if (flags.Test(DoCommandFlag::Execute)) {
		for (const auto &[tile, wear] : due) RenewTile(tile);
		InvalidateWindowClassesData(WindowClass::TrackMaintenance);
	}
	return cost;
}

/**
 * Change the automatic renewal of worn rail of the company.
 * @param flags Operation to perform.
 * @param enabled Renew each month or not.
 * @param percent Renew rail worn at least this much.
 * @param budget Most money to spend in a month.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetTrackRenewal(DoCommandFlags flags, bool enabled, uint8_t percent, Money budget)
{
	if (!Company::IsValidID(_current_company)) return CMD_ERROR;
	if (percent < TRACK_RENEWAL_MIN_PERCENT || percent > TRACK_RENEWAL_MAX_PERCENT || budget < 0) return CMD_ERROR;
	if (flags.Test(DoCommandFlag::Execute)) {
		TrackRenewal &r = _track_renewal[_current_company];
		r.enabled = enabled;
		r.percent = percent;
		r.budget = budget;
		InvalidateWindowClassesData(WindowClass::TrackMaintenance);
	}
	return CommandCost();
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
		cost.AddCost(GetTrackRenewCost(t, it->second));
		renewed.push_back(t);
	}
	if (renewed.empty()) return CommandCost(STR_ERROR_NOTHING_TO_RENEW);

	if (flags.Test(DoCommandFlag::Execute)) {
		for (TileIndex t : renewed) RenewTile(t);
		InvalidateWindowClassesData(WindowClass::TrackMaintenance);
	}
	return cost;
}
