/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file auto_route.h Find and build a whole tunnel or viaduct, with curves and ramps, along points of the surface. */

#ifndef AUTO_ROUTE_H
#define AUTO_ROUTE_H

#include "section_copy.h"
#include "strings_type.h"

struct Window;

/** A found tunnel or viaduct. */
struct AutoRoute {
	std::vector<PlacedPiece> pieces; ///< What to build, in order; empty when there is no way.
	int level = 0; ///< Height level of its rail.
	uint curves = 0; ///< Curved pieces of rail.
	StringID error = INVALID_STRING_ID; ///< Why there is no way.
};

AutoRoute FindAutoRoute(const std::vector<TileIndex> &points, RailType railtype, bool viaduct, bool further);

void AutoRouteClick(TileIndex tile, RailType railtype, bool viaduct);
void AutoRouteHover(Window *w, RailType railtype, bool viaduct);
void AutoRouteReset();

#endif /* AUTO_ROUTE_H */
