/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file passenger_map.cpp Passengers carried over each place of the map, for the passenger map. */

#include "stdafx.h"
#include "passenger_map.h"
#include "map_func.h"
#include "vehicle_base.h"
#include "cargotype.h"

#include "safeguards.h"

PassengerTrafficMap _passenger_traffic; ///< Passengers carried over each place.

/**
 * A train or road vehicle drives onto a tile: count the passengers on board there.
 * Places count all their levels together, so lines underground and on viaducts show too.
 * @param front The front of the vehicle.
 * @param tile The tile it drives onto.
 */
void CountPassengers(const Vehicle *front, TileIndex tile)
{
	uint32_t passengers = 0;
	for (const Vehicle *u = front; u != nullptr; u = u->Next()) {
		if (u->cargo_cap == 0 || !IsValidCargoType(u->cargo_type)) continue;
		if (!IsCargoInClass(u->cargo_type, CargoClass::Passengers)) continue;
		passengers += u->cargo.StoredCount();
	}
	if (passengers == 0) return;
	PassengerTraffic &pt = _passenger_traffic[TileOnLayer(tile, MAP_LAYER_SURFACE)];
	pt.this_month = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, static_cast<uint64_t>(pt.this_month) + passengers));
}

/**
 * The passengers of a place to show: the last full month, or this month if it is already busier.
 * @param tile A tile of the place, on any level.
 * @return Passengers a month.
 */
uint32_t GetPassengerTraffic(TileIndex tile)
{
	auto it = _passenger_traffic.find(TileOnLayer(tile, MAP_LAYER_SURFACE));
	if (it == _passenger_traffic.end()) return 0;
	return std::max(it->second.last_month, it->second.this_month);
}

/** Once a month: a new month of passengers starts; places without any are forgotten. */
void PassengerTrafficMonthlyLoop()
{
	for (auto it = _passenger_traffic.begin(); it != _passenger_traffic.end();) {
		it->second.last_month = it->second.this_month;
		it->second.this_month = 0;
		if (it->second.last_month == 0) {
			it = _passenger_traffic.erase(it);
		} else {
			++it;
		}
	}
}
