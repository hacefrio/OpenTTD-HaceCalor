/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll.h Toll booths on company roads: road vehicles of other companies pay, and simulated private traffic pays too. */

#ifndef ROAD_TOLL_H
#define ROAD_TOLL_H

#include <unordered_map>

#include "economy_type.h"
#include "company_type.h"
#include "tile_type.h"
#include "town_type.h"
#include "misc/history_type.hpp"

#include <map>
#include <set>

struct RoadVehicle;
struct TileInfo;

static constexpr uint8_t TOLL_DEFAULT_LEVEL = 10; ///< Fee level of a new booth: the normal fee.
static constexpr uint8_t TOLL_MAX_LEVEL = 100; ///< Highest fee level: ten times the normal fee.
/** Who pays which fee at a toll booth. */
enum class TollFeeKind : uint8_t {
	Cars = 0, ///< Simulated private cars.
	Buses = 1, ///< Buses of other companies (road vehicles carrying passengers).
	Trucks = 2, ///< Trucks of other companies (all other road vehicles).
	End,
	All = End, ///< Command only: set the fee for everybody.
};
/** The normal fee level of each kind: trucks pay twice as much. */
static constexpr uint8_t TOLL_NORMAL_LEVEL[] = {10, 10, 20};
static constexpr uint8_t TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL = 40; ///< From this fee level on, no private car pays the toll.

/** One month of traffic at a toll booth. */
struct TollHistory {
	uint32_t traffic = 0; ///< Road vehicles and private cars that passed.
	uint32_t paid = 0; ///< Of them, those that paid.
};

/** A toll booth on a straight piece of company road. */
struct TollBooth {
	TileIndex tile = INVALID_TILE; ///< Where the booth is.
	Owner owner = INVALID_OWNER; ///< Company that gets the money.
	uint8_t fee_level = TOLL_DEFAULT_LEVEL; ///< Fee of private cars in tenths of the unit fee; 0 is free.
	uint8_t bus_fee_level = TOLL_NORMAL_LEVEL[1]; ///< Fee of buses of other companies.
	uint8_t truck_fee_level = TOLL_NORMAL_LEVEL[2]; ///< Fee of trucks of other companies.

	/** The fee level of one kind. */
	uint8_t GetLevel(TollFeeKind kind) const
	{
		switch (kind) {
			case TollFeeKind::Buses: return this->bus_fee_level;
			case TollFeeKind::Trucks: return this->truck_fee_level;
			default: return this->fee_level;
		}
	}
	/** Set the fee level of one kind. */
	void SetLevel(TollFeeKind kind, uint8_t level)
	{
		switch (kind) {
			case TollFeeKind::Buses: this->bus_fee_level = level; break;
			case TollFeeKind::Trucks: this->truck_fee_level = level; break;
			default: this->fee_level = level; break;
		}
	}

	uint32_t vehicles_this_year = 0; ///< Vehicles of other companies that paid this year.
	uint32_t vehicles_last_year = 0; ///< Vehicles of other companies that paid last year.
	Money vehicle_income_this_year = 0; ///< Money paid by other companies this year.
	Money vehicle_income_last_year = 0; ///< Money paid by other companies last year.
	uint32_t cars_this_year = 0; ///< Simulated private cars that paid this year.
	uint32_t cars_last_year = 0; ///< Simulated private cars that paid last year.
	Money car_income_this_year = 0; ///< Money paid by private cars this year.
	Money car_income_last_year = 0; ///< Money paid by private cars last year.

	uint32_t cars_this_month = 0; ///< Simulated private cars that paid so far this month.
	uint32_t cars_last_month = 0; ///< Simulated private cars that paid in the last full month.
	uint32_t paid_this_month = 0; ///< Vehicles and cars that paid so far this month.
	HistoryData<TollHistory> history{}; ///< Traffic of each month, for the graph.
	ValidHistoryMask history_valid = 0; ///< Mask of valid history records.
	std::array<uint32_t, HISTORY_RECORDS> saved_traffic{}; ///< Only while saving and loading: #history traffic.
	std::array<uint32_t, HISTORY_RECORDS> saved_paid{}; ///< Only while saving and loading: #history paid.
};

/** What a booth sees of the road network around it. */
struct TollTraffic {
	uint32_t population_a = 0; ///< People in the towns reached on one side.
	uint32_t population_b = 0; ///< People in the towns reached on the other side.
	TownID biggest_a = TownID::Invalid(); ///< Biggest town on one side.
	TownID biggest_b = TownID::Invalid(); ///< Biggest town on the other side.
	uint other_booths = 0; ///< Other toll booths in the same road network.
};

using TollBoothMap = std::map<TileIndex, TollBooth>;
extern TollBoothMap _toll_booths;

Money GetTollUnitFee();
Money GetTollFee(uint8_t fee_level);
Money GetTollBoothCost();
Money GetTollRoadValue(TileIndex tile, uint &booths);
bool IsTollBoothSite(TileIndex tile, Owner owner);
TollBooth *GetTollBooth(TileIndex tile);
bool HasValidTollBooth(TileIndex tile);
TollTraffic GetTollTraffic(TileIndex tile);

void ChargeRoadToll(RoadVehicle *v, TileIndex tile);
TollFeeKind GetTollFeeKind(const RoadVehicle *v);
int GetTollPathPenalty(TileIndex tile, const RoadVehicle *v);
int GetTollTownRatingChange(const TollBooth &tb);
struct Town *GetTollTown(TileIndex tile);
void RemoveTollBooth(TileIndex tile);
void ChangeTollBoothOwner(TileIndex tile, Owner old_owner, Owner new_owner);
void TollMonthlyLoop();
void DrawTollBooth(const TileInfo *ti);
void ShowTollBoothWindow(TileIndex tile);

/** Road vehicles counted on one tile. */
struct RoadTraffic {
	uint32_t this_month = 0; ///< Vehicles so far this month.
	uint32_t last_month = 0; ///< Vehicles in the last full month.
	uint32_t cars_this_month = 0; ///< Of them, private cars so far this month.
	uint32_t cars_last_month = 0; ///< Of them, private cars in the last full month.
};
using RoadTrafficMap = std::unordered_map<TileIndex, RoadTraffic>;
extern RoadTrafficMap _road_traffic;
void UpdateBusyRoads();

static constexpr uint32_t ROAD_JAM_TRAFFIC = 200; ///< From this many vehicles a month on a road tile, road vehicles slow down to three quarters.
static constexpr uint32_t ROAD_HEAVY_JAM_TRAFFIC = 400; ///< From this many vehicles a month, road vehicles drive at half speed.

void CountRoadTraffic(TileIndex tile, uint32_t amount = 1);
void CountPrivateCars(TileIndex tile, uint32_t amount);
int LimitSpeedForTraffic(TileIndex tile, int max_speed);
void ShowTollGraph(TileIndex tile);
uint32_t GetRoadTraffic(TileIndex tile);
void RoadTrafficMonthlyLoop();

#endif /* ROAD_TOLL_H */
