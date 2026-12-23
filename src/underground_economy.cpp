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
#include "cargopacket.h"
#include "settings_type.h"
#include "strings_func.h"
#include "tile_map.h"
#include "town.h"
#include "window_func.h"
#include "engine_base.h"
#include "station_func.h"
#include "linkgraph/linkgraph.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "roadveh.h"
#include "road_func.h"
#include "object_map.h"
#include "object_cmd.h"
#include "landscape_cmd.h"
#include "viewport_func.h"
#include "transparency.h"
#include "tile_cmd.h"
#include "table/sprites.h"
#include "widgets/station_widget.h"
#include "table/strings.h"

#include "elevated.h"

#include <tuple>

#include "safeguards.h"

uint _underground_leak_count = 0;

/**
 * How many height levels an underground tile is below the surface above it.
 * @param tile The tile.
 * @return The depth; 0 on the surface.
 */
int GetUndergroundDepth(TileIndex tile)
{
	if (!IsUndergroundTile(tile) || IsAirTile(tile)) return 0; // Viaducts are in the open air.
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
Owner GetUndergroundOwner(TileIndex tile)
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
		SubtractMoneyFromCompany(company, CommandCost(ExpensesType::UndergroundCosts, m.maintenance + m.repairs));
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
				SubtractMoneyFromCompany(st->owner, CommandCost(ExpensesType::ContractRevenue, -bonus));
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


/**
 * Distance between the areas of two stations, as seen from above: the levels do not count.
 * @param a One station.
 * @param b The other station.
 * @return Tiles between them; 0 when one is right above the other.
 */
static int StationDistanceFromAbove(const Station *a, const Station *b)
{
	if (a->spread.IsEmpty() || b->spread.IsEmpty()) return INT_MAX;
	const int ax1 = TileX(a->spread.tile), ay1 = TileLayerY(a->spread.tile);
	const int bx1 = TileX(b->spread.tile), by1 = TileLayerY(b->spread.tile);
	const int ax2 = ax1 + a->spread.w - 1, ay2 = ay1 + a->spread.h - 1;
	const int bx2 = bx1 + b->spread.w - 1, by2 = by1 + b->spread.h - 1;
	const int dx = std::max({0, bx1 - ax2, ax1 - bx2});
	const int dy = std::max({0, by1 - ay2, ay1 - by2});
	return std::max(dx, dy);
}

/**
 * The best station for a walkway from this station.
 * @param st The station.
 * @param same_level_too Also stations on the same level; else only stations on other levels.
 * @return A station of the same company without a walkway yet, a town stop, or a common station of another company, close by; or nullptr.
 */
const Station *FindTransferCandidate(const Station *st, bool same_level_too)
{
	if (st->spread.IsEmpty()) return nullptr;
	const uint layer = GetTileLayer(st->spread.tile);
	const Station *best = nullptr;
	int best_distance = INT_MAX;
	int best_layers = INT_MAX;
	int best_rank = INT_MAX;
	for (const Station *other : Station::Iterate()) {
		if (other == st || other->spread.IsEmpty()) continue;
		const bool own = other->owner == st->owner;
		if (!own && !other->shared) continue;
		/* Stations of the company have one walkway; common ones of others have room for many. */
		if (own ? other->transfer_station != StationID::Invalid() : other->transfer_station == st->index) continue;
		const uint other_layer = GetTileLayer(other->spread.tile);
		if (other_layer == layer && !same_level_too) continue;
		const int distance = StationDistanceFromAbove(st, other);
		if (distance > TRANSFER_MAX_DISTANCE) continue;
		/* Between two equally close stations, one on another level is the better pick. */
		const int layers = other_layer == layer ? INT_MAX - 1 : std::abs(static_cast<int>(other_layer) - static_cast<int>(layer));
		/* A station of the company goes before a town stop, and that before a station of another company. */
		const int rank = own ? 0 : other->town_stop ? 1 : 2;
		if (best == nullptr || std::tie(rank, distance, layers) < std::tie(best_rank, best_distance, best_layers)) {
			best_rank = rank;
			best = other;
			best_distance = distance;
			best_layers = layers;
		}
	}
	return best;
}

/**
 * Join two stations with a walkway.
 * @param a One station.
 * @param b The other station.
 */
static void JoinTransferStations(Station *a, Station *b)
{
	a->transfer_station = b->index;
	a->transfer_refused = false;
	if (a->owner == b->owner) {
		b->transfer_station = a->index;
		b->transfer_refused = false;
	}
	SetWindowDirty(WindowClass::StationView, a->index);
	SetWindowDirty(WindowClass::StationView, b->index);
}

/**
 * A station was built or grew: join it to a station right above or below it, unless the player did not want that.
 * @param st The station.
 */
void AutoJoinTransferStation(Station *st)
{
	if (st->town_stop || st->transfer_station != StationID::Invalid() || st->transfer_refused) return;
	const Station *other = FindTransferCandidate(st, false);
	if (other == nullptr || (other->owner == st->owner && other->transfer_refused)) return;
	JoinTransferStations(st, Station::Get(other->index));
}

/**
 * Passengers and cargo walk over from one station to a vehicle loading at another.
 * Only cargo without destinations walks (manual cargo distribution); with destinations
 * the cargo already knows which station it wants.
 * @param from The station where the cargo waits.
 * @param to The station where a vehicle is loading.
 * @param cargo The cargo it loads.
 * @param amount How much more it could take.
 * @return Amount that walked over.
 */
static uint WalkTransferCargoFrom(Station *from, Station *to, CargoType cargo, uint amount)
{
	GoodsEntry &src = from->goods[cargo];
	if (!src.HasData() || src.AvailableCount() == 0) return 0;

	/* The walkway works like a very short ride: load at one station, transfer at the other. */
	VehicleCargoList walk;
	const TileIndex from_tile = TileOnLayer(from->xy, MAP_LAYER_SURFACE);
	const TileIndex to_tile = TileOnLayer(to->xy, MAP_LAYER_SURFACE);
	uint moved = src.GetData().cargo.Load(amount, &walk, {}, from_tile);
	if (moved == 0) return 0;
	walk.Reassign<VehicleCargoList::MoveToAction::Keep, VehicleCargoList::MoveToAction::Deliver>(moved);
	walk.Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Transfer>(moved);
	walk.Unload(moved, &to->goods[cargo].GetOrCreateData().cargo, cargo, nullptr, to_tile);
	assert(walk.TotalCount() == 0);

	/* People are picked up at the other station too, so its rating does not drop. */
	src.time_since_pickup = 0;
	SetWindowDirty(WindowClass::StationView, from->index);
	return moved;
}

/**
 * Passengers and cargo walk over from the joined stations to a vehicle loading here.
 * At a common station they also come from the stations of the company of the vehicle that lead to it.
 * @param to The station where a vehicle is loading.
 * @param cargo The cargo it loads.
 * @param amount How much more it could take.
 * @param company The company of the vehicle.
 * @return Amount that walked over.
 */
uint WalkTransferCargo(Station *to, CargoType cargo, uint amount, Owner company)
{
	if (amount == 0) return 0;
	if (_settings_game.linkgraph.GetDistributionType(cargo) != DistributionType::Manual) return 0;
	uint moved = 0;
	if (Station *from = Station::GetIfValid(to->transfer_station); from != nullptr && HasWalkwayTo(to, from)) moved = WalkTransferCargoFrom(from, to, cargo, amount);
	if (!to->shared || moved >= amount) return moved;
	for (Station *from : Station::Iterate()) {
		if (from->transfer_station != to->index || from->owner != company || from->index == to->transfer_station) continue;
		moved += WalkTransferCargoFrom(from, to, cargo, amount - moved);
		if (moved >= amount) break;
	}
	return moved;
}

/**
 * Join a station to a station on another level with a walkway, or take the walkway away.
 * @param flags Operation to perform.
 * @param station_id The station.
 * @param join True to join it to the closest suitable station, false to take its walkway away.
 * @return The cost or an error.
 */
CommandCost CmdSetStationTransfer(DoCommandFlags flags, StationID station_id, bool join)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr) return CMD_ERROR;
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;

	if (!join) {
		Station *other = Station::GetIfValid(st->transfer_station);
		if (other == nullptr) return CommandCost(STR_ERROR_NO_TRANSFER_WALKWAY);
		if (flags.Test(DoCommandFlag::Execute)) {
			st->transfer_station = StationID::Invalid();
			if (other->transfer_station == st->index) {
				other->transfer_station = StationID::Invalid();
				other->transfer_refused = true;
			}
			st->transfer_refused = true;
			SetWindowDirty(WindowClass::StationView, st->index);
			SetWindowDirty(WindowClass::StationView, other->index);
		}
		return CommandCost();
	}

	if (st->transfer_station != StationID::Invalid()) return CommandCost(STR_ERROR_TRANSFER_WALKWAY_ALREADY);
	const Station *other = FindTransferCandidate(st, true);
	if (other == nullptr) return CommandCost(STR_ERROR_NO_STATION_FOR_WALKWAY);
	if (flags.Test(DoCommandFlag::Execute)) JoinTransferStations(st, Station::Get(other->index));
	return CommandCost();
}

/* ---- Ventilation ---- */

std::set<TileIndex> _vent_shafts; ///< Surface tiles with a ventilation shaft.
static std::vector<uint16_t> _vent_coverage; ///< For each surface tile, how many shafts give fresh air below it.
static bool _vent_coverage_valid = false; ///< Whether #_vent_coverage matches #_vent_shafts.

/** The shafts changed: work out the fresh air again when it is needed. */
void InvalidateVentCoverage()
{
	_vent_coverage_valid = false;
}

/** Work out which surface tiles have fresh air below them. */
static void UpdateVentCoverage()
{
	_vent_coverage.assign(Map::Size(), 0);
	for (TileIndex shaft : _vent_shafts) {
		const int x = TileX(shaft), y = TileY(shaft);
		for (int dy = -VENT_RADIUS; dy <= VENT_RADIUS; dy++) {
			for (int dx = -VENT_RADIUS; dx <= VENT_RADIUS; dx++) {
				const int px = x + dx, py = y + dy;
				if (px < 0 || py < 0 || px >= static_cast<int>(Map::SizeX()) || py >= static_cast<int>(Map::SizeY())) continue;
				_vent_coverage[TileXY(px, py).base()]++;
			}
		}
	}
	_vent_coverage_valid = true;
}

/**
 * Is there a ventilation shaft on this surface tile?
 * @param tile The tile.
 * @return True for a shaft.
 */
bool IsVentShaft(TileIndex tile)
{
	return _vent_shafts.contains(tile);
}

/**
 * Does a tile have fresh air? The surface always has; underground a shaft must be close.
 * @param tile The tile, on any level.
 * @return True with fresh air.
 */
bool IsVentilated(TileIndex tile)
{
	if (!IsUndergroundTile(tile) || IsAirTile(tile)) return true; // Viaducts are in the open air.
	if (_vent_shafts.empty()) return false;
	if (!_vent_coverage_valid || _vent_coverage.size() != Map::Size()) UpdateVentCoverage();
	return _vent_coverage[TileOnLayer(tile, MAP_LAYER_SURFACE).base()] > 0;
}

/**
 * Does a vehicle need fresh air: steam and diesel trains, and road vehicles except trams.
 * @param front The front of the vehicle.
 * @return True when it slows down without fresh air.
 */
bool NeedsVentilation(const Vehicle *front)
{
	switch (front->type) {
		case VehicleType::Train: {
			const EngineClass ec = RailVehInfo(front->engine_type)->engclass;
			return ec == EngineClass::Steam || ec == EngineClass::Diesel;
		}
		case VehicleType::Road:
			return GetRoadTramType(RoadVehicle::From(front)->roadtype) == RoadTramType::Road;
		default:
			return false;
	}
}

/**
 * Without fresh air, steam and diesel vehicles underground go at half speed.
 * @param front The front of the vehicle.
 * @param tile The tile of its front.
 * @param max_speed The speed limit so far.
 * @return The speed limit.
 */
int LimitSpeedForVentilation(const Vehicle *front, TileIndex tile, int max_speed)
{
	if (!IsUndergroundTile(tile) || !NeedsVentilation(front) || IsVentilated(tile)) return max_speed;
	return std::max(1, max_speed / 2);
}

/**
 * Remove a ventilation shaft; the land stays bought.
 * @param tile Its tile.
 */
void RemoveVentShaft(TileIndex tile)
{
	if (_vent_shafts.erase(tile) == 0) return;
	InvalidateVentCoverage();
	MarkTileDirtyByTile(tile);
}

/** Cost of a ventilation shaft, on top of buying the land. */
Money GetVentShaftCost()
{
	return GetPrice(Price::ClearRocks, 20, nullptr);
}

/**
 * Draw a ventilation shaft: a tall mast on the bought land.
 * @param ti The tile.
 */
void DrawVentShaft(const TileInfo *ti)
{
	if (!IsVentShaft(ti->tile) || IsInvisibilitySet(TransparencyOption::Structures)) return;
	AddSortableSpriteToDraw(SPR_TRANSMITTER, PAL_NONE, *ti, {{7, 7, 0}, {2, 2, 70}, {0, 0, 0}}, IsTransparencySet(TransparencyOption::Structures));
}

/**
 * Build a ventilation shaft: buy the land (unless it is already yours) and put a shaft on it.
 * @param flags Operation to perform.
 * @param tile Surface tile.
 * @return The cost or an error.
 */
CommandCost CmdBuildVentShaft(DoCommandFlags flags, TileIndex tile)
{
	if (!Company::IsValidID(_current_company)) return CMD_ERROR;
	tile = TileOnLayer(tile, MAP_LAYER_SURFACE);
	if (IsVentShaft(tile)) return CommandCost(STR_ERROR_VENT_SHAFT_ALREADY);

	CommandCost cost(ExpensesType::Construction, GetVentShaftCost());
	const bool own_land = IsTileType(tile, TileType::Object) && IsObjectType(tile, OBJECT_OWNED_LAND) && GetTileOwner(tile) == _current_company;
	if (!own_land) {
		CommandCost land = Command<Commands::BuildObject>::Do(flags, tile, OBJECT_OWNED_LAND, 0);
		if (land.Failed()) return land;
		cost.AddCost(land.GetCost());
	}
	if (flags.Test(DoCommandFlag::Execute)) {
		_vent_shafts.insert(tile);
		InvalidateVentCoverage();
		MarkTileDirtyByTile(tile);
	}
	return cost;
}

/* ---- Walkways with automatic cargo distribution ---- */

static constexpr uint WALKWAY_DAILY_CAPACITY = 200; ///< Cargo a walkway takes each way each day at least, for the link graph.

/**
 * One day of a walkway with automatic cargo distribution, one way: cargo that the distribution sends to the
 * other station walks over, and the link graph learns that the walkway exists.
 * @param from Station the cargo walks from.
 * @param to Station it walks to.
 */
static void WalkwayDay(Station *from, Station *to)
{
	const TileIndex from_tile = TileOnLayer(from->xy, MAP_LAYER_SURFACE);
	const TileIndex to_tile = TileOnLayer(to->xy, MAP_LAYER_SURFACE);
	for (CargoType cargo : EnumRange(NUM_CARGO)) {
		if (_settings_game.linkgraph.GetDistributionType(cargo) == DistributionType::Manual) continue;
		GoodsEntry &src = from->goods[cargo];
		const GoodsEntry &dst = to->goods[cargo];
		/* Only cargoes that are handled at one of the stations. */
		if (src.link_graph == LinkGraphID::Invalid() && dst.link_graph == LinkGraphID::Invalid()) continue;

		uint moved = 0;
		if (src.HasData()) {
			VehicleCargoList walk;
			moved = src.GetData().cargo.LoadOnlyVia(UINT_MAX, &walk, to->index, from_tile);
			if (moved > 0) {
				walk.Reassign<VehicleCargoList::MoveToAction::Keep, VehicleCargoList::MoveToAction::Deliver>(moved);
				walk.Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Transfer>(moved);
				GoodsEntry &target = to->goods[cargo];
				StationCargoList &list = target.GetOrCreateData().cargo;
				walk.Unload(moved, &list, cargo, nullptr, to_tile);
				/* At the other station the cargo may take any vehicle; the distribution reroutes it when the flows change.
				 * (Rerouting it here asserts when the station has no flow yet for the source of the cargo.) */
				SetWindowDirty(WindowClass::StationView, from->index);
				SetWindowDirty(WindowClass::StationView, to->index);
			}
		}
		/* Everybody that waits walks over, also on a busy day; the link graph does not take more use than capacity. */
		IncreaseStats(from, cargo, to->index, std::max(WALKWAY_DAILY_CAPACITY, moved), moved, Ticks::DAY_TICKS, EdgeUpdateMode::Increase);
	}
}

/** Once a day: cargo walks along walkways when cargo distribution is automatic. */
void WalkwayDailyLoop()
{
	for (Station *st : Station::Iterate()) {
		Station *other = Station::GetIfValid(st->transfer_station);
		if (other == nullptr || !HasWalkwayTo(st, other)) continue;
		WalkwayDay(st, other);
		if (other->transfer_station != st->index) WalkwayDay(other, st); // Only noted at this end.
	}
}

static const IntervalTimer<TimerGameEconomy> _economy_walkway_daily({TimerGameEconomy::Trigger::Day, TimerGameEconomy::Priority::Station}, [](auto)
{
	WalkwayDailyLoop();
});
