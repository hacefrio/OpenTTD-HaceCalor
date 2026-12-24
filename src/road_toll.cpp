/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll.cpp Toll booths on company roads: road vehicles of other companies pay, and simulated private traffic pays too. */

#include "stdafx.h"
#include "road_toll.h"
#include "concessions.h"
#include "rock_map.h"
#include "tunnelbridge.h"
#include "passenger_map.h"
#include "road_func.h"
#include "cargotype.h"
#include "settings_type.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "core/math_func.hpp"
#include "economy_func.h"
#include "map_func.h"
#include "road.h"
#include "road_cmd.h"
#include "road_map.h"
#include "roadveh.h"
#include "sprite.h"
#include "texteff.hpp"
#include "tile_cmd.h"
#include "tile_map.h"
#include "town.h"
#include "town_map.h"
#include "transparency.h"
#include "tunnelbridge_map.h"
#include "viewport_func.h"
#include "window_func.h"
#include "timer/timer_game_economy.h"
#include "misc/history_func.hpp"

#include "table/sprites.h"
#include "table/strings.h"

#include "safeguards.h"

TollBoothMap _toll_booths; ///< All toll booths, by tile.

static constexpr uint TOLL_SEARCH_TILES = 4096; ///< Most road tiles looked at to find the towns a booth connects.

/**
 * The normal fee of a toll booth, which follows inflation.
 * @return Money a vehicle pays at fee level #TOLL_DEFAULT_LEVEL.
 */
Money GetTollUnitFee()
{
	return std::max<Money>(1, GetPrice(Price::BuildRoad, 1, nullptr) / 4);
}

/**
 * The fee of a booth.
 * @param fee_level Fee in tenths of the normal fee.
 * @return Money a vehicle pays.
 */
Money GetTollFee(uint8_t fee_level)
{
	return GetTollUnitFee() * fee_level / TOLL_DEFAULT_LEVEL;
}

/**
 * What a new toll booth costs.
 * @return The cost.
 */
Money GetTollBoothCost()
{
	return GetPrice(Price::BuildDepotRoad, 2, nullptr);
}

/**
 * Can a company put a toll booth on this tile?
 * @param tile The tile.
 * @param owner The company.
 * @return True for a straight piece of plain road of that company, on the surface or underground.
 */
bool IsTollBoothSite(TileIndex tile, Owner owner)
{
	if (!IsTileType(tile, TileType::Road) || GetRoadTileType(tile) != RoadTileType::Normal) return false;
	if (!HasTileRoadType(tile, RoadTramType::Road)) return false;
	if (GetRoadOwner(tile, RoadTramType::Road) != owner) return false;
	RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	return bits == ROAD_X || bits == ROAD_Y;
}

/**
 * The toll booth on a tile.
 * @param tile The tile.
 * @return The booth, or nullptr.
 */
TollBooth *GetTollBooth(TileIndex tile)
{
	if (_toll_booths.empty()) return nullptr;
	auto it = _toll_booths.find(tile);
	return it == _toll_booths.end() ? nullptr : &it->second;
}

/**
 * Is there a booth on this tile whose road is still there?
 * @param tile The tile.
 * @return True when the booth works.
 */
bool HasValidTollBooth(TileIndex tile)
{
	const TollBooth *tb = GetTollBooth(tile);
	return tb != nullptr && Company::IsValidID(tb->owner) && IsTollBoothSite(tile, tb->owner);
}

/**
 * Take a booth away.
 * @param tile Its tile.
 */
void RemoveTollBooth(TileIndex tile)
{
	if (_toll_booths.erase(tile) == 0) return;
	MarkTileDirtyByTile(tile);
	CloseWindowById(WindowClass::TollBooth, tile.base());
}

/**
 * The road of a booth changes owner, after a merger or a bankruptcy.
 * @param tile The tile.
 * @param old_owner The company that goes away.
 * @param new_owner The company that takes over, or #INVALID_OWNER.
 */
void ChangeTollBoothOwner(TileIndex tile, Owner old_owner, Owner new_owner)
{
	TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr || tb->owner != old_owner) return;
	if (new_owner == INVALID_OWNER) {
		RemoveTollBooth(tile);
	} else {
		tb->owner = new_owner;
		InvalidateWindowData(WindowClass::TollBooth, tile.base());
	}
}

/**
 * Private cars a month that pay a toll.
 * @param population_a People on one side.
 * @param population_b People on the other side.
 * @param fee_level The fee.
 * @param other_booths Other booths in the same network, that get part of the traffic.
 * @return Cars a month.
 */
uint32_t GetPrivateCars(uint32_t population_a, uint32_t population_b, uint8_t fee_level, uint other_booths)
{
	/* People travel between the towns on both sides, and a little bit to anywhere. */
	uint64_t through = IntSqrt(static_cast<uint32_t>(std::min<uint64_t>(static_cast<uint64_t>(population_a) * population_b, UINT32_MAX))) / 80;
	uint64_t local = (static_cast<uint64_t>(population_a) + population_b) / 2000;
	uint64_t cars = through + local;
	/* A higher fee keeps people at home. */
	if (fee_level >= TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL) return 0;
	cars = cars * (TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL - fee_level) / TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL;
	return static_cast<uint32_t>(cars / (1 + other_booths));
}

/**
 * Look along the roads on both sides of a booth for the towns it connects.
 * @param tile The tile of the booth.
 * @param fee_level The fee to work out the private cars for.
 * @return What the booth sees.
 */
TollTraffic GetTollTraffic(TileIndex tile, uint8_t fee_level)
{
	TollTraffic result;
	if (!IsNormalRoadTile(tile)) return result; // Rail may cross the road of an old booth.
	const RoadBits bits = GetRoadBits(tile, RoadTramType::Road);
	const Axis axis = (bits == ROAD_X) ? Axis::X : Axis::Y;
	const DiagDirection side_dir[2] = {AxisToDiagDir(axis), ReverseDiagDir(AxisToDiagDir(axis))};

	std::map<TileIndex, uint8_t> seen; // tile -> side
	std::vector<std::pair<TileIndex, uint8_t>> queue;
	seen[tile] = 2;
	for (uint8_t side = 0; side < 2; side++) {
		TileIndex next = TileAddByDiagDir(tile, side_dir[side]);
		if (!Map::IsStored(next)) continue;
		if (!GetAnyRoadBits(next, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(side_dir[side])))) continue;
		seen[next] = side;
		queue.emplace_back(next, side);
	}

	std::map<TownID, uint8_t> towns; // town -> side it was found on first
	std::set<TileIndex> booths;
	for (size_t i = 0; i < queue.size() && seen.size() < TOLL_SEARCH_TILES; i++) {
		auto [t, side] = queue[i];

		if (IsTileType(t, TileType::Road) && !IsRoadDepot(t) && GetRoadOwner(t, RoadTramType::Road) == OWNER_TOWN) {
			TownID town = GetTownIndex(t);
			if (Town::IsValidID(town)) towns.try_emplace(town, side);
		}
		if (_toll_booths.contains(t)) booths.insert(t);

		auto visit = [&](TileIndex n) {
			if (seen.contains(n)) return;
			seen[n] = side;
			queue.emplace_back(n, side);
		};

		if (IsTileType(t, TileType::TunnelBridge)) {
			/* Go through to the other end. */
			visit(GetOtherTunnelBridgeEnd(t));
		}

		RoadBits exits = GetAnyRoadBits(t, RoadTramType::Road);
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			if (!exits.Any(DiagDirToRoadBits(d))) continue;
			TileIndex n = TileAddByDiagDir(t, d);
			if (!Map::IsStored(n)) continue;
			if (!GetAnyRoadBits(n, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(d)))) continue;
			visit(n);
		}
	}

	uint32_t best_a = 0, best_b = 0;
	for (const auto &[id, side] : towns) {
		const Town *t = Town::Get(id);
		uint32_t pop = t->cache.population;
		if (side == 0) {
			result.population_a += pop;
			if (pop > best_a) { best_a = pop; result.biggest_a = id; }
		} else {
			result.population_b += pop;
			if (pop > best_b) { best_b = pop; result.biggest_b = id; }
		}
	}
	result.other_booths = static_cast<uint>(booths.size());
	result.cars = GetPrivateCars(result.population_a, result.population_b, fee_level, result.other_booths);
	result.cars_free = GetPrivateCars(result.population_a, result.population_b, 0, result.other_booths);
	return result;
}

/**
 * A road vehicle drives onto a tile: if there is a toll booth of another company, it pays.
 * @param v The front of the vehicle.
 * @param tile The tile it enters.
 */
void ChargeRoadToll(RoadVehicle *v, TileIndex tile)
{
	if (_toll_booths.empty()) return;
	TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr) return;
	if (!HasValidTollBooth(tile)) {
		RemoveTollBooth(tile);
		return;
	}
	if (GetRoadTramType(v->roadtype) != RoadTramType::Road) return;
	const uint8_t level = tb->GetLevel(GetTollFeeKind(v));
	if (v->owner == tb->owner || level == 0) return;

	Money fee = GetTollFee(level);
	PayInfraFee(InfraKind::Toll, v, tb->owner, fee);
	tb->vehicles_this_year++;
	tb->paid_this_month++;
	tb->vehicle_income_this_year += fee;

	if (tb->owner == _local_company) {
		ShowCostOrIncomeAnimation(v->x_pos, v->y_pos, v->z_pos, -fee);
	}
	SetWindowDirty(WindowClass::TollBooth, tile.base());
}

/**
 * Extra cost for the road pathfinder: other companies' vehicles try to drive around a booth.
 * @param tile The tile.
 * @param owner The owner of the vehicle looking for a path.
 * @return Extra cost in tiles of detour.
 */
int GetTollPathPenalty(TileIndex tile, const RoadVehicle *v)
{
	const TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr || tb->owner == v->owner) return 0;
	/* The normal fee is worth a detour of 10 tiles. */
	return tb->GetLevel(GetTollFeeKind(v));
}

/**
 * Which fee a road vehicle pays: buses carry passengers, everything else is a truck.
 * @param v The vehicle.
 * @return The kind of fee.
 */
TollFeeKind GetTollFeeKind(const RoadVehicle *v)
{
	const RoadVehicle *front = v->First();
	return IsCargoInClass(front->cargo_type, CargoClass::Passengers) ? TollFeeKind::Buses : TollFeeKind::Trucks;
}

/**
 * The town that has an opinion about a booth: the closest one within its local authority distance.
 * @param tile Tile of the booth.
 * @return The town, or nullptr.
 */
Town *GetTollTown(TileIndex tile)
{
	return ClosestTownFromTile(TileOnLayer(tile, MAP_LAYER_SURFACE), _settings_game.economy.dist_local_authority);
}

/**
 * How much a booth changes the rating of its company in the town each month.
 * Up to one and a half times the normal fee is fine; above that the town is annoyed.
 * @param tb The booth.
 * @return Change of the rating, zero or negative.
 */
int GetTollTownRatingChange(const TollBooth &tb)
{
	int excess = 0;
	for (uint8_t k = 0; k < to_underlying(TollFeeKind::End); k++) {
		const TollFeeKind kind = static_cast<TollFeeKind>(k);
		excess = std::max(excess, static_cast<int>(tb.GetLevel(kind)) - TOLL_NORMAL_LEVEL[k] * 3 / 2);
	}
	return -std::min(excess * 2, 60);
}

RoadTrafficMap _road_traffic; ///< Road vehicles counted on each road tile.

/** How slow the traffic makes a tile. */
struct TrafficCacheEntry {
	TileIndex tile = INVALID_TILE; ///< The tile.
	uint8_t level = 0; ///< 0 for free, 1 for a jam, 2 for a heavy jam.
};
static std::array<TrafficCacheEntry, 1U << 14> _traffic_cache; ///< Every road vehicle asks for its tile every tick, so keep the answers at hand.

/**
 * Get the place for a tile in the cache.
 * @param tile The tile.
 * @return The entry; it may be of another tile.
 */
static inline TrafficCacheEntry &GetTrafficCacheEntry(TileIndex tile)
{
	return _traffic_cache[(tile.base() * 2654435761U) >> 18];
}

/** Forget the cached levels of traffic, after changing the counters. */
void UpdateBusyRoads()
{
	_traffic_cache.fill({});
}

/**
 * Count road vehicles passing a tile.
 * @param tile The tile.
 * @param amount How many vehicles.
 */
void CountRoadTraffic(TileIndex tile, uint32_t amount)
{
	RoadTraffic &rt = _road_traffic[tile];
	rt.this_month = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, static_cast<uint64_t>(rt.this_month) + amount));
	if (rt.this_month >= ROAD_JAM_TRAFFIC) {
		TrafficCacheEntry &entry = GetTrafficCacheEntry(tile);
		if (entry.tile == tile) entry.tile = INVALID_TILE;
	}
}

/**
 * The traffic of a tile to show: the last full month, or this month if it is already busier.
 * @param tile The tile.
 * @return Vehicles a month.
 */
uint32_t GetRoadTraffic(TileIndex tile)
{
	auto it = _road_traffic.find(tile);
	if (it == _road_traffic.end()) return 0;
	return std::max(it->second.last_month, it->second.this_month);
}

/**
 * Slow road vehicles down on busy roads.
 * @param tile The tile the vehicle is on.
 * @param max_speed The speed it could drive.
 * @return The speed it may drive.
 */
int LimitSpeedForTraffic(TileIndex tile, int max_speed)
{
	TrafficCacheEntry &entry = GetTrafficCacheEntry(tile);
	if (entry.tile != tile) {
		const uint32_t traffic = GetRoadTraffic(tile);
		entry = {tile, static_cast<uint8_t>(traffic >= ROAD_HEAVY_JAM_TRAFFIC ? 2 : traffic >= ROAD_JAM_TRAFFIC ? 1 : 0)};
	}
	if (entry.level == 2) return std::max(1, max_speed / 2);
	if (entry.level == 1) return std::max(1, max_speed * 3 / 4);
	return max_speed;
}

/**
 * Call a function for every road tile a car can drive to from a road tile.
 * @param t The road tile.
 * @param f The function.
 */
template <typename F>
static void ForEachRoadNeighbour(TileIndex t, F &&f)
{
	if (IsTileType(t, TileType::TunnelBridge) && GetTunnelBridgeTransportType(t) == TransportType::Road) f(GetOtherTunnelBridgeEnd(t));
	const RoadBits exits = GetAnyRoadBits(t, RoadTramType::Road);
	if (exits.None()) return;
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		if (!exits.Any(DiagDirToRoadBits(d))) continue;
		const TileIndex n = TileAddByDiagDir(t, d);
		if (!Map::IsStored(n)) continue;
		if (!GetAnyRoadBits(n, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(d)))) continue;
		f(n);
	}
}

/**
 * What it would cost today to build the road of a company around a toll booth, as far as it reaches without other roads between.
 * @param tile The tile of the booth.
 * @param booths[out] The booths of the company on that road.
 * @return The cost, more or less.
 */
Money GetTollRoadValue(TileIndex tile, uint &booths)
{
	booths = 0;
	const TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr) return 0;
	const Money road = 2 * GetPrice(Price::BuildRoad, 1, nullptr);
	Money value = 0;
	std::set<TileIndex> seen{tile};
	std::vector<TileIndex> queue{tile};
	for (size_t i = 0; i < queue.size() && queue.size() < TOLL_SEARCH_TILES; i++) {
		const TileIndex t = queue[i];
		if (_toll_booths.contains(t)) {
			booths++;
			value += GetTollBoothCost();
		}
		if (IsTileType(t, TileType::TunnelBridge)) {
			/* Both ends are seen: each counts half. */
			const uint length = GetTunnelBridgeLength(t, GetOtherTunnelBridgeEnd(t)) + 2;
			value += length * GetPrice(IsTunnel(t) ? Price::BuildTunnel : Price::BuildBridge, 1, nullptr) / 2;
		} else {
			value += road;
			if (IsUndergroundTile(t)) value += GetExcavationCost(t);
		}
		ForEachRoadNeighbour(t, [&](TileIndex n) {
			if (IsTileType(n, TileType::Station) || GetRoadOwner(n, RoadTramType::Road) != tb->owner || !seen.insert(n).second) return;
			queue.push_back(n);
		});
	}
	return value;
}

/** Whether a car can drive on a tile. */
static bool IsCarRoad(TileIndex t)
{
	return Map::IsStored(t) && GetAnyRoadBits(t, RoadTramType::Road).Any();
}

/**
 * Once a month: simulated private cars drive inside each town and between neighbouring towns,
 * along the roads, and are counted on the road tiles they use.
 */
void SimulatePrivateTraffic()
{
	static constexpr uint MAX_TOWN_TILES = 2000; ///< Road tiles looked at inside one town.
	static constexpr uint MAX_TRIP_TILES = 6000; ///< Road tiles looked at for a trip between two towns.
	static constexpr uint NEIGHBOURS = 2; ///< Trips from each town to this many of the closest towns.
	static constexpr uint MAX_TRIP_DISTANCE = 96; ///< Towns further apart than this are not neighbours.

	/* Inside each town: many cars in the centre, fewer towards the edge. */
	for (const Town *t : Town::Iterate()) {
		const uint32_t pop = t->cache.population;
		if (pop == 0 || !IsCarRoad(t->xy)) continue;
		const uint radius = 4 + IntSqrt(pop) / 4;
		std::unordered_map<TileIndex, uint> dist;
		std::vector<TileIndex> queue{t->xy};
		dist[t->xy] = 0;
		for (size_t i = 0; i < queue.size() && dist.size() < MAX_TOWN_TILES; i++) {
			const TileIndex cur = queue[i];
			const uint d = dist[cur];
			const uint32_t cars = pop / (16 + 4 * d);
			if (cars > 0) CountRoadTraffic(cur, cars);
			if (d >= radius) continue;
			ForEachRoadNeighbour(cur, [&](TileIndex n) {
				if (dist.contains(n)) return;
				dist[n] = d + 1;
				queue.push_back(n);
			});
		}
	}

	/* Between towns: each town to its closest neighbours, along the shortest road. */
	std::set<std::pair<TownID, TownID>> pairs;
	for (const Town *a : Town::Iterate()) {
		std::vector<std::pair<uint, TownID>> close;
		for (const Town *b : Town::Iterate()) {
			if (a == b) continue;
			const uint d = DistanceManhattan(a->xy, b->xy);
			if (d <= MAX_TRIP_DISTANCE) close.emplace_back(d, b->index);
		}
		std::ranges::sort(close);
		for (size_t i = 0; i < close.size() && i < NEIGHBOURS; i++) pairs.emplace(std::min(a->index, close[i].second), std::max(a->index, close[i].second));
	}
	for (const auto &[ia, ib] : pairs) {
		const Town *a = Town::Get(ia);
		const Town *b = Town::Get(ib);
		if (!IsCarRoad(a->xy) || !IsCarRoad(b->xy)) continue;
		const uint32_t cars = GetPrivateCars(a->cache.population, b->cache.population, 0, 0);
		if (cars == 0) continue;
		const uint direct = DistanceManhattan(a->xy, b->xy);
		const uint limit = direct + direct / 2 + 10;
		std::unordered_map<TileIndex, TileIndex> parent;
		std::vector<TileIndex> queue{a->xy};
		parent[a->xy] = INVALID_TILE;
		bool found = false;
		for (size_t i = 0; i < queue.size() && parent.size() < MAX_TRIP_TILES && !found; i++) {
			ForEachRoadNeighbour(queue[i], [&](TileIndex n) {
				if (found || parent.contains(n)) return;
				const TileIndex surface = TileOnLayer(n, MAP_LAYER_SURFACE);
				if (DistanceManhattan(surface, a->xy) + DistanceManhattan(surface, b->xy) > limit) return;
				parent[n] = queue[i];
				if (n == b->xy) {
					found = true;
					return;
				}
				queue.push_back(n);
			});
		}
		if (!found) continue;
		/* Leave out both town centres, they already have their own traffic. */
		for (TileIndex t = parent[b->xy]; t != INVALID_TILE && t != a->xy; t = parent[t]) CountRoadTraffic(t, cars);
	}
}

/** Once a month: a new month of traffic starts; tiles without traffic are forgotten. */
void RoadTrafficMonthlyLoop()
{
	for (auto it = _road_traffic.begin(); it != _road_traffic.end();) {
		it->second.last_month = it->second.this_month;
		it->second.this_month = 0;
		if (it->second.last_month == 0) {
			it = _road_traffic.erase(it);
		} else {
			++it;
		}
	}
	UpdateBusyRoads();
}

/**
 * Average the traffic history of a quarter or a year.
 * @param history History to be summed.
 * @return Summary data.
 */
template <>
TollHistory SumHistory(std::span<const TollHistory> history)
{
	uint64_t traffic = 0, paid = 0;
	for (const TollHistory &h : history) {
		traffic += h.traffic;
		paid += h.paid;
	}
	const auto count = std::size(history);
	return {ClampTo<uint32_t>(traffic / count), ClampTo<uint32_t>(paid / count)};
}

/** Once a month: private cars pay, and the statistics of a new year start. */
void TollMonthlyLoop()
{
	const bool new_year = TimerGameEconomy::month == 0;
	std::vector<TileIndex> broken;
	for (auto &[tile, tb] : _toll_booths) {
		if (!HasValidTollBooth(tile)) {
			broken.push_back(tile);
			continue;
		}
		if (new_year) {
			tb.vehicles_last_year = tb.vehicles_this_year;
			tb.vehicle_income_last_year = tb.vehicle_income_this_year;
			tb.cars_last_year = tb.cars_this_year;
			tb.car_income_last_year = tb.car_income_this_year;
			tb.vehicles_this_year = 0;
			tb.vehicle_income_this_year = 0;
			tb.cars_this_year = 0;
			tb.car_income_this_year = 0;
		}

		/* The town nearby does not like a fee that is too high. */
		if (const int change = GetTollTownRatingChange(tb); change < 0) {
			if (Town *t = GetTollTown(tile); t != nullptr) {
				Backup<CompanyID> cur_company(_current_company, tb.owner);
				ChangeTownRating(t, change, RATING_VERYPOOR, DoCommandFlag::Execute);
				cur_company.Restore();
				SetWindowDirty(WindowClass::TownAuthority, t->index);
			}
		}

		if (tb.fee_level != 0) {
			TollTraffic traffic = GetTollTraffic(tile, tb.fee_level);
			if (traffic.cars != 0) {
				Money income = GetTollFee(tb.fee_level) * traffic.cars;
				PayInfraFee(InfraKind::Toll, nullptr, tb.owner, income);
				tb.cars_this_year += traffic.cars;
				tb.car_income_this_year += income;
				tb.paid_this_month += traffic.cars;
				CountRoadTraffic(tile, traffic.cars);
			}
		}

		/* The month that ended, for the traffic graph of the booth. */
		auto it = _road_traffic.find(tile);
		tb.history.front() = TollHistory{it != _road_traffic.end() ? it->second.this_month : 0, tb.paid_this_month};
		tb.paid_this_month = 0;
		UpdateValidHistory(tb.history_valid, HISTORY_YEAR, TimerGameEconomy::month);
		RotateHistory(tb.history, tb.history_valid, HISTORY_YEAR, TimerGameEconomy::month);
	}
	for (TileIndex tile : broken) RemoveTollBooth(tile);
	InvalidateWindowClassesData(WindowClass::TollBooth);
	InvalidateWindowClassesData(WindowClass::TollGraph);

	/* A new month of traffic, starting with the private cars. */
	RoadTrafficMonthlyLoop();
	PassengerTrafficMonthlyLoop();
	SimulatePrivateTraffic();
}

/**
 * Draw the booth on a road tile, in the colour of its company.
 * @param ti The tile.
 */
void DrawTollBooth(const TileInfo *ti)
{
	if (_toll_booths.empty()) return;
	const TollBooth *tb = GetTollBooth(ti->tile);
	if (tb == nullptr || !HasValidTollBooth(ti->tile)) return;

	const PaletteID pal = GetCompanyPalette(tb->owner);
	const bool transparent = IsTransparencySet(TransparencyOption::Buildings);
	if (GetRoadBits(ti->tile, RoadTramType::Road) == ROAD_X) {
		AddSortableSpriteToDraw(SPR_ROAD_WAYPOINT_X_W, pal, *ti, {{0, 0, 0}, {16, 3, 16}, {0, 0, 0}}, transparent);
		AddSortableSpriteToDraw(SPR_ROAD_WAYPOINT_X_E, pal, *ti, {{0, 13, 0}, {16, 3, 16}, {0, 0, 0}}, transparent);
	} else {
		AddSortableSpriteToDraw(SPR_ROAD_WAYPOINT_Y_W, pal, *ti, {{13, 0, 0}, {3, 16, 16}, {0, 0, 0}}, transparent);
		AddSortableSpriteToDraw(SPR_ROAD_WAYPOINT_Y_E, pal, *ti, {{0, 0, 0}, {3, 16, 16}, {0, 0, 0}}, transparent);
	}
}

/**
 * Build a toll booth.
 * @param flags Operation to perform.
 * @param tile Straight piece of own road.
 * @return The cost or an error.
 */
CommandCost CmdBuildTollBooth(DoCommandFlags flags, TileIndex tile)
{
	if (!Company::IsValidID(_current_company)) return CommandCost(STR_ERROR_TOLL_ONLY_COMPANY_ROAD);
	if (GetTollBooth(tile) != nullptr && HasValidTollBooth(tile)) return CommandCost(STR_ERROR_TOLL_ALREADY_HERE);
	if (!IsTileType(tile, TileType::Road) || GetRoadTileType(tile) != RoadTileType::Normal || !HasTileRoadType(tile, RoadTramType::Road)) {
		return CommandCost(STR_ERROR_TOLL_NEEDS_ROAD);
	}
	if (GetRoadOwner(tile, RoadTramType::Road) != _current_company) return CommandCost(STR_ERROR_TOLL_ONLY_COMPANY_ROAD);
	if (!IsTollBoothSite(tile, _current_company)) return CommandCost(STR_ERROR_TOLL_NEEDS_STRAIGHT_ROAD);

	if (flags.Test(DoCommandFlag::Execute)) {
		TollBooth tb;
		tb.tile = tile;
		tb.owner = _current_company;
		_toll_booths[tile] = tb;
		MarkTileDirtyByTile(tile);
	}
	return CommandCost(ExpensesType::Construction, GetTollBoothCost());
}

/**
 * Remove a toll booth.
 * @param flags Operation to perform.
 * @param tile Its tile.
 * @return The cost or an error.
 */
CommandCost CmdRemoveTollBooth(DoCommandFlags flags, TileIndex tile)
{
	const TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr) return CommandCost(STR_ERROR_TOLL_NONE_HERE);
	if (_current_company != OWNER_DEITY && tb->owner != _current_company) return CommandCost(STR_ERROR_TOLL_NOT_YOURS);
	if (flags.Test(DoCommandFlag::Execute)) RemoveTollBooth(tile);
	return CommandCost(ExpensesType::Construction);
}

/**
 * Change the fee of a toll booth.
 * @param flags Operation to perform.
 * @param tile Its tile.
 * @param kind Who pays the fee.
 * @param fee_level New fee in tenths of the unit fee, 0 is free.
 * @return The cost or an error.
 */
CommandCost CmdSetTollFee(DoCommandFlags flags, TileIndex tile, TollFeeKind kind, uint8_t fee_level)
{
	if (kind > TollFeeKind::All) return CMD_ERROR;
	TollBooth *tb = GetTollBooth(tile);
	if (tb == nullptr) return CommandCost(STR_ERROR_TOLL_NONE_HERE);
	if (_current_company != OWNER_DEITY && tb->owner != _current_company) return CommandCost(STR_ERROR_TOLL_NOT_YOURS);
	if (fee_level > TOLL_MAX_LEVEL) return CMD_ERROR;
	if (flags.Test(DoCommandFlag::Execute)) {
		if (kind == TollFeeKind::All) {
			for (uint8_t k = 0; k < to_underlying(TollFeeKind::End); k++) tb->SetLevel(static_cast<TollFeeKind>(k), fee_level);
		} else {
			tb->SetLevel(kind, fee_level);
		}
		SetWindowDirty(WindowClass::TollBooth, tile.base());
	}
	return CommandCost();
}
