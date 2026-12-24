/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file elevated.h Elevated constructions: rails, roads and stations on pillars, on the height levels above the ground. */

#ifndef ELEVATED_H
#define ELEVATED_H

#include "tile_type.h"
#include "economy_type.h"
#include "command_type.h"
#include "gfx_type.h"
#include "direction_type.h"

struct TileInfo;

bool IsAirTile(TileIndex tile);
bool IsElevatedTileUsed(TileIndex tile);
bool IsElevatedRampEnd(TileIndex tile);
CommandCost CheckElevatedSpace(TileIndex tile);
Money GetElevatedSupportCost(TileIndex tile);
bool IsElevatedAbove(TileIndex surface);
CommandCost CheckNoElevatedAbove(TileIndex surface);
CommandCost CheckElevatedClearance(TileIndex surface, int new_max_z);
int GetElevatedPixelRise(TileIndex surface);

Axis GetElevatedAxis(TileIndex tile);
Point GetSurfaceShift(uint layer);
bool IsSeenFromSurface(TileIndex tile);
void ViewportAddElevatedVehicles(DrawPixelInfo *dpi);
void StartLayerVehicles();
void AddLayerVehicle(const struct Vehicle *v);

#endif /* ELEVATED_H */
