/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_economy.cpp Gameplay of the underground: deep stations, maintenance, leaks and towns asking for a metro. */

#include "stdafx.h"
#include "underground_economy.h"
#include "cargotype.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "core/random_func.hpp"
#include "economy_func.h"
#include "map_func.h"
#include "news_func.h"
#include "roadstop_base.h"
#include "rock_map.h"
#include "station_base.h"
#include "station_cmd.h"
#include "strings_func.h"
#include "tile_map.h"
#include "town.h"
#include "window_func.h"
#include "widgets/station_widget.h"
#include "table/strings.h"

#include "safeguards.h"

uint _underground_leak_count = 0;

/**
 * How many height levels an underground tile is below the surface above it.
 * @param tile The tile.
 * @return The depth; 0 on the surface.
 */
int GetUndergroundDepth(TileIndex tile)
{
	if (!IsUndergroundTile(tile)) return 0;
	return std::max(1, GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE)) - GetLayerLevel(GetTileLayer(tile)));
}

/**
 * How deep passengers have to go to reach the station: the depth of its shallowest part.
 * @param st The station.
 * @return The depth; 0 if any part of the station is on the surface.
 */
int GetStationDepth(const Station *st)
{
	int depth = INT_MAX;
	auto add = [&depth](TileIndex tile) { depth = std::min(depth, GetUndergroundDepth(tile)); };
	if (st->train_station.tile != INVALID_TILE) add(st->train_station.tile);
	for (const RoadStop *rs = st->bus_stops; rs != nullptr; rs = rs->next) add(rs->xy);
	for (const RoadStop *rs = st->truck_stops; rs != nullptr; rs = rs->next) add(rs->xy);
	if (st->ship_station.tile != INVALID_TILE || st->airport.tile != INVALID_TILE) depth = 0;
	return depth == INT_MAX ? 0 : depth;
}

/**
 * Station rating that passengers take off for having to go down to a deep station.
 * @param st The station.
 * @return The rating penalty, out of 255.
 */
int GetStationDepthPenalty(const Station *st)
{
	int penalty = std::min(GetStationDepth(st) * STATION_DEPTH_PENALTY_PER_LEVEL, STATION_DEPTH_PENALTY_MAX);
	if (st->escalators) penalty /= ESCALATOR_PENALTY_DIVISOR;
	return penalty;
}

/**
 * Price of escalators down to a station: dearer the deeper it is.
 * @param st The station.
 * @return The price.
 */
Money GetEscalatorCost(const Station *st)
{
	return _price[Price::ClearRocks] * 20 * GetStationDepth(st);
}

/**
 * Monthly upkeep of an underground construction: ventilation, and pumping under water.
 * @param tile The underground tile.
 * @return The price per month.
 */
Money GetUndergroundMaintenanceCost(TileIndex tile)
{
	Money cost = _price[Price::ClearRocks] / 16;
	cost += cost * GetUndergroundDepth(tile) / 8;
	if (IsUnderWater(tile)) cost *= 3;
	return cost;
}

/**
 * Install escalators down to an underground station, so that its depth bothers passengers less.
 * @param flags type of operation
 * @param station_id the station
 * @return the cost of this operation or an error
 */
CommandCost CmdBuildStationEscalators(DoCommandFlags flags, StationID station_id)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr || st->owner == OWNER_NONE) return CMD_ERROR;

	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (GetStationDepth(st) == 0) return CommandCost(STR_ERROR_STATION_NOT_UNDERGROUND);
	if (st->escalators) return CommandCost(STR_ERROR_ESCALATORS_ALREADY_BUILT);

	if (flags.Test(DoCommandFlag::Execute)) {
		st->escalators = true;
		SetWindowWidgetDirty(WindowClass::StationView, st->index, WID_SV_ESCALATORS);
	}
	return CommandCost(ExpensesType::Construction, GetEscalatorCost(st));
}

/** What happened to one company underground this month. */
struct UndergroundMonth {
	Money maintenance = 0; ///< Upkeep of everything it has underground.
	Money repairs = 0; ///< Repairs after water leaks.
	TileIndex leak = INVALID_TILE; ///< Where water leaked in, if anywhere.
};

/**
 * Is the tile a construction that belongs to a company?
 * @param tile The underground tile.
 * @return The owner, or #INVALID_OWNER.
 */
static Owner GetUndergroundOwner(TileIndex tile)
{
	switch (GetTileType(tile)) {
		case TileType::Railway:
		case TileType::Road:
		case TileType::Station:
		case TileType::TunnelBridge: {
			Owner o = GetTileOwner(tile);
			return Company::IsValidID(o) ? o : INVALID_OWNER;
		}
		default:
			return INVALID_OWNER;
	}
}

/** Charge the upkeep of the underground, and let water leak into shallow tunnels under rivers and the sea. */
static void UndergroundUpkeep()
{
	std::map<CompanyID, UndergroundMonth> months;
	for (TileIndex tile : Map::IterateUnderground()) {
		const Owner o = GetUndergroundOwner(tile);
		if (o == INVALID_OWNER) continue;
		UndergroundMonth &m = months[o];
		m.maintenance += GetUndergroundMaintenanceCost(tile);

		/* Close below water, the rock lets water in now and then. */
		if (IsUnderWater(tile) && GetTileZ(TileOnLayer(tile, MAP_LAYER_SURFACE)) - GetLayerLevel(GetTileLayer(tile)) <= 3 && Chance16(1, 300)) {
			m.repairs += GetExcavationCost(tile) * 3;
			_underground_leak_count++;
			if (m.leak == INVALID_TILE) m.leak = tile;
		}
	}

	for (auto &[company, m] : months) {
		Backup<CompanyID> cur_company(_current_company, company);
		SubtractMoneyFromCompany(company, CommandCost(ExpensesType::Property, m.maintenance + m.repairs));
		cur_company.Restore();

		if (m.leak != INVALID_TILE) {
			const TileIndex surface = TileOnLayer(m.leak, MAP_LAYER_SURFACE);
			const Town *t = ClosestTownFromTile(surface, UINT_MAX);
			AddNewsItem(GetEncodedString(STR_NEWS_UNDERGROUND_LEAK, GetString(STR_COMPANY_NAME, company), t == nullptr ? TownID::Invalid() : t->index, m.repairs),
					company == _local_company ? NewsType::Accident : NewsType::AccidentOther, NewsStyle::Thin, {NewsFlag::NoTransparency, NewsFlag::Shaded}, surface);
		}
	}
}

/**
 * Find a served passenger station of a company underground near the town.
 * @param t The town.
 * @return The station, or nullptr.
 */
static const Station *FindTownMetroStation(Town *t)
{
	for (StationID id : GetStationsNearTown(t)) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr || !Company::IsValidID(st->owner) || GetStationDepth(st) == 0) continue;
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			if (!cs->IsValid() || !IsCargoInClass(cs->Index(), CargoClass::Passengers)) continue;
			const GoodsEntry &ge = st->goods[cs->Index()];
			if (ge.HasRating() && ge.last_age < 30) return st;
		}
	}
	return nullptr;
}

/** Big towns ask for a metro, and pay a bonus to the company that opens it. */
static void TownMetroRequests()
{
	for (Town *t : Town::Iterate()) {
		switch (t->metro_state) {
			case TownMetroState::None: {
				if (t->cache.population < TOWN_METRO_MIN_POPULATION || !Chance16(1, 24)) break;
				if (FindTownMetroStation(t) != nullptr) {
					/* It already has one. */
					t->metro_state = TownMetroState::Opened;
					break;
				}
				t->metro_state = TownMetroState::Requested;
				AddNewsItem(GetEncodedString(STR_NEWS_TOWN_WANTS_METRO, t->index), NewsType::General, NewsStyle::Normal, {}, t->index);
				break;
			}

			case TownMetroState::Requested: {
				const Station *st = FindTownMetroStation(t);
				if (st == nullptr) break;
				t->metro_state = TownMetroState::Opened;
				const Money bonus = static_cast<Money>(t->cache.population) * 25 * _price[Price::ClearRocks] / 150;
				Backup<CompanyID> cur_company(_current_company, st->owner);
				SubtractMoneyFromCompany(st->owner, CommandCost(ExpensesType::Other, -bonus));
				ChangeTownRating(t, 300, RATING_MAXIMUM, DoCommandFlag::Execute);
				cur_company.Restore();
				AddNewsItem(GetEncodedString(STR_NEWS_TOWN_METRO_OPENED, GetString(STR_COMPANY_NAME, st->owner), t->index, bonus),
						NewsType::General, NewsStyle::Normal, {}, t->index);
				SetWindowDirty(WindowClass::TownAuthority, t->index);
				break;
			}

			case TownMetroState::Opened:
				break;
		}
	}
}

/** Everything the underground does once a month. */
void UndergroundMonthlyLoop()
{
	UndergroundUpkeep();
	TownMetroRequests();
}
