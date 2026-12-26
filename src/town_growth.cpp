/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_growth.cpp Towns that grow with the quality of their transport, the ranks of towns, and their tall buildings. */

#include "stdafx.h"
#include "town_growth.h"
#include "core/backup_type.hpp"
#include "bridge_map.h"
#include "cargotype.h"
#include "company_func.h"
#include "core/random_func.hpp"
#include "elevated.h"
#include "gameplay.h"
#include "genworld.h"
#include "landscape.h"
#include "linkgraph/linkgraph.h"
#include "newgrf_house.h"
#include "news_func.h"
#include "openttd.h"
#include "road_toll.h"
#include "settings_type.h"
#include "station_base.h"
#include "station_kdtree.h"
#include "strings_func.h"
#include "town.h"
#include "town_map.h"
#include "underground_economy.h"
#include "window_func.h"

#include "table/strings.h"

#include "safeguards.h"

/* ---- Tall buildings: what they are ---- */

/** What makes one tall building different from another. */
struct TowerInfo {
	StringID name; ///< Name.
	uint16_t population; ///< People in it.
	uint8_t mail; ///< Mail, for each tile.
	TownRank rank; ///< The smallest town that has them.
};

static const TowerInfo _tower_info[TOWER_KINDS] = {
	{STR_TOWN_BUILDING_TOWER_OFFICES, 280, 60, TownRank::City},
	{STR_TOWN_BUILDING_TOWER_APARTMENTS, 420, 50, TownRank::BigCity},
	{STR_TOWN_BUILDING_TOWER_GLASS, 380, 90, TownRank::BigCity},
	{STR_TOWN_BUILDING_TOWER_LOOKOUT, 450, 80, TownRank::Metropolis},
	{STR_TOWN_BUILDING_TOWER_SKYSCRAPER, 1500, 90, TownRank::Metropolis},
	{STR_TOWN_BUILDING_TOWER_FINANCIAL, 1300, 110, TownRank::Metropolis},
};

static std::array<HouseSpec, TOWER_TILES> _tower_specs; ///< The tiles of the tall buildings.

/** Fill the properties of the tall buildings, once the cargoes are known. */
void ResetTowers()
{
	for (uint kind = 0; kind < TOWER_KINDS; kind++) {
		const TowerInfo &info = _tower_info[kind];
		const uint tiles = kind < TOWER_LARGE ? 1 : 4;
		for (uint i = 0; i < tiles; i++) {
			HouseSpec &hs = _tower_specs[GetTowerHouse(kind) - TOWER_HOUSE_BASE + i];
			hs = {};
			hs.min_year = CalendarTime::MIN_YEAR;
			hs.max_year = CalendarTime::MAX_YEAR;
			hs.population = i == 0 ? info.population : 0;
			hs.removal_cost = 255;
			hs.building_name = info.name;
			hs.remove_rating_decrease = i == 0 ? 400 : 0;
			hs.mail_generation = info.mail;
			std::ranges::fill(hs.accepts_cargo, INVALID_CARGO);
			const CargoLabel labels[] = {CT_PASSENGERS, CT_MAIL, CT_GOODS};
			const uint8_t acceptance[] = {8, 4, 4};
			for (uint j = 0; j < std::size(acceptance); j++) {
				hs.accepts_cargo_label[j] = labels[j];
				hs.cargo_acceptance[j] = acceptance[j];
				hs.accepts_cargo[j] = GetCargoTypeByLabel(hs.accepts_cargo_label[j]);
			}
			if (i == 0) hs.building_flags = {tiles == 1 ? BuildingFlag::Size1x1 : BuildingFlag::Size2x2};
			hs.enabled = true;
			hs.grf_prop = SubstituteGRFFileProps(INVALID_HOUSE_ID);
			hs.class_id = HOUSE_NO_CLASS;
			hs.minimum_life = 255;
		}
	}
}

/** The properties of a tile of a tall building. */
HouseSpec *GetTowerSpec(HouseID house)
{
	static HouseSpec empty = {};
	const uint index = house - TOWER_HOUSE_BASE;
	return index < TOWER_TILES ? &_tower_specs[index] : &empty;
}

/**
 * The house number that belongs to these properties.
 * @return The number, or #INVALID_HOUSE_ID when it is no tall building.
 */
HouseID GetTowerIndex(const HouseSpec *hs)
{
	const HouseSpec *first = _tower_specs.data();
	if (std::less<>{}(hs, first) || !std::less<>{}(hs, first + TOWER_TILES)) return INVALID_HOUSE_ID;
	return static_cast<HouseID>(TOWER_HOUSE_BASE + (hs - first));
}

/* ---- Ranks and scores ---- */

/** The rank of a town with this many inhabitants. */
TownRank GetPopulationRank(uint32_t population)
{
	uint rank = 0;
	while (rank + 1 < TOWN_RANK_POPULATION.size() && population >= TOWN_RANK_POPULATION[rank + 1]) rank++;
	return static_cast<TownRank>(rank);
}

/** The rank of a town. */
TownRank GetTownRank(const Town *t)
{
	return t->rank < TownRank::End ? t->rank : GetPopulationRank(t->cache.population);
}

/** Does a station have passengers that are picked up now and then? */
static bool HasPassengerService(const Station *st)
{
	for (const CargoSpec *cs : CargoSpec::town_production_cargoes[TownProductionEffect::Passengers]) {
		if (st->goods[cs->Index()].HasRating()) return true;
	}
	return false;
}

/** Add up how good the transport of a town is. */
TownService GetTownService(Town *t)
{
	TownService s;
	const TownRank rank = GetTownRank(t);

	uint64_t produced = 0, transported = 0;
	for (const CargoSpec *cs : CargoSpec::town_production_cargoes[TownProductionEffect::Passengers]) {
		auto it = t->GetCargoSupplied(cs->Index());
		if (it == t->supplied.end()) continue;
		produced += it->history[LAST_MONTH].production;
		transported += it->history[LAST_MONTH].transported;
	}
	if (produced > 0) s.carried = static_cast<uint>(std::min<uint64_t>(100, transported * 100 / produced));

	uint ratings = 0, rated = 0;
	std::set<TownID> reached;
	for (const Station *st : Station::Iterate()) {
		if (st->town != t) continue;
		bool counted = false;
		for (const CargoSpec *cs : CargoSpec::town_production_cargoes[TownProductionEffect::Passengers]) {
			const GoodsEntry &ge = st->goods[cs->Index()];
			if (!ge.HasRating()) continue;
			ratings += ToPercent8(ge.rating);
			rated++;
			if (!counted) s.stations++;
			counted = true;
			const LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
			if (lg == nullptr || ge.node >= lg->Size()) continue;
			for (const auto &edge : (*lg)[ge.node].edges) {
				if (edge.dest_node >= lg->Size() || edge.capacity == 0) continue;
				const Station *to = Station::GetIfValid((*lg)[edge.dest_node].station);
				if (to != nullptr && to->town != t) reached.insert(to->town->index);
			}
		}
	}
	if (rated > 0) s.rating = ratings / rated;
	s.destinations = static_cast<uint>(reached.size());
	s.wanted_destinations = std::clamp<uint>(static_cast<uint>(Town::GetNumItems()) - 1, 1, 2 + 2 * to_underlying(rank));

	for (StationID id : GetStationsNearTown(t)) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr || !st->facilities.Test(StationFacility::Train) || !HasPassengerService(st)) continue;
		s.rail = true;
		if (st->train_station.tile != INVALID_TILE && GetTileLayer(st->train_station.tile) != MAP_LAYER_SURFACE) s.metro = true;
	}

	if (!_road_traffic.empty()) {
		for (TileIndex tile : TileArea(t->xy, 1, 1).Expand(6)) {
			if (GetRoadTraffic(tile) >= ROAD_HEAVY_JAM_TRAFFIC) s.jams++;
		}
	}

	s.carried_points = TOWN_SCORE_CARRIED * std::min(s.carried, TOWN_FULL_CARRIED) / TOWN_FULL_CARRIED;
	s.destination_points = TOWN_SCORE_DESTINATIONS * std::min(s.destinations, s.wanted_destinations) / s.wanted_destinations;
	s.service_points = TOWN_SCORE_SERVICE * std::min(s.rating, TOWN_FULL_RATING) / TOWN_FULL_RATING;
	s.score = s.carried_points + s.destination_points + s.service_points;
	s.jam_points = std::min({s.jams / TOWN_JAMS_PER_POINT, TOWN_SCORE_JAMS, s.score});
	s.score -= s.jam_points;
	s.lacks_transport = (rank == TownRank::BigCity && !s.rail) || (rank == TownRank::Metropolis && !s.metro);
	if (s.lacks_transport) s.score = std::min(s.score, TOWN_SCORE_LIMIT);
	return s;
}

/**
 * How long a small town with this score takes to grow, in the unit of the original table:
 * there it goes from 420 with one station to 100 with five or more.
 * @param score The score of its transport.
 * @return The time to grow.
 */
uint GetScoreGrowthRate(uint score)
{
	static constexpr std::pair<uint, uint> POINTS[] = {{0, 420}, {20, 340}, {40, 220}, {60, 120}, {80, 80}, {100, 60}};
	for (size_t i = 1; i < std::size(POINTS); i++) {
		const auto [s1, r1] = POINTS[i];
		const auto [s0, r0] = POINTS[i - 1];
		if (score <= s1) return r0 - (r0 - r1) * (score - s0) / (s1 - s0);
	}
	return POINTS[std::size(POINTS) - 1].second;
}

/** Which houses of a town are close to a station with passengers. */
TownCoverage GetTownCoverage(const Town *t)
{
	TownCoverage c;
	std::vector<const Station *> stations;
	for (const Station *st : t->stations_near) if (HasPassengerService(st)) stations.push_back(st);

	std::array<uint, 4> missing{}; // N, E, S, W.
	const uint radius = IntSqrt(t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownEdge)]) + 4;
	for (TileIndex tile : TileArea(t->xy, 1, 1).Expand(radius)) {
		if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != t->index) continue;
		c.houses++;
		if (std::ranges::any_of(stations, [tile](const Station *st) { return st->TileIsInCatchment(tile); })) {
			c.covered++;
			continue;
		}
		const int dx = static_cast<int>(TileX(tile)) - static_cast<int>(TileX(t->xy)), dy = static_cast<int>(TileY(tile)) - static_cast<int>(TileY(t->xy));
		const int down = dx + dy, right = dy - dx;
		missing[abs(down) >= abs(right) ? (down < 0 ? 0 : 2) : (right > 0 ? 1 : 3)]++;
	}
	static constexpr Direction DIRECTIONS[] = {Direction::N, Direction::E, Direction::S, Direction::W};
	if (c.covered < c.houses) c.worst = DIRECTIONS[std::distance(missing.begin(), std::ranges::max_element(missing))];
	return c;
}

/** Once a month: the score of the town, and whether its rank has changed. */
void UpdateTownService(Town *t)
{
	if (!_gameplay_options.town_growth) {
		t->growth_score = TOWN_SCORE_UNKNOWN;
		return;
	}

	const uint32_t population = t->cache.population;
	const TownRank now = GetPopulationRank(population);
	if (t->rank >= TownRank::End) {
		t->rank = now; // Seen for the first time: that is no news.
	} else if (now > t->rank) {
		t->rank = now;
		AddNewsItem(GetEncodedString(STR_NEWS_TOWN_RANK_VILLAGE + to_underlying(now), t->index), NewsType::General, NewsStyle::Normal, {}, t->index);
	} else if (now < t->rank && population < TOWN_RANK_POPULATION[to_underlying(t->rank)] * 9 / 10) {
		t->rank = now; // Only when it is really smaller, so it does not go up and down all the time.
	}
	t->growth_score = static_cast<uint8_t>(GetTownService(t).score);
	InvalidateWindowData(WindowClass::TownGrowth, t->index);
}

/* ---- Which houses are built where ---- */

/** Do trains with passengers stop close to a tile, on any layer? */
bool HasTrainsNearby(const Town *t, TileIndex tile)
{
	static constexpr int REACH = 4;
	if (std::ranges::none_of(t->stations_near, [](const Station *st) { return st->facilities.Test(StationFacility::Train); })) return false;
	const int x = TileX(tile), y = TileY(tile);
	return std::ranges::any_of(t->stations_near, [&](const Station *st) {
		if (!st->facilities.Test(StationFacility::Train) || st->train_station.tile == INVALID_TILE || !HasPassengerService(st)) return false;
		const int x0 = TileX(st->train_station.tile), y0 = TileY(st->train_station.tile);
		const int x1 = x0 + st->train_station.w - 1, y1 = y0 + st->train_station.h - 1;
		return std::max({x0 - x, x - x1, 0}) + std::max({y0 - y, y - y1, 0}) <= REACH;
	});
}

/**
 * How likely a town builds a house: high ones close to the trains, and none that are too high for the size of the town.
 * @param hs The house.
 * @param rank The rank of the town.
 * @param trains Whether trains stop close by.
 * @return The probability, not zero if the house has one.
 */
uint GetHouseWeight(const HouseSpec &hs, TownRank rank, bool trains)
{
	static constexpr uint LIMITS[] = {80, 150, UINT_MAX, UINT_MAX, UINT_MAX}; ///< People in one building, for each rank.
	const uint weight = hs.probability * 8U;
	if (hs.population > LIMITS[to_underlying(rank)]) return weight / 8;
	if (hs.population >= 100) return trains ? weight * 3 : weight;
	return trains && rank >= TownRank::City && hs.population < 60 ? weight / 3 : weight;
}

/* ---- Tall buildings: where they are built ---- */

/** How many tall buildings a town of this size has. */
uint GetTowersAllowed(const Town *t)
{
	const TownRank rank = GetTownRank(t);
	if (rank < TownRank::City) return 0;
	return 1 + (t->cache.population - std::min(t->cache.population, TOWN_RANK_POPULATION[to_underlying(TownRank::City)])) / 2'500;
}

/** May a town replace what is on this tile by a tall building? */
static bool CanBecomeTower(const Town *t, TileIndex tile, int z)
{
	if (!IsValidTile(tile) || IsSteepSlope(GetTileSlope(tile)) || GetTileMaxZ(tile) != z) return false;
	if (IsBridgeAbove(tile) || IsElevatedAbove(tile)) return false;
	if (!IsTileType(tile, TileType::House)) return IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees);
	if (GetTownIndex(tile) != t->index || !CanDeleteHouse(tile)) return false;
	HouseID house = GetHouseType(tile);
	if (IsTowerHouse(house)) return false;
	const TileIndex north = tile + GetHouseNorthPart(house);
	const HouseSpec *hs = HouseSpec::Get(house);
	return IsHouseCompleted(north) && hs->population < 200 && !hs->building_flags.Any({BuildingFlag::IsChurch, BuildingFlag::IsStadium});
}

/**
 * Let a town replace low houses by a tall building, close to its trains or in its centre.
 * @param t The town.
 * @return True when it was started.
 */
bool BuildTownTower(Town *t)
{
	if (_settings_game.game_creation.landscape == LandscapeType::Toyland) return false;
	AutoRestoreBackup cur_company(_current_company, OWNER_TOWN);

	/* The tallest its rank allows, or something simpler. */
	const TownRank rank = GetTownRank(t);
	uint kinds = 0;
	while (kinds < TOWER_KINDS && _tower_info[kinds].rank <= rank) kinds++;
	if (kinds == 0) return false;

	/* Around the centre, or around a station with trains. */
	std::vector<TileIndex> places{t->xy};
	for (const Station *st : t->stations_near) {
		if (!st->facilities.Test(StationFacility::Train) || st->train_station.tile == INVALID_TILE || !HasPassengerService(st)) continue;
		const TileIndex middle = TileOnLayer(TileAddXY(st->train_station.tile, st->train_station.w / 2, st->train_station.h / 2), MAP_LAYER_SURFACE);
		if (DistanceSquare(middle, t->xy) < t->cache.squared_town_zone_radius[to_underlying(HouseZone::TownOutskirt)]) places.push_back(middle);
	}
	const int reach = 3 + static_cast<int>(to_underlying(rank));
	const TileIndex place = places[Chance16(1, 2) ? 0 : RandomRange(static_cast<uint32_t>(places.size()))];

	/* Every place that is free, for a small one and for a large one. */
	std::array<std::vector<TileIndex>, 2> found;
	for (TileIndex tile : TileArea(place, 1, 1).Expand(reach)) {
		if (!IsTileType(tile, TileType::House)) continue; // There is a road to every house, so to this place too.
		if (TileX(tile) + 2 >= Map::MaxX() || TileY(tile) + 2 >= Map::MaxY()) continue;
		const int z = GetTileMaxZ(tile);
		if (!CanBecomeTower(t, tile, z)) continue;
		found[0].push_back(tile);
		bool free = true;
		for (TileIndex other : TileArea(tile, 2, 2)) free = free && CanBecomeTower(t, other, z);
		if (free) found[1].push_back(tile);
	}
	if (found[1].empty()) kinds = std::min(kinds, TOWER_LARGE);
	if (!found[0].empty()) {
		const uint kind = RandomRange(kinds);
		const uint size = kind < TOWER_LARGE ? 1 : 2;
		const auto &choice = found[size - 1];
		const TileIndex tile = choice[RandomRange(static_cast<uint32_t>(choice.size()))];
		const TileArea area(tile, size, size);

		for (TileIndex other : area) {
			if (IsTileType(other, TileType::House)) ClearTownHouse(t, other); else DoClearSquare(other);
		}
		PlaceTownHouse(t, tile, GetTowerHouse(kind));
		if (kind >= TOWER_LARGE) AddNewsItem(GetEncodedString(STR_NEWS_TOWN_SKYSCRAPER, t->index, _tower_info[kind].name), NewsType::General, NewsStyle::Small, {}, tile);
		return true;
	}
	return false;
}
