/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_growth.h Towns that grow with the quality of their transport, the ranks of towns, and their tall buildings. */

#ifndef TOWN_GROWTH_H
#define TOWN_GROWTH_H

#include "house.h"
#include "direction_type.h"
#include "town_rank_type.h"
#include "town_type.h"
#include <array>

/** Inhabitants a town needs for each rank. */
static constexpr std::array<uint32_t, to_underlying(TownRank::End)> TOWN_RANK_POPULATION = {0, 1'000, 5'000, 10'000, 25'000};

static constexpr uint TOWN_SCORE_CARRIED = 45; ///< Most points for the part of the passengers that is carried.
static constexpr uint TOWN_SCORE_DESTINATIONS = 30; ///< Most points for the towns that are reached directly.
static constexpr uint TOWN_SCORE_SERVICE = 25; ///< Most points for the service at the stations.
static constexpr uint TOWN_SCORE_JAMS = 15; ///< Most points lost for jams in the centre.
static constexpr uint TOWN_FULL_CARRIED = 50; ///< Percentage of the passengers to carry for all points.
static constexpr uint TOWN_FULL_RATING = 60; ///< Average rating for all points.
static constexpr uint TOWN_JAMS_PER_POINT = 5; ///< Jammed tiles that cost a point.
static constexpr uint TOWN_SCORE_LIMIT = 60; ///< Best score of a big town that lacks the transport it wants.

/** How good the transport of a town is. */
struct TownService {
	uint carried = 0; ///< Percentage of the passengers of last month that was carried.
	uint destinations = 0; ///< Towns that are reached directly.
	uint wanted_destinations = 1; ///< Towns it wants to reach directly.
	uint rating = 0; ///< Average rating of the stations with passengers, in percent.
	uint stations = 0; ///< Stations with passengers.
	uint jams = 0; ///< Tiles with a heavy traffic jam in the centre.
	bool rail = false; ///< Trains stop here.
	bool metro = false; ///< Trains stop here below or above the ground.

	uint carried_points = 0; ///< Points for #carried.
	uint destination_points = 0; ///< Points for #destinations.
	uint service_points = 0; ///< Points for #rating.
	uint jam_points = 0; ///< Points lost for #jams.
	bool lacks_transport = false; ///< The rank of the town wants trains or a metro, and there are none.
	uint score = 0; ///< All together, 0 to 100.
};

/** Which houses of a town can reach a station. */
struct TownCoverage {
	uint houses = 0; ///< House tiles of the town.
	uint covered = 0; ///< Those close to a station with passengers.
	Direction worst = Direction::Invalid; ///< Where most of the others are.
};

/** @name Tall buildings
 * They have house numbers of their own at the end, out of reach of NewGRFs, so games with and without NewGRF houses keep theirs.
 * @{ */
static constexpr HouseID TOWER_HOUSE_BASE = NUM_HOUSES - 32; ///< First tile of the first tall building.
static constexpr uint TOWER_KINDS = 6; ///< Number of tall buildings.
static constexpr uint TOWER_TILES = 12; ///< Tiles of all tall buildings.
static constexpr uint TOWER_LARGE = 4; ///< From this one on they cover 2x2 tiles.
/** @} */

/** Is this a tile of one of the tall buildings? */
constexpr bool IsTowerHouse(HouseID house) { return house >= TOWER_HOUSE_BASE; }

/** The house number of the northern tile of a tall building. */
constexpr HouseID GetTowerHouse(uint kind) { return static_cast<HouseID>(TOWER_HOUSE_BASE + (kind < TOWER_LARGE ? kind : TOWER_LARGE + 4 * (kind - TOWER_LARGE))); }

HouseSpec *GetTowerSpec(HouseID house);
HouseID GetTowerIndex(const HouseSpec *hs);
void ResetTowers();

TownRank GetPopulationRank(uint32_t population);
TownRank GetTownRank(const Town *t);
TownService GetTownService(Town *t);
TownCoverage GetTownCoverage(const Town *t);
uint GetScoreGrowthRate(uint score);
void UpdateTownService(Town *t);
uint GetTowersAllowed(const Town *t);
bool BuildTownTower(Town *t);
bool HasTrainsNearby(const Town *t, TileIndex tile);
uint GetHouseWeight(const HouseSpec &hs, TownRank rank, bool trains);

void ShowTownGrowthWindow(TownID town);

#endif /* TOWN_GROWTH_H */
