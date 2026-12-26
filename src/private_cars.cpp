/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file private_cars.cpp Simulated private cars: each town sends its cars out once a month, along the way that is best for them. */

#include "stdafx.h"
#include <queue>
#include "private_cars.h"
#include "bridge.h"
#include "bridge_map.h"
#include "concessions.h"
#include "core/math_func.hpp"
#include "map_func.h"
#include "road.h"
#include "road_map.h"
#include "road_toll.h"
#include "tile_map.h"
#include "town.h"
#include "tunnelbridge.h"
#include "tunnelbridge_map.h"
#include "timer/timer_game_economy.h"
#include "timer/timer_game_tick.h"

#include <unordered_map>

#include "safeguards.h"

PrivateCarStats _private_car_stats;

static constexpr uint CAR_MAX_TOWN_TILES = 2000; ///< Road tiles looked at inside one town.
static constexpr uint CAR_MAX_NODES = 20000; ///< Road tiles looked at for the trips of one town.
static constexpr uint CAR_MAX_DISTANCE = 160; ///< Longest trip, in tiles as the crow flies.
static constexpr uint CAR_DESTINATIONS = 5; ///< Most towns the cars of one town drive to.
static constexpr uint CAR_DETOUR_ROOM = 20; ///< How much longer than half more the direct distance a road may be, in tiles.
static constexpr uint CAR_PEOPLE_PER_TRIP = 60; ///< One car a month leaves the town for this many people.
static constexpr int CAR_SPEED = 240; ///< Speed of a car on a good road, in units of half a km/h.
static constexpr int CAR_TOWN_SPEED = 100; ///< Speed of a car on the streets of a town.
static constexpr uint CAR_SECOND = 2400; ///< Cost of a tile is this divided by the speed: 10 on a good road.
static constexpr uint CAR_CROSSING_COST = 10; ///< Extra for a level crossing or a road stop.
static constexpr uint CAR_THRIFTY = 15; ///< What one tenth of the normal fee is worth to people with time: 15 tiles for the normal fee.
static constexpr uint CAR_HURRIED = 5; ///< And to people in a hurry: 5 tiles.
static constexpr uint CAR_SLOTS = 28 * Ticks::DAY_TICKS; ///< The towns take turns during the first 28 days of the month.

/** A road tile reached by the search. */
struct CarNode {
	TileIndex tile; ///< The tile.
	uint32_t cost; ///< Best cost so far.
	uint32_t parent; ///< Node we came from.
	uint32_t slot; ///< Place in the table.
	bool done; ///< The cost is final.
};

/** Finds the best way over the roads from one town to several others. */
class CarSearch {
	static constexpr uint TABLE_BITS = 17;
	static constexpr uint32_t NONE = UINT32_MAX;
	std::vector<uint32_t> table = std::vector<uint32_t>(size_t{1} << TABLE_BITS, NONE); ///< Tile to node.
	std::vector<std::pair<uint32_t, uint32_t>> heap; ///< Cost and node, cheapest first.

	/** Find or add the node of a tile. */
	uint32_t GetNode(TileIndex tile)
	{
		uint32_t slot = (tile.base() * 2654435761U) >> (32 - TABLE_BITS);
		while (this->table[slot] != NONE) {
			if (this->nodes[this->table[slot]].tile == tile) return this->table[slot];
			slot = (slot + 1) & ((1U << TABLE_BITS) - 1);
		}
		this->table[slot] = static_cast<uint32_t>(this->nodes.size());
		this->nodes.push_back({tile, UINT32_MAX, NONE, slot, false});
		return this->table[slot];
	}

	/** Forget the last search. */
	void Clear()
	{
		for (const CarNode &n : this->nodes) this->table[n.slot] = NONE;
		this->nodes.clear();
	}

public:
	std::vector<CarNode> nodes; ///< Tiles reached.
	bool saw_toll = false; ///< The search met a toll booth.

	void Run(TileIndex from, std::span<const TileIndex> targets, uint toll_weight);
	void DriveInTown(const Town *t);

	/** What the way to a tile costs; 0 without a way. */
	uint GetCost(TileIndex to)
	{
		const std::vector<TileIndex> way = this->GetWay(to);
		if (way.empty()) return 0;
		return std::max<uint>(1, this->nodes[this->GetNode(to)].cost);
	}

	/** The way to a tile, from there back to the start; empty without a way. */
	std::vector<TileIndex> GetWay(TileIndex to)
	{
		std::vector<TileIndex> way;
		uint32_t slot = (to.base() * 2654435761U) >> (32 - TABLE_BITS);
		while (this->table[slot] != NONE && this->nodes[this->table[slot]].tile != to) slot = (slot + 1) & ((1U << TABLE_BITS) - 1);
		if (this->table[slot] == NONE || !this->nodes[this->table[slot]].done) return way;
		for (uint32_t n = this->table[slot]; n != NONE; n = this->nodes[n].parent) way.push_back(this->nodes[n].tile);
		return way;
	}
};

/** Whether a car can drive on a tile. */
static bool IsCarRoad(TileIndex t)
{
	return Map::IsStored(t) && GetAnyRoadBits(t, RoadTramType::Road).Any();
}

/**
 * The tile a car drives to when it leaves a road tile on one side; not through a tunnel or over a bridge.
 * @param t The road tile.
 * @param d The side.
 * @return The next road tile, or #INVALID_TILE when there is no way out.
 */
TileIndex GetCarExit(TileIndex t, DiagDirection d)
{
	if (!GetAnyRoadBits(t, RoadTramType::Road).Any(DiagDirToRoadBits(d))) return INVALID_TILE;
	/* One way roads: the first bit closes one half of the directions, the second bit the other. */
	if (IsNormalRoadTile(t) && GetDisallowedRoadDirections(t).Test((d == DiagDirection::NE || d == DiagDirection::SE) ? DisallowedRoadDirection::Southbound : DisallowedRoadDirection::Northbound)) return INVALID_TILE;
	const TileIndex n = TileAddByDiagDir(t, d);
	if (!Map::IsStored(n) || !GetAnyRoadBits(n, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(d)))) return INVALID_TILE;
	return n;
}

/**
 * Call a function for every road tile a car can drive to from a road tile.
 * @param t The road tile.
 * @param back Tile the car comes from, that is of no interest.
 * @param f The function: gets the tile and how many tiles away it is.
 */
template <typename F>
static void ForEachCarExit(TileIndex t, TileIndex back, F &&f)
{
	if (IsTileType(t, TileType::TunnelBridge) && GetTunnelBridgeTransportType(t) == TransportType::Road) {
		const TileIndex other = GetOtherTunnelBridgeEnd(t);
		if (other != back) f(other, GetTunnelBridgeLength(t, other) + 1);
	}
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		const TileIndex n = GetCarExit(t, d);
		if (n != INVALID_TILE && n != back) f(n, 1U);
	}
}

/**
 * Find a way for a long trip, over the roads there are now, whoever owns them. One way roads are respected.
 * @param from The start: a road tile.
 * @param to Where to go.
 * @param company When it is a company, the way uses its roads where it can.
 * @return The way; its length is 0 when there is none that makes sense.
 */
RoadTrip FindRoadTrip(TileIndex from, TileIndex to, CompanyID company)
{
	static constexpr size_t MAX_NODES = 60000; ///< Road tiles looked at.
	static constexpr uint TOLL_TILES = 10; ///< A toll booth is worth this detour.
	struct Node {
		TileIndex parent; ///< Tile before it.
		uint32_t cost; ///< Tiles from the start, and the detours for tolls.
		uint32_t length; ///< Tiles from the start.
		bool done; ///< Its cost is final.
	};

	RoadTrip trip;
	if (!IsCarRoad(from) || !IsCarRoad(to) || from == to) return trip;
	/* A tile of somebody else is worth a detour of some tiles on the roads of the company. */
	const uint other = company == CompanyID::Invalid() ? 1 : 4;
	auto is_own = [company](TileIndex t) { return company != CompanyID::Invalid() && !IsTileType(t, TileType::Station) && GetRoadOwner(t, RoadTramType::Road) == company; };
	const uint limit = (DistanceManhattan(from, to) * 2 + 60) * other;
	std::unordered_map<uint32_t, Node> nodes;
	/* What it costs at least, what is still to come of that, and the tile. */
	using Entry = std::tuple<uint32_t, uint32_t, uint32_t>;
	std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
	nodes[from.base()] = {INVALID_TILE, 0, 0, false};
	open.emplace(DistanceManhattan(from, to), DistanceManhattan(from, to), from.base());
	while (!open.empty()) {
		const TileIndex tile{std::get<2>(open.top())};
		open.pop();
		Node &node = nodes.at(tile.base());
		if (node.done) continue;
		node.done = true;
		const Node cur = node;
		if (tile == to) {
			trip.length = cur.length;
			for (TileIndex t = tile; t != INVALID_TILE; t = nodes.at(t.base()).parent) {
				if (GetTollBooth(t) != nullptr) trip.booths.push_back(t);
				const Node &n = nodes.at(t.base());
				if (!is_own(t)) continue;
				trip.own += n.parent == INVALID_TILE ? 1 : n.length - nodes.at(n.parent.base()).length;
				if (IsNormalRoadTile(t) && GetDisallowedRoadDirections(t).Any()) trip.one_way++;
				trip.way.push_back(t);
			}
			return trip;
		}
		if (nodes.size() >= MAX_NODES) return trip;
		ForEachCarExit(tile, cur.parent, [&](TileIndex n, uint length) {
			const uint32_t cost = cur.cost + length * (is_own(n) ? 1 : other) + (GetTollBooth(n) != nullptr ? TOLL_TILES : 0);
			const uint32_t rest = DistanceManhattan(TileOnLayer(n, GetTileLayer(to)), to);
			if (cost + rest > limit) return;
			auto [it, added] = nodes.try_emplace(n.base(), Node{tile, cost, cur.length + length, false});
			if (!added) {
				if (it->second.done || it->second.cost <= cost) return;
				it->second = {tile, cost, cur.length + length, false};
			}
			open.emplace(cost + rest, rest, n.base());
		});
	}
	return trip;
}

/**
 * How long a car takes over a tile, with the traffic of today.
 * @param t The road tile.
 * @return Cost of the tile: 10 for a good and empty road.
 */
static uint GetCarTileCost(TileIndex t)
{
	int speed = CAR_SPEED;
	uint extra = 0;
	if (IsTileType(t, TileType::Station) || IsLevelCrossingTile(t)) {
		speed = CAR_TOWN_SPEED;
		extra = CAR_CROSSING_COST;
	} else if (IsTileType(t, TileType::TunnelBridge)) {
		if (IsBridge(t)) speed = std::min<int>(speed, GetBridgeSpec(GetBridgeType(t))->speed * 2);
	} else if (GetRoadOwner(t, RoadTramType::Road) == OWNER_TOWN) {
		speed = CAR_TOWN_SPEED;
	}
	const uint16_t limit = GetRoadTypeInfo(GetRoadTypeRoad(t))->max_speed;
	if (limit != 0) speed = std::min<int>(speed, limit);
	return CAR_SECOND / std::max(LimitSpeedForTraffic(t, speed), 10) + extra;
}

/**
 * Look for the best way from one tile to others.
 * @param from The start.
 * @param targets Where to go.
 * @param toll_weight What a tenth of the normal fee is worth, in the cost of the way.
 */
void CarSearch::Run(TileIndex from, std::span<const TileIndex> targets, uint toll_weight)
{
	this->Clear();
	this->heap.clear();
	this->saw_toll = false;

	/* Only look at places that are not too far out of the way to one of the towns. */
	auto distance = [](int x, int y, TileIndex t) { return static_cast<uint>(std::abs(x - static_cast<int>(TileX(t))) + std::abs(y - static_cast<int>(TileY(t)))); };
	std::vector<uint> room;
	uint longest = 0;
	for (TileIndex t : targets) {
		const uint direct = DistanceManhattan(from, t);
		room.push_back(direct + direct / 2 + CAR_DETOUR_ROOM);
		longest = std::max(longest, direct);
	}
	auto on_the_way = [&](TileIndex n) {
		const int x = TileX(n), y = TileY(n);
		const uint d = distance(x, y, from);
		for (size_t i = 0; i < targets.size(); i++) {
			if (d + distance(x, y, targets[i]) <= room[i]) return true;
		}
		return false;
	};
	/* A trip that takes this much longer than it should is not made. */
	const uint32_t limit = longest * 45 + 600;

	uint32_t first = this->GetNode(from);
	this->nodes[first].cost = 0;
	this->heap.emplace_back(0, first);
	size_t left = targets.size();
	while (!this->heap.empty() && left > 0) {
		std::ranges::pop_heap(this->heap, std::greater{});
		const auto [cost, cur] = this->heap.back();
		this->heap.pop_back();
		if (this->nodes[cur].done) continue;
		this->nodes[cur].done = true;
		const TileIndex tile = this->nodes[cur].tile;
		if (std::ranges::find(targets, tile) != targets.end()) left--;
		if (cost > limit) break;
		if (this->nodes.size() >= CAR_MAX_NODES) continue;

		const uint tile_cost = GetCarTileCost(tile);
		const TileIndex back = this->nodes[cur].parent == NONE ? INVALID_TILE : this->nodes[this->nodes[cur].parent].tile;
		ForEachCarExit(tile, back, [&](TileIndex n, uint length) {
			if (!on_the_way(n)) return;
			const uint32_t node = this->GetNode(n);
			if (this->nodes[node].done) return;
			uint32_t new_cost = cost + tile_cost * length;
			if (const TollBooth *tb = GetTollBooth(n); tb != nullptr && tb->fee_level != 0) {
				if (tb->fee_level >= TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL) return;
				this->saw_toll = true;
				new_cost += tb->fee_level * toll_weight;
			}
			if (new_cost >= this->nodes[node].cost) return;
			this->nodes[node].cost = new_cost;
			this->nodes[node].parent = cur;
			this->heap.emplace_back(new_cost, node);
			std::ranges::push_heap(this->heap, std::greater{});
		});
	}
	_private_car_stats.searches++;
	_private_car_stats.nodes += this->nodes.size();
}

/**
 * Cars drive inside a town: many in the centre, fewer towards the edge.
 * @param t The town.
 */
void CarSearch::DriveInTown(const Town *t)
{
	this->Clear();
	const uint32_t pop = t->cache.population;
	const uint radius = 4 + IntSqrt(pop) / 4;
	this->nodes[this->GetNode(t->xy)].cost = 0;
	for (uint32_t i = 0; i < this->nodes.size() && this->nodes.size() < CAR_MAX_TOWN_TILES; i++) {
		const CarNode cur = this->nodes[i];
		if (const uint32_t cars = pop / (20 + 4 * cur.cost); cars > 0) CountPrivateCars(cur.tile, cars);
		if (cur.cost >= radius) continue;
		ForEachCarExit(cur.tile, INVALID_TILE, [&](TileIndex n, uint) {
			CarNode &node = this->nodes[this->GetNode(n)];
			node.cost = std::min(node.cost, cur.cost + 1);
		});
	}
}

/**
 * Cars drive along a way, and pay the tolls on it.
 * @param way The tiles, both town centres included.
 * @param cars How many cars would like to go.
 */
static void DriveCars(std::span<const TileIndex> way, uint32_t cars)
{
	uint fees = 0;
	if (!_toll_booths.empty()) {
		for (TileIndex t : way) {
			if (const TollBooth *tb = GetTollBooth(t); tb != nullptr && HasValidTollBooth(t)) fees += tb->fee_level;
		}
	}
	/* The more it costs, the more people stay at home. */
	if (fees >= TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL) return;
	cars = (cars * (TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL - fees) + TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL / 2) / TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL;
	if (cars == 0) return;
	_private_car_stats.trips++;
	_private_car_stats.cars += cars;
	/* Leave out both town centres, they already have their own traffic. */
	for (size_t i = 1; i + 1 < way.size(); i++) {
		CountPrivateCars(way[i], cars);
		if (fees == 0) continue;
		TollBooth *tb = GetTollBooth(way[i]);
		if (tb == nullptr || tb->fee_level == 0 || !HasValidTollBooth(way[i])) continue;
		const Money income = GetTollFee(tb->fee_level) * cars;
		PayInfraFee(InfraKind::Toll, nullptr, tb->owner, income);
		tb->cars_this_year += cars;
		tb->car_income_this_year += income;
		tb->cars_this_month += cars;
		tb->paid_this_month += cars;
		_private_car_stats.paid += cars;
	}
}

/** A town where the cars of another town drive to. */
struct CarDestination {
	uint64_t weight; ///< How much it attracts.
	TownID town; ///< The town.
	TileIndex tile; ///< Its centre.
};

/** The towns that attract the people of a town most, the best first. */
static std::vector<CarDestination> GetCarDestinations(const Town *a)
{
	std::vector<CarDestination> to;
	for (const Town *b : Town::Iterate()) {
		if (b == a || b->cache.population == 0) continue;
		const uint d = DistanceManhattan(a->xy, b->xy);
		if (d > CAR_MAX_DISTANCE || !IsCarRoad(b->xy)) continue;
		to.push_back({uint64_t{b->cache.population} * 256 / (d + 16) + 1, b->index, b->xy});
	}
	std::ranges::sort(to, [](const CarDestination &x, const CarDestination &y) { return x.weight != y.weight ? x.weight > y.weight : x.town < y.town; });
	if (to.size() > CAR_DESTINATIONS) to.resize(CAR_DESTINATIONS);
	return to;
}

/** How many of the travellers of a town choose a destination. */
static uint32_t GetCarsTo(uint32_t travellers, uint64_t weight, uint64_t total)
{
	return static_cast<uint32_t>((travellers * weight + total / 2) / total);
}

/**
 * The cars that want to drive between two towns, and how good their way is today.
 * @param from One town.
 * @param dest The other town.
 */
CarDemand GetCarDemand(TownID from, TownID dest)
{
	CarDemand demand;
	const Town *a = Town::GetIfValid(from), *b = Town::GetIfValid(dest);
	if (a == nullptr || b == nullptr || a == b || !IsCarRoad(a->xy) || !IsCarRoad(b->xy)) return demand;
	for (const auto &[t, other] : {std::pair{a, b}, std::pair{b, a}}) {
		uint64_t total = 0, weight = 0;
		for (const CarDestination &d : GetCarDestinations(t)) {
			total += d.weight;
			if (d.town == other->index) weight = d.weight;
		}
		if (weight != 0) demand.cars += GetCarsTo(t->cache.population / CAR_PEOPLE_PER_TRIP, weight, total);
	}
	if (demand.cars == 0) return demand;
	static CarSearch search;
	const PrivateCarStats stats = _private_car_stats;
	search.Run(a->xy, std::span(&b->xy, 1), CAR_THRIFTY);
	_private_car_stats = stats;
	demand.cost = search.GetCost(b->xy);
	return demand;
}

/**
 * The cars of one town for this month: inside the town, and to the towns that attract its people most.
 * Big and close towns attract more people. Everybody takes the way that is best with the speed of the roads,
 * the traffic jams and the tolls; people in a hurry pay a toll sooner than people with time.
 * @param town The town.
 */
void SimulateTownCars(TownID town)
{
	const Town *a = Town::GetIfValid(town);
	if (a == nullptr || a->cache.population == 0 || !IsCarRoad(a->xy)) return;
	static CarSearch search;
	search.DriveInTown(a);

	const uint32_t travellers = a->cache.population / CAR_PEOPLE_PER_TRIP;
	if (travellers == 0) return;
	const std::vector<CarDestination> to = GetCarDestinations(a);
	if (to.empty()) return;

	uint64_t total = 0;
	std::vector<TileIndex> targets;
	for (const CarDestination &d : to) {
		total += d.weight;
		targets.push_back(d.tile);
	}

	auto drive = [&](uint share, uint shares) {
		for (const CarDestination &d : to) {
			const uint32_t cars = GetCarsTo(travellers, d.weight, total);
			const uint32_t part = (cars + share) / shares;
			if (part == 0) continue;
			const std::vector<TileIndex> way = search.GetWay(d.tile);
			if (way.empty()) {
				_private_car_stats.unreachable++;
			} else {
				DriveCars(way, part);
			}
		}
	};
	search.Run(a->xy, targets, CAR_THRIFTY);
	if (!search.saw_toll) {
		drive(0, 1);
	} else {
		drive(0, 2);
		search.Run(a->xy, targets, CAR_HURRIED);
		drive(1, 2);
	}
}

/** Every tick: the towns whose turn it is send out their cars, so the work of the month is spread over it. */
void RunPrivateCarsTick()
{
	const uint day = TimerGameEconomy::ConvertDateToYMD(TimerGameEconomy::date).day - 1;
	const uint slot = day * Ticks::DAY_TICKS + TimerGameEconomy::date_fract;
	if (slot >= CAR_SLOTS) return;
	const size_t towns = Town::GetPoolSize();
	for (size_t i = towns * slot / CAR_SLOTS; i < towns * (slot + 1) / CAR_SLOTS; i++) SimulateTownCars(static_cast<TownID>(static_cast<uint16_t>(i)));
}

/** The cars of all towns at once, for tests. */
void SimulateAllPrivateCars()
{
	for (size_t i = 0; i < Town::GetPoolSize(); i++) SimulateTownCars(static_cast<TownID>(static_cast<uint16_t>(i)));
}
