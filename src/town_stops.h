/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_stops.h Common stops of towns: every company may use and extend them, and nobody owns them. */

#ifndef TOWN_STOPS_H
#define TOWN_STOPS_H

#include "station_type.h"
#include "town_type.h"
#include "tile_type.h"

struct Station;

static constexpr uint TOWN_STOP_POPULATION = 2000; ///< A town gets one more stop for each time it has this many people.
static constexpr uint TOWN_STOP_MAX = 5; ///< Most stops of a town.
static constexpr uint TOWN_LORRY_STOP_DISTANCE = 4; ///< Most tiles between the bus stop and the lorry stop of a common stop.
static constexpr uint TOWN_STOP_DISTANCE = 8; ///< Least distance between two stops of a town, in tiles.

uint GetWantedTownStops(uint population);
void BuildTownStops();
bool BuildTownStop(Town *t);
bool CanTownStopBeBuilt(TileIndex tile);
TileIndex FindTownLorryStopTile(TileIndex bus_tile, const Station *st);
bool AddTownLorryStop(Station *st);
Station *MakeTownStop(Town *t, TileIndex tile);
bool MakeTownLorryStop(Station *st, TileIndex tile);

#endif /* TOWN_STOPS_H */
