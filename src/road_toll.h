/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll.h Toll booths on company roads: road vehicles of other companies pay, and simulated private traffic pays too. */

#ifndef ROAD_TOLL_H
#define ROAD_TOLL_H

#include "economy_type.h"
#include "company_type.h"
#include "tile_type.h"
#include "town_type.h"

#include <map>
#include <set>

struct RoadVehicle;
struct TileInfo;

static constexpr uint8_t TOLL_DEFAULT_LEVEL = 10; ///< Fee level of a new booth: the normal fee.
static constexpr uint8_t TOLL_MAX_LEVEL = 100; ///< Highest fee level: ten times the normal fee.
static constexpr uint8_t TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL = 40; ///< From this fee level on, no private car pays the toll.

/** A toll booth on a straight piece of company road. */
struct TollBooth {
	TileIndex tile = INVALID_TILE; ///< Where the booth is.
	Owner owner = INVALID_OWNER; ///< Company that gets the money.
	uint8_t fee_level = TOLL_DEFAULT_LEVEL; ///< Fee in tenths of the normal fee; 0 is free.

	uint32_t vehicles_this_year = 0; ///< Vehicles of other companies that paid this year.
	uint32_t vehicles_last_year = 0; ///< Vehicles of other companies that paid last year.
	Money vehicle_income_this_year = 0; ///< Money paid by other companies this year.
	Money vehicle_income_last_year = 0; ///< Money paid by other companies last year.
	uint32_t cars_this_year = 0; ///< Simulated private cars that paid this year.
	uint32_t cars_last_year = 0; ///< Simulated private cars that paid last year.
	Money car_income_this_year = 0; ///< Money paid by private cars this year.
	Money car_income_last_year = 0; ///< Money paid by private cars last year.
};

/** What a booth sees of the road network around it. */
struct TollTraffic {
	uint32_t population_a = 0; ///< People in the towns reached on one side.
	uint32_t population_b = 0; ///< People in the towns reached on the other side.
	TownID biggest_a = TownID::Invalid(); ///< Biggest town on one side.
	TownID biggest_b = TownID::Invalid(); ///< Biggest town on the other side.
	uint other_booths = 0; ///< Other toll booths in the same road network; they share the traffic.
	uint32_t cars = 0; ///< Private cars a month at the current fee.
	uint32_t cars_free = 0; ///< Private cars a month if the road were free.
};

using TollBoothMap = std::map<TileIndex, TollBooth>;
extern TollBoothMap _toll_booths;

Money GetTollUnitFee();
Money GetTollFee(uint8_t fee_level);
Money GetTollBoothCost();
bool IsTollBoothSite(TileIndex tile, Owner owner);
TollBooth *GetTollBooth(TileIndex tile);
bool HasValidTollBooth(TileIndex tile);
TollTraffic GetTollTraffic(TileIndex tile, uint8_t fee_level);
uint32_t GetPrivateCars(uint32_t population_a, uint32_t population_b, uint8_t fee_level, uint other_booths);

void ChargeRoadToll(RoadVehicle *v, TileIndex tile);
int GetTollPathPenalty(TileIndex tile, Owner owner);
void RemoveTollBooth(TileIndex tile);
void ChangeTollBoothOwner(TileIndex tile, Owner old_owner, Owner new_owner);
void TollMonthlyLoop();
void DrawTollBooth(const TileInfo *ti);
void ShowTollBoothWindow(TileIndex tile);

#endif /* ROAD_TOLL_H */
