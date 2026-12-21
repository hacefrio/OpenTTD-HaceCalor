/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_destinations.h Where the passengers of a town want to go, and where they are carried. */

#ifndef TOWN_DESTINATIONS_H
#define TOWN_DESTINATIONS_H

#include "town_type.h"
#include <vector>

/** Another town seen from a town: how many passengers would like to go there, and how many are carried there. */
struct TownDestination {
	TownID town; ///< The other town.
	uint distance; ///< Distance between the centres, in tiles.
	uint wanted; ///< Estimated passengers a month that would like to go there.
	uint carried; ///< Passengers a month carried there by direct links.
	uint capacity; ///< Seats a month on the direct links there.
};

/** What the passengers of a town want, and what they get. */
struct TownDestinations {
	uint generated = 0; ///< Passengers of the town last month.
	uint transported = 0; ///< Passengers of the town carried away last month.
	uint stations = 0; ///< Passenger stations of the town.
	std::vector<TownDestination> towns; ///< Other towns, the most wanted first.
};

static constexpr uint TOWN_DESTINATIONS_MAX_DISTANCE = 512; ///< Towns further away than this are not destinations.
static constexpr size_t TOWN_DESTINATIONS_SHOWN = 20; ///< Unserved towns shown at most.
static constexpr uint TOWN_DESTINATIONS_MIN_DISTANCE = 16; ///< Closer towns count as this far: people do not take a train next door.

TownDestinations GetTownDestinations(TownID town);
bool PassengerDestinationsEnabled();
void ShowTownDestinations(TownID town);

#endif /* TOWN_DESTINATIONS_H */
