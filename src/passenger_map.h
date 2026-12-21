/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file passenger_map.h Passengers carried over each place of the map, for the passenger map. */

#ifndef PASSENGER_MAP_H
#define PASSENGER_MAP_H

#include "tile_type.h"
#include <unordered_map>

struct Vehicle;

/** Passengers counted at one place of the map, all levels together. */
struct PassengerTraffic {
	uint32_t this_month = 0; ///< Passengers so far this month.
	uint32_t last_month = 0; ///< Passengers in the last full month.
};
/** Passengers of each place, keyed by the surface tile of the place. */
using PassengerTrafficMap = std::unordered_map<TileIndex, PassengerTraffic>;
extern PassengerTrafficMap _passenger_traffic;

void CountPassengers(const Vehicle *front, TileIndex tile);
uint32_t GetPassengerTraffic(TileIndex tile);
void PassengerTrafficMonthlyLoop();

#endif /* PASSENGER_MAP_H */
