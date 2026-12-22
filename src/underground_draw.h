/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_draw.h Drawing of rock, tunnels, metro stations and viaducts, with the graphics of underground.grf. */

#ifndef UNDERGROUND_DRAW_H
#define UNDERGROUND_DRAW_H

#include "tile_cmd.h"
#include "direction_type.h"
#include "gfx_type.h"
#include "rail.h"

struct Vehicle;

/** What viaducts are made of; the value of the company setting viaduct_style. */
enum class ViaductStyle : uint8_t {
	Concrete, ///< Concrete.
	Steel, ///< Steel truss.
	Brick, ///< Brick.
	End, ///< End marker.
};

extern bool _underground_see_through; ///< Fade the surface, to see what is built underground below it.
extern bool _drawing_faded_surface; ///< The surface is being drawn faded now: buildings see-through, no trees.

void DrawSolidRock(const TileInfo *ti);
void DrawConstructionFloor(const TileInfo *ti);
void DrawUndergroundWalls(const TileInfo *ti);
void DrawMetroStation(const TileInfo *ti, const RailTypeInfo *rti, PaletteID palette);
void DrawBelowAirTile(TileIndex tile);
void DrawElevatedShadow(const TileInfo *ground);
void DrawElevatedPillars(const TileInfo *ground, TileIndex tile, int deck_z);
void DrawElevatedRamp(const TileInfo *ti);
void DrawHeadlight(const Vehicle *v);

#endif /* UNDERGROUND_DRAW_H */
