/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rock_map.h Map accessors for underground rock tiles. */

#ifndef ROCK_MAP_H
#define ROCK_MAP_H

#include "tile_map.h"
#include "command_type.h"
#include <map>

/** Height level of the (flat) underground layer. */
static const uint UNDERGROUND_HEIGHT = 0;

/**
 * Check whether an underground rock tile has been excavated already.
 * @param t The tile to check.
 * @pre IsTileType(t, TileType::Rock)
 * @return true iff the rock has been dug out.
 */
inline bool IsRockExcavated(Tile t)
{
	assert(IsTileType(t, TileType::Rock));
	return HasBit(t.m5(), 0);
}

/**
 * Make an underground rock tile.
 * @param t The tile to make rock.
 * @param excavated Whether the rock has been dug out already.
 */
inline void MakeRock(Tile t, bool excavated)
{
	SetTileType(t, TileType::Rock);
	SetTileHeight(t, UNDERGROUND_HEIGHT);
	t.m1() = 0;
	SetTileOwner(t, OWNER_NONE);
	t.m2() = 0;
	t.m3() = 0;
	t.m4() = 0;
	t.m5() = excavated ? 1 : 0;
	t.m6() = 0;
	t.m7() = 0;
	t.m8() = 0;
}

void InitializeUndergroundLayer();
CommandCost CheckUndergroundSpace(TileIndex tile);
Money GetExcavationCost(TileIndex tile);
bool IsUnderWater(TileIndex tile);
extern bool _underground_xray;
struct TileInfo;
void DrawUndergroundWalls(const struct TileInfo *ti);
void DrawUndergroundXray(const TileInfo *ti);
uint8_t GetUndergroundXrayTracks(TileIndex tile);
bool IsUndergroundBuildToolActive();
extern bool _underground_show_ghosts;
std::map<uint, TileIndex> FindBuiltLayersNear(TileIndex centre, uint radius);

#endif /* ROCK_MAP_H */
