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
#include "cargo_type.h"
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
/** Kinds of mineral deposit in untouched rock. */
enum class RockDeposit : uint8_t {
	None = 0, ///< Plain rock.
	Coal = 1, ///< Coal, or the first bulk cargo of the climate.
	Ore = 2, ///< Iron ore, or another bulk cargo of the climate.
};

/**
 * The mineral deposit in a rock tile; only untouched rock has one.
 * @param t The tile.
 * @return The deposit.
 */
inline RockDeposit GetRockDeposit(Tile t)
{
	assert(IsTileType(t, TileType::Rock));
	return static_cast<RockDeposit>(GB(t.m5(), 1, 2));
}

/**
 * Put a mineral deposit in untouched rock.
 * @param t The tile.
 * @param deposit The deposit.
 */
inline void SetRockDeposit(Tile t, RockDeposit deposit)
{
	assert(IsTileType(t, TileType::Rock) && !IsRockExcavated(t));
	SB(t.m5(), 1, 2, to_underlying(deposit));
	Map::SetLoopHint(static_cast<uint>(t)); // Stations can mine it.
}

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
void GenerateUndergroundDeposits();
CargoType GetRockDepositCargo(RockDeposit deposit);
static constexpr uint DEPOSIT_PRODUCTION = 3; ///< Cargo a deposit tile gives every tile loop (about 9 times a month).
CommandCost CheckUndergroundSpace(TileIndex tile);
Money GetExcavationCost(TileIndex tile);
bool IsUnderWater(TileIndex tile);
extern bool _underground_xray;
struct TileInfo;
void DrawUndergroundXray(const TileInfo *ti);
uint8_t GetUndergroundXrayTracks(TileIndex tile);
bool IsUndergroundBuildToolActive();
extern bool _underground_show_ghosts;
std::map<uint, TileIndex> FindBuiltLayersNear(TileIndex centre, uint radius);

#endif /* ROCK_MAP_H */
