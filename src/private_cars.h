/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file private_cars.h Simulated private cars: they are numbers and not vehicles, but they choose their way and pay tolls. */

#ifndef PRIVATE_CARS_H
#define PRIVATE_CARS_H

#include "company_type.h"
#include "direction_type.h"
#include "tile_type.h"
#include "town_type.h"

/** What the simulation did, for tests and measurements. */
struct PrivateCarStats {
	uint trips = 0; ///< Pairs of towns with cars between them.
	uint unreachable = 0; ///< Pairs of towns without a sensible road.
	uint searches = 0; ///< Searches for a way.
	uint64_t nodes = 0; ///< Road tiles looked at.
	uint64_t cars = 0; ///< Cars that left their town.
	uint64_t paid = 0; ///< Times a car paid a toll.
};
extern PrivateCarStats _private_car_stats;

TileIndex GetCarExit(TileIndex t, DiagDirection d);

/** A way over the roads there are. */
struct RoadTrip {
	uint length = 0; ///< Tiles from one end to the other; 0 when there is no way.
	std::vector<TileIndex> booths; ///< The toll booths on it.
	uint own = 0; ///< Tiles of it on roads of the company that was asked for.
	uint one_way = 0; ///< Tiles of those that are one way roads.
	std::vector<TileIndex> way; ///< The road tiles of the company on it, from the end to the start.
};
/** The cars that want to drive between two towns. */
struct CarDemand {
	uint cars = 0; ///< Cars a month, both ways together, when there is a good way without tolls.
	uint cost = 0; ///< How long the best way takes today with its tolls: 10 for a tile of good road; 0 when there is none.
};
CarDemand GetCarDemand(TownID a, TownID b);
RoadTrip FindRoadTrip(TileIndex from, TileIndex to, CompanyID company = CompanyID::Invalid());
void SimulateTownCars(TownID town);
void RunPrivateCarsTick();
void SimulateAllPrivateCars();

struct DrawPixelInfo;
void ViewportAddPrivateCars(DrawPixelInfo *dpi);
void CountViewCarTick();
void ResetViewCars();
uint GetViewCarCount();

#endif /* PRIVATE_CARS_H */
