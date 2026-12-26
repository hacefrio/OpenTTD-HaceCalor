/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file highway.h Build whole highways: two one way roads side by side, with curves, bridges and interchanges. */

#ifndef HIGHWAY_H
#define HIGHWAY_H

#include "section_copy.h"
#include "strings_type.h"

struct Window;

/** A planned highway or interchange. */
struct HighwayPlan {
	std::vector<PlacedPiece> pieces; ///< What to build, in order; empty when it is not possible.
	uint length = 0; ///< Tiles from one end to the other.
	uint bridges = 0; ///< Places where it goes over something.
	Money cost = 0; ///< What it costs.
	StringID error = INVALID_STRING_ID; ///< Why it is not possible.
};

HighwayPlan FindHighway(const std::vector<TileIndex> &points, RoadType roadtype, uint budget = 120'000);
HighwayPlan PlanInterchange(TileIndex tile, RoadType roadtype);
DisallowedRoadDirections GetOneWayFor(DiagDirection dir);

void HighwayClick(TileIndex tile, RoadType roadtype, bool interchange);
void HighwayHover(Window *w, RoadType roadtype, bool interchange);
void HighwayReset();

#endif /* HIGHWAY_H */
