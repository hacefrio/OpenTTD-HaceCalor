/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ramp_tool.h Building ramps between levels with the mouse, for the construction toolbars and the levels window. */

#ifndef RAMP_TOOL_H
#define RAMP_TOOL_H

#include "rail_type.h"
#include "road_type.h"
#include "tile_type.h"
#include "transport_type.h"

struct Window;

/** What a ramp carries. */
struct RampWay {
	TransportType transport = TransportType::Rail; ///< Rail, or road and tram.
	RoadTramType rtt = RoadTramType::Road; ///< Road or tram, for a road ramp.
	RoadType roadtype = INVALID_ROADTYPE; ///< Road or tram type, for a road ramp.
};

void PlaceRamp(const RampWay &way, TileIndex tile, bool up);
void PreviewRamp(Window *w, const RampWay &way, TileIndex tile, bool up, TileIndex &last_tile);

std::string GetViewLevelText();
Dimension GetViewLevelTextSize();

#endif /* RAMP_TOOL_H */
