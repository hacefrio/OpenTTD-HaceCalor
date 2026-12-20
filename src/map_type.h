/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file map_type.h Types related to maps. */

#ifndef MAP_TYPE_H
#define MAP_TYPE_H

/**
 * An offset value between two tiles.
 *
 * This value is used for the difference between
 * two tiles. It can be added to a TileIndex to get
 * the resulting TileIndex of the start tile applied
 * with this saved difference.
 *
 * @see TileDiffXY(int, int)
 */
typedef int32_t TileIndexDiff;

/**
 * A pair-construct of a TileIndexDiff.
 *
 * This can be used to save the difference between to
 * tiles as a pair of x and y value.
 */
struct TileIndexDiffC {
	int16_t x;        ///< The x value of the coordinate
	int16_t y;        ///< The y value of the coordinate
};

/** Minimal and maximal map width and height */
static const uint MIN_MAP_SIZE_BITS = 6;                       ///< Minimal size of map is equal to 2 ^ MIN_MAP_SIZE_BITS
static const uint MAX_MAP_SIZE_BITS = 12;                      ///< Maximal size of map is equal to 2 ^ MAX_MAP_SIZE_BITS
static const uint MIN_MAP_SIZE      = 1U << MIN_MAP_SIZE_BITS; ///< Minimal map size = 64
static const uint MAX_MAP_SIZE      = 1U << MAX_MAP_SIZE_BITS; ///< Maximal map size = 4096

/**
 * Map layers. Layer 0 is the surface; every layer from 1 on is one underground height level,
 * layer 1 the highest and each next layer one level deeper (see Map::LayerCount()).
 * Layers are stored stacked along the Y axis: layer L occupies the rows
 * [L * Map::SizeY(), (L + 1) * Map::SizeY()).
 */
static const uint MAP_LAYER_SURFACE = 0; ///< Layer index of the surface.
static const uint MAP_LAYER_UNDERGROUND = 1; ///< Layer index of the first (highest) underground level.

static const int UNDERGROUND_DEPTH = 16; ///< How many height levels below sea level can be dug.
static const uint UNDERGROUND_PAGE_BITS = 4; ///< Underground tiles are stored in pages of 2^bits x 2^bits tiles.
static const uint UNDERGROUND_PAGE_SIZE = 1U << UNDERGROUND_PAGE_BITS; ///< Width and height of an underground page in tiles.

/** Argument for CmdLevelLand describing what to do. */
enum class LevelMode : uint8_t {
	Level, ///< Level the land.
	Lower, ///< Lower the land.
	Raise, ///< Raise the land.
};

#endif /* MAP_TYPE_H */
