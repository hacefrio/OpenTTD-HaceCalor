/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file map_func.h Functions related to maps. */

#ifndef MAP_FUNC_H
#define MAP_FUNC_H

#include "core/math_func.hpp"
#include "tile_type.h"
#include "map_type.h"
#include "direction_func.h"

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#	include <xmmintrin.h>
#endif

/**
 * Ask the processor to load an address into its cache, without waiting for it.
 * @param address The address.
 */
static inline void PrefetchMemory(const void *address)
{
#if defined(__GNUC__) || defined(__clang__)
	__builtin_prefetch(address);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
	_mm_prefetch(static_cast<const char *>(address), _MM_HINT_T0);
#else
	(void)address;
#endif
}

/**
 * Wrapper class to abstract away the way the tiles are stored. It is
 * intended to be used to access the "map" data of a single tile.
 *
 * The wrapper is expected to be fully optimized away by the compiler, even
 * with low optimization levels except when completely disabling it.
 */
static constexpr uint8_t ROCK_TILE_TYPE = 11; ///< Number of TileType::Rock, that is not known here; checked in rock_cmd.cpp.

class Tile {
private:
	friend struct Map;
	/**
	 * Data that is stored per tile. Also used TileExtended for this.
	 * Look at docs/landscape.html for the exact meaning of the members.
	 */
	struct TileBase {
		uint8_t type = 0; ///< The type (bits 4..7), bridges (2..3), rainforest/desert (0..1)
		uint8_t height = 0; ///< The height of the northern corner.
		uint16_t m2 = 0; ///< Primarily used for indices to towns, industries and stations
		uint8_t m1 = 0; ///< Primarily used for ownership information
		uint8_t m3 = 0; ///< General purpose
		uint8_t m4 = 0; ///< General purpose
		uint8_t m5 = 0; ///< General purpose
	};

	static_assert(sizeof(TileBase) == 8);

	/**
	 * Data that is stored per tile. Also used TileBase for this.
	 * Look at docs/landscape.html for the exact meaning of the members.
	 */
	struct TileExtended {
		uint8_t m6 = 0; ///< General purpose
		uint8_t m7 = 0; ///< Primarily used for newgrf support
		uint16_t m8 = 0; ///< General purpose
		uint16_t m9 = 0; ///< The bits of the owners that do not fit in their old place: tile (0..2), road (3..5) and tram (6..9)
	};

	static std::unique_ptr<TileBase[]> base_tiles; ///< Pointer to the tile-array.
	static std::unique_ptr<TileExtended[]> extended_tiles; ///< Pointer to the extended tile-array.

	/**
	 * A block of UNDERGROUND_PAGE_SIZE x UNDERGROUND_PAGE_SIZE underground tiles.
	 * Underground tiles are only stored where something was dug, in pages that are
	 * created the first time a tile in them is used. Untouched pages are solid rock.
	 */
	struct UndergroundPage {
		TileBase base[UNDERGROUND_PAGE_SIZE * UNDERGROUND_PAGE_SIZE];
		TileExtended extended[UNDERGROUND_PAGE_SIZE * UNDERGROUND_PAGE_SIZE];
	};

	static uint surface_size; ///< Number of surface tiles; tiles from here on are underground.
	static std::vector<std::unique_ptr<std::unique_ptr<UndergroundPage>[]>> underground_pages; ///< Per underground layer (from 1), its pages or nullptr when it has none.
	static std::vector<std::vector<uint16_t>> stored_layers; ///< Per page position, the underground layers that have a page there, sorted.
	static std::vector<std::vector<UndergroundPage *>> stored_pages; ///< The pages of #stored_layers, in the same order.
	static std::unique_ptr<uint8_t[]> built_hint; ///< Per surface tile, 0 when nothing at all is built on the layers at that place.

	static std::unique_ptr<uint64_t[]> loop_hint; ///< One bit per surface tile, clear when no layer needs the tile loop at that place.

	static UndergroundPage &GetUndergroundPage(uint index);
	static uint GetUndergroundPageOffset(uint index);

	/**
	 * Get the base data of this tile, creating its underground page when needed.
	 * @return The base data.
	 */
	[[debug_inline]] inline TileBase &Base() const
	{
		const uint i = this->tile.base();
		if (i < surface_size) [[likely]] return base_tiles[i];
		return GetUndergroundPage(i).base[GetUndergroundPageOffset(i)];
	}

	/**
	 * Get the extended data of this tile, creating its underground page when needed.
	 * @return The extended data.
	 */
	[[debug_inline]] inline TileExtended &Extended() const
	{
		const uint i = this->tile.base();
		if (i < surface_size) [[likely]] return extended_tiles[i];
		return GetUndergroundPage(i).extended[GetUndergroundPageOffset(i)];
	}

	TileIndex tile; ///< The tile to access the map data for.

public:
	/**
	 * Create the tile wrapper for the given tile.
	 * @param tile The tile to access the map for.
	 */
	[[debug_inline]] inline Tile(TileIndex tile) : tile(tile) {}

	/**
	 * Create the tile wrapper for the given tile.
	 * @param tile The tile to access the map for.
	 */
	Tile(uint tile) : tile(tile) {}

	/**
	 * Implicit conversion to the TileIndex.
	 * @return The converted tile index.
	 */
	[[debug_inline]] constexpr operator TileIndex() const { return this->tile; }

	/**
	 * Implicit conversion to the uint for bounds checking.
	 * @return The (unsigned) integer representation of the tile location.
	 */
	[[debug_inline]] constexpr operator uint() const { return this->tile.base(); }

	/**
	 * The type (bits 4..7), bridges (2..3), rainforest/desert (0..1)
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &type()
	{
		return this->Base().type;
	}

	/**
	 * The height of the northern corner
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the height.
	 */
	[[debug_inline]] inline uint8_t &height()
	{
		return this->Base().height;
	}

	/**
	 * Primarily used for ownership information
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m1()
	{
		return this->Base().m1;
	}

	/**
	 * Primarily used for indices to towns, industries and stations
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the uint16_t holding the data.
	 */
	[[debug_inline]] inline uint16_t &m2()
	{
		return this->Base().m2;
	}

	/**
	 * General purpose
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m3()
	{
		return this->Base().m3;
	}

	/**
	 * General purpose
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m4()
	{
		return this->Base().m4;
	}

	/**
	 * General purpose
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m5()
	{
		return this->Base().m5;
	}

	/**
	 * General purpose
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m6()
	{
		return this->Extended().m6;
	}

	/**
	 * Primarily used for newgrf support
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the byte holding the data.
	 */
	[[debug_inline]] inline uint8_t &m7()
	{
		return this->Extended().m7;
	}

	/**
	 * General purpose
	 *
	 * Look at docs/landscape.html for the exact meaning of the data.
	 * @return reference to the uint16_t holding the data.
	 */
	[[debug_inline]] inline uint16_t &m8()
	{
		return this->Extended().m8;
	}

	/**
	 * The bits of owners that do not fit in their old place: tile (0..2), road (3..5) and tram (6..9).
	 * @return reference to the uint16_t holding the data.
	 */
	[[debug_inline]] inline uint16_t &m9()
	{
		return this->Extended().m9;
	}
};

/**
 * Size related data of the map.
 */
struct Map {
private:
	/**
	 * Iterator to iterate all Tiles
	 */
	struct Iterator {
		typedef Tile value_type;
		typedef Tile *pointer;
		typedef Tile &reference;
		typedef size_t difference_type;
		typedef std::forward_iterator_tag iterator_category;

		explicit Iterator(TileIndex index) : index(index) {}
		bool operator==(const Iterator &other) const { return this->index == other.index; }
		Tile operator*() const { return this->index; }
		Iterator & operator++() { this->index++; return *this; }
	private:
		TileIndex index;
	};

	/** Iterable ensemble of all %Tiles. */
	struct IterateWrapper {
		Iterator begin() { return Iterator(TileIndex{}); }
		Iterator end() { return Iterator(TileIndex{Map::Size()}); }
		bool empty() { return false; }
	};

	/** Iterator over the surface and the underground tiles that are stored; untouched solid rock is skipped. */
	struct AllocatedIterator {
		typedef Tile value_type;
		typedef Tile *pointer;
		typedef Tile &reference;
		typedef size_t difference_type;
		typedef std::forward_iterator_tag iterator_category;

		explicit AllocatedIterator(uint index) : index(index) {}
		bool operator==(const AllocatedIterator &other) const { return this->index == other.index; }
		Tile operator*() const { return TileIndex{this->index}; }
		AllocatedIterator &operator++()
		{
			this->index++;
			if (this->index >= Map::size) this->index = Map::SkipUnallocated(this->index);
			return *this;
		}
	private:
		uint index;
	};

	/** Iterable ensemble of all stored tiles of all layers (surface and underground). */
	struct IterateAllWrapper {
		AllocatedIterator begin() { return AllocatedIterator(0); }
		AllocatedIterator end() { return AllocatedIterator(Map::TotalSize()); }
		bool empty() { return false; }
	};

	/** Iterable ensemble of the stored underground tiles only. */
	struct IterateUndergroundWrapper {
		AllocatedIterator begin() { return AllocatedIterator(Map::SkipUnallocated(Map::size)); }
		AllocatedIterator end() { return AllocatedIterator(Map::TotalSize()); }
		bool empty() { return false; }
	};

	static uint log_x;     ///< 2^_map_log_x == _map_size_x
	static uint log_y;     ///< 2^_map_log_y == _map_size_y
	static uint size_x;    ///< Size of the map along the X
	static uint size_y;    ///< Size of the map along the Y
	static uint size;      ///< The number of tiles on the map
	static uint tile_mask; ///< _map_size - 1 (to mask the mapsize)

	static uint initial_land_count; ///< Initial number of land tiles on the map.

	static uint layer_count; ///< Number of layers: the surface and one per underground level.
	static int top_level; ///< Height level of the highest underground layer.

	static uint SkipUnallocated(uint index);

public:
	static void Allocate(uint size_x, uint size_y);
	static void CountLandTiles();

	/**
	 * Logarithm of the map size along the X side.
	 * @note try to avoid using this one
	 * @return 2^"return value" == Map::SizeX()
	 */
	[[debug_inline]] static inline uint LogX()
	{
		return Map::log_x;
	}

	/**
	 * Logarithm of the map size along the y side.
	 * @note try to avoid using this one
	 * @return 2^"return value" == Map::SizeY()
	 */
	static inline uint LogY()
	{
		return Map::log_y;
	}

	/**
	 * Get the size of the map along the X
	 * @return the number of tiles along the X of the map
	 */
	[[debug_inline]] static inline uint SizeX()
	{
		return Map::size_x;
	}

	/**
	 * Get the size of the map along the Y
	 * @return the number of tiles along the Y of the map
	 */
	static inline uint SizeY()
	{
		return Map::size_y;
	}

	/**
	 * Get the size of the map
	 * @return the number of tiles of the map
	 */
	[[debug_inline]] static inline uint Size()
	{
		return Map::size;
	}

	/**
	 * Gets the maximum X coordinate within the map, including TileType::Void
	 * @return the maximum X coordinate
	 */
	[[debug_inline]] static inline uint MaxX()
	{
		return Map::SizeX() - 1;
	}

	/**
	 * Gets the maximum Y coordinate within the map, including TileType::Void
	 * @return the maximum Y coordinate
	 */
	static inline uint MaxY()
	{
		return Map::SizeY() - 1;
	}

	/**
	 * Scales the given value by the number of water tiles.
	 * @param n the value to scale
	 * @return the scaled size
	 */
	static inline uint ScaleByLandProportion(uint n)
	{
		/* Use 64-bit arithmetic to avoid overflow. */
		return static_cast<uint>(static_cast<uint64_t>(n) * Map::initial_land_count / Map::size);
	}

	/**
	 * 'Wraps' the given "tile" so it is within the map.
	 * It does this by masking the 'high' bits of.
	 * @param tile the tile to 'wrap'.
	 * @return The wrapped tile.
	 */
	static inline TileIndex WrapToMap(TileIndex tile)
	{
		return TileIndex{tile.base() & Map::tile_mask};
	}

	/**
	 * Scales the given value by the map size, where the given value is
	 * for a 256 by 256 map.
	 * @param n the value to scale
	 * @return the scaled size
	 */
	static inline uint ScaleBySize(uint n)
	{
		/* Subtract 12 from shift in order to prevent integer overflow
		 * for large values of n. It's safe since the min mapsize is 64x64. */
		return CeilDiv(n << (Map::LogX() + Map::LogY() - 12), 1 << 4);
	}

	/**
	 * Scales the given value by the maps circumference, where the given
	 * value is for a 256 by 256 map
	 * @param n the value to scale
	 * @return the scaled size
	 */
	static inline uint ScaleBySize1D(uint n)
	{
		/* Normal circumference for the X+Y is 256+256 = 1<<9
		 * Note, not actually taking the full circumference into account,
		 * just half of it. */
		return CeilDiv((n << Map::LogX()) + (n << Map::LogY()), 1 << 9);
	}

	/**
	 * Check whether the map has been initialized, as to not try to save the map
	 * during crashlog when the map is not there yet.
	 * @return true when the map has been allocated/initialized.
	 */
	static bool IsInitialized()
	{
		return Tile::base_tiles != nullptr;
	}

	/**
	 * Returns an iterable ensemble of all Tiles
	 * @return an iterable ensemble of all Tiles
	 */
	static IterateWrapper Iterate() { return IterateWrapper(); }

	/**
	 * Returns an iterable ensemble of all tiles of all layers.
	 * @return an iterable ensemble of all tiles of all layers.
	 */
	static IterateAllWrapper IterateAll() { return IterateAllWrapper(); }

	/**
	 * Returns an iterable ensemble of the stored underground tiles; untouched solid rock is skipped.
	 * @return an iterable ensemble of the stored underground tiles.
	 */
	static IterateUndergroundWrapper IterateUnderground() { return IterateUndergroundWrapper(); }

	/**
	 * Get the number of tiles of all layers together.
	 * Valid tile indices are in the range [0, TotalSize()).
	 * @return the number of tiles of all layers.
	 */
	[[debug_inline]] static inline uint TotalSize()
	{
		return Map::size * Map::layer_count;
	}

	/**
	 * Get the number of layers: the surface plus one layer per underground height level.
	 * @return The number of layers.
	 */
	[[debug_inline]] static inline uint LayerCount()
	{
		return Map::layer_count;
	}

	/**
	 * Get the deepest underground layer.
	 * @return The layer index of the deepest level.
	 */
	static inline uint DeepestLayer()
	{
		return Map::layer_count - 1;
	}

	/**
	 * Get the height level of the highest underground layer (layer 1).
	 * @return The height level.
	 */
	static inline int TopLevel()
	{
		return Map::top_level;
	}

	/**
	 * Get the height level of the deepest underground layer.
	 * @return The height level, below sea level.
	 */
	static inline int BottomLevel()
	{
		return Map::top_level - static_cast<int>(Map::layer_count) + 2;
	}

	static bool IsStored(TileIndex tile);
	static std::span<const uint16_t> StoredLayersBelow(TileIndex tile);
	static void RebuildBuiltHints();

	/**
	 * Call a function for every layer with tiles stored at a place that may need the tile loop.
	 * That leaves out untouched and excavated rock, and that is nearly all of it.
	 * @param tile A tile on the surface.
	 * @param func Function to call with the layer.
	 */
	template <typename Tfunc>
	static inline void ForEachActiveLayer(TileIndex tile, Tfunc func)
	{
		/* Nearly always there is nothing; this looks at far less memory than the pages. */
		if ((Tile::loop_hint[tile.base() >> 6] >> (tile.base() & 63) & 1) == 0) return;
		const uint page = ((tile.base() >> (Map::log_x + UNDERGROUND_PAGE_BITS)) << (Map::log_x - UNDERGROUND_PAGE_BITS)) | ((tile.base() & (Map::size_x - 1)) >> UNDERGROUND_PAGE_BITS);
		if (Tile::stored_pages[page].empty()) return;
		const uint offset = Tile::GetUndergroundPageOffset(tile.base());
		for (size_t i = 0; i < Tile::stored_pages[page].size(); i++) { // The function may add pages.
			const Tile::TileBase &t = Tile::stored_pages[page][i]->base[offset];
			/* The type is rock when nothing is built; m5 has bit 0 for excavated rock and the deposit from bit 1. */
			if ((t.type >> 4) == ROCK_TILE_TYPE && ((t.m5 & 1) != 0 || (t.m5 & 6) == 0)) continue;
			func(Tile::stored_layers[page][i]);
		}
	}

	/**
	 * Remember that a tile of a layer needs the tile loop. Surface tiles are ignored.
	 * @param index The tile index.
	 */
	[[debug_inline]] static inline void SetLoopHint(uint index)
	{
		if (index < Map::size) return;
		index &= Map::tile_mask;
		Tile::loop_hint[index >> 6] |= uint64_t{1} << (index & 63);
	}

	/**
	 * Ask the processor to bring a surface tile and the tiles next to it closer, because they are needed soon.
	 * This changes nothing in the game.
	 * @param tile A tile on the surface.
	 */
	static inline void PrefetchTile(TileIndex tile)
	{
		const uint index = tile.base();
		PrefetchMemory(&Tile::base_tiles[index]);
		PrefetchMemory(&Tile::base_tiles[(index - Map::size_x) & Map::tile_mask]);
		PrefetchMemory(&Tile::base_tiles[(index + Map::size_x) & Map::tile_mask]);
		PrefetchMemory(&Tile::extended_tiles[index]);
		PrefetchMemory(&Tile::loop_hint[index >> 6]);
	}

	/**
	 * Remember that something is built on a tile of a layer. Surface tiles are ignored.
	 * @param index The tile index.
	 */
	[[debug_inline]] static inline void SetBuiltHint(uint index)
	{
		if (index >= Map::size) Tile::built_hint[index & Map::tile_mask] = 1;
		Map::SetLoopHint(index);
	}

	/**
	 * May there be a construction on some layer, in the rock or in the air, at the place of a tile?
	 * This is only a quick test for drawing: it stays true after removing a construction, until the game is loaded again.
	 * @param tile A tile on any layer; only its position counts.
	 * @return False when there is certainly nothing.
	 */
	[[debug_inline]] static inline bool MayHaveLayers(TileIndex tile)
	{
		return Tile::built_hint[tile.base() & Map::tile_mask] != 0;
	}

	static void CompactUnderground();
	static size_t CountUndergroundPages();
	static bool LayerHasPages(uint layer);

	/**
	 * Get the index of the first tile of the given layer.
	 * @param layer The layer.
	 * @return the first tile of the layer.
	 */
	static inline uint LayerStart(uint layer)
	{
		return Map::size * layer;
	}
};

/**
 * Returns the TileIndex of a coordinate.
 *
 * @param x The x coordinate of the tile
 * @param y The y coordinate of the tile
 * @return The TileIndex calculated by the coordinate
 */
[[debug_inline]] static inline TileIndex TileXY(uint x, uint y)
{
	return TileIndex{(y << Map::LogX()) + x};
}

/**
 * Calculates an offset for the given coordinate(-offset).
 *
 * This function calculate an offset value which can be added to a
 * #TileIndex. The coordinates can be negative.
 *
 * @param x The offset in x direction
 * @param y The offset in y direction
 * @return The resulting offset value of the given coordinate
 * @see ToTileIndexDiff(TileIndexDiffC)
 */
inline TileIndexDiff TileDiffXY(int x, int y)
{
	/* Multiplication gives much better optimization on MSVC than shifting.
	 * 0 << shift isn't optimized to 0 properly.
	 * Typically x and y are constants, and then this doesn't result
	 * in any actual multiplication in the assembly code.. */
	return (y * Map::SizeX()) + x;
}

/**
 * Get a tile from the virtual XY-coordinate.
 * @param x The virtual x coordinate of the tile.
 * @param y The virtual y coordinate of the tile.
 * @return The TileIndex calculated by the coordinate.
 */
[[debug_inline]] static inline TileIndex TileVirtXY(uint x, uint y)
{
	return TileIndex{(y >> 4 << Map::LogX()) + (x >> 4)};
}

TileIndex TileVirtXYClampedToMap(int x, int y);

/**
 * Get the X component of a tile
 * @param tile the tile to get the X component of
 * @return the X component
 */
[[debug_inline]] static inline uint TileX(TileIndex tile)
{
	return tile.base() & Map::MaxX();
}

/**
 * Get the Y component of a tile
 * @param tile the tile to get the Y component of
 * @return the Y component
 */
[[debug_inline]] static inline uint TileY(TileIndex tile)
{
	return tile.base() >> Map::LogX();
}

/**
 * Get the layer a tile is on.
 * @param tile The tile.
 * @return MAP_LAYER_SURFACE or MAP_LAYER_UNDERGROUND.
 */
[[debug_inline]] static inline uint GetTileLayer(TileIndex tile)
{
	return tile.base() >> (Map::LogX() + Map::LogY());
}

/**
 * Check whether a tile is underground.
 * @param tile The tile.
 * @return true iff the tile is not on the surface layer.
 */
[[debug_inline]] static inline bool IsUndergroundTile(TileIndex tile)
{
	return tile.base() >= Map::Size();
}

/**
 * Get the lowest Y coordinate (the first row) of the layer a tile is on.
 * @param tile The tile.
 * @return The global Y coordinate of the first row of the tile's layer.
 */
static inline uint TileLayerMinY(TileIndex tile)
{
	return GetTileLayer(tile) * Map::SizeY();
}

/**
 * Get the highest Y coordinate (the void border row) of the layer a tile is on.
 * @param tile The tile.
 * @return The global Y coordinate of the last row of the tile's layer.
 */
static inline uint TileLayerMaxY(TileIndex tile)
{
	return GetTileLayer(tile) * Map::SizeY() + Map::MaxY();
}

/**
 * Get the Y coordinate of a tile within its own layer.
 * @param tile The tile.
 * @return The Y coordinate, in the range [0, Map::SizeY()).
 */
static inline uint TileLayerY(TileIndex tile)
{
	return TileY(tile) & Map::MaxY();
}

/**
 * Get the tile at the same X/Y position on another layer.
 * @param tile The tile.
 * @param layer The layer to move to.
 * @return The tile on the given layer.
 */
static inline TileIndex TileOnLayer(TileIndex tile, uint layer);

/**
 * Get a vehicle's Y coordinate relative to its own map layer, so positions of
 * vehicles on different layers (for example in a ramp) can be compared.
 * @param y The Y coordinate in pixels, on any layer.
 * @return The Y coordinate within its layer.
 */
static inline int LayerRelativePixelY(int y)
{
	return y % (int)(Map::SizeY() * TILE_SIZE);
}

static inline TileIndex TileOnLayer(TileIndex tile, uint layer)
{
	return TileIndex{(tile.base() & (Map::Size() - 1)) + Map::LayerStart(layer)};
}

/**
 * Get the height level of an underground layer.
 * Layer 1 is the highest level; every deeper layer is one height level lower.
 * @param layer The underground layer (1 or more).
 * @return Its height level; negative below sea level.
 */
static inline int GetLayerLevel(uint layer)
{
	return Map::TopLevel() - static_cast<int>(layer) + 1;
}

/**
 * Get the underground layer of a height level.
 * @param level The height level, between Map::BottomLevel() and Map::TopLevel().
 * @return The layer.
 */
static inline uint GetLevelLayer(int level)
{
	return static_cast<uint>(Map::TopLevel() - level + 1);
}

/**
 * Check whether a height level has an underground layer.
 * @param level The height level.
 * @return True when it is between the deepest and the highest underground level.
 */
static inline bool IsValidUndergroundLevel(int level)
{
	return level >= Map::BottomLevel() && level <= Map::TopLevel();
}

/**
 * Return the offset between two tiles from a TileIndexDiffC struct.
 *
 * This function works like #TileDiffXY(int, int) and returns the
 * difference between two tiles.
 *
 * @param tidc The coordinate of the offset as TileIndexDiffC
 * @return The difference between two tiles.
 * @see TileDiffXY(int, int)
 */
inline TileIndexDiff ToTileIndexDiff(TileIndexDiffC tidc)
{
	return TileDiffXY(tidc.x, tidc.y);
}

/* Helper functions to provide explicit +=/-= operators for TileIndex and TileIndexDiff. */
constexpr TileIndex &operator+=(TileIndex &tile, TileIndexDiff offset) { tile = tile + TileIndex(offset); return tile; }
constexpr TileIndex &operator-=(TileIndex &tile, TileIndexDiff offset) { tile = tile - TileIndex(offset); return tile; }

/**
 * Adds a given offset to a tile.
 *
 * @param tile The tile to add an offset to.
 * @param offset The offset to add.
 * @return The resulting tile.
 */
#ifndef _DEBUG
	constexpr TileIndex TileAdd(TileIndex tile, TileIndexDiff offset) { return tile + offset; }
#else
	TileIndex TileAdd(TileIndex tile, TileIndexDiff offset);
#endif

/**
 * Adds a given offset to a tile.
 *
 * @param tile The tile to add an offset to.
 * @param x The x offset to add to the tile.
 * @param y The y offset to add to the tile.
 * @return The resulting tile.
 */
inline TileIndex TileAddXY(TileIndex tile, int x, int y)
{
	return TileAdd(tile, TileDiffXY(x, y));
}

TileIndex TileAddWrap(TileIndex tile, int addx, int addy);

/**
 * Returns the TileIndexDiffC offset from a DiagDirection.
 *
 * @param dir The given direction
 * @return The offset as TileIndexDiffC value
 */
inline TileIndexDiffC TileIndexDiffCByDiagDir(DiagDirection dir)
{
	extern const DiagDirectionIndexArray<TileIndexDiffC> _tileoffs_by_diagdir;

	assert(IsValidDiagDirection(dir));
	return _tileoffs_by_diagdir[dir];
}

/**
 * Returns the TileIndexDiffC offset from a Direction.
 *
 * @param dir The given direction
 * @return The offset as TileIndexDiffC value
 */
inline TileIndexDiffC TileIndexDiffCByDir(Direction dir)
{
	extern const DirectionIndexArray<TileIndexDiffC> _tileoffs_by_dir;

	assert(IsValidDirection(dir));
	return _tileoffs_by_dir[dir];
}

/**
 * Add a TileIndexDiffC to a TileIndex and returns the new one.
 *
 * Returns tile + the diff given in diff. If the result tile would end up
 * outside of the map, INVALID_TILE is returned instead.
 *
 * @param tile The base tile to add the offset on
 * @param diff The offset to add on the tile
 * @return The resulting TileIndex
 */
inline TileIndex AddTileIndexDiffCWrap(TileIndex tile, TileIndexDiffC diff)
{
	int x = TileX(tile) + diff.x;
	int y = TileY(tile) + diff.y;
	/* Negative value will become big positive value after cast */
	if ((uint)x >= Map::SizeX() || (uint)y >= Map::SizeY()) return INVALID_TILE;
	return TileXY(x, y);
}

/**
 * Returns the diff between two tiles
 *
 * @param tile_a from tile
 * @param tile_b to tile
 * @return the difference between tila_a and tile_b
 */
inline TileIndexDiffC TileIndexToTileIndexDiffC(TileIndex tile_a, TileIndex tile_b)
{
	TileIndexDiffC difference;

	difference.x = TileX(tile_a) - TileX(tile_b);
	difference.y = TileY(tile_a) - TileY(tile_b);

	return difference;
}

/* Functions to calculate distances */
uint DistanceManhattan(TileIndex, TileIndex); ///< also known as L1-Norm. Is the shortest distance one could go over diagonal tracks (or roads)
uint DistanceSquare(TileIndex, TileIndex); ///< Euclidean- or L2-Norm squared
uint DistanceMax(TileIndex, TileIndex); ///< also known as L-Infinity-Norm
uint DistanceMaxPlusManhattan(TileIndex, TileIndex); ///< Max + Manhattan
uint DistanceFromEdge(TileIndex); ///< shortest distance from any edge of the map
uint DistanceFromEdgeDir(TileIndex, DiagDirection); ///< distance from the map edge in given direction

/**
 * Convert an Axis to a TileIndexDiff
 *
 * @param axis The Axis
 * @return The resulting TileIndexDiff in southern direction (either SW or SE).
 */
inline TileIndexDiff TileOffsByAxis(Axis axis)
{
	extern const AxisIndexArray<TileIndexDiffC> _tileoffs_by_axis;

	assert(IsValidAxis(axis));
	return ToTileIndexDiff(_tileoffs_by_axis[axis]);
}

/**
 * Convert a DiagDirection to a TileIndexDiff
 *
 * @param dir The DiagDirection
 * @return The resulting TileIndexDiff
 * @see TileIndexDiffCByDiagDir
 */
inline TileIndexDiff TileOffsByDiagDir(DiagDirection dir)
{
	extern const DiagDirectionIndexArray<TileIndexDiffC> _tileoffs_by_diagdir;

	assert(IsValidDiagDirection(dir));
	return ToTileIndexDiff(_tileoffs_by_diagdir[dir]);
}

/**
 * Convert a Direction to a TileIndexDiff.
 *
 * @param dir The direction to convert from
 * @return The resulting TileIndexDiff
 */
inline TileIndexDiff TileOffsByDir(Direction dir)
{
	extern const DirectionIndexArray<TileIndexDiffC> _tileoffs_by_dir;

	assert(IsValidDirection(dir));
	return ToTileIndexDiff(_tileoffs_by_dir[dir]);
}

/**
 * Adds a Direction to a tile.
 *
 * @param tile The current tile
 * @param dir The direction in which we want to step
 * @return the moved tile
 */
inline TileIndex TileAddByDir(TileIndex tile, Direction dir)
{
	return TileAdd(tile, TileOffsByDir(dir));
}

/**
 * Adds a DiagDir to a tile.
 *
 * @param tile The current tile
 * @param dir The direction in which we want to step
 * @return the moved tile
 */
inline TileIndex TileAddByDiagDir(TileIndex tile, DiagDirection dir)
{
	return TileAdd(tile, TileOffsByDiagDir(dir));
}

/**
 * Determines the DiagDirection to get from one tile to another.
 * The tiles do not necessarily have to be adjacent.
 * @param tile_from Origin tile
 * @param tile_to Destination tile
 * @return DiagDirection from tile_from towards tile_to, or DiagDirection::Invalid if the tiles are not on an axis
 */
inline DiagDirection DiagdirBetweenTiles(TileIndex tile_from, TileIndex tile_to)
{
	int dx = (int)TileX(tile_to) - (int)TileX(tile_from);
	int dy = (int)TileY(tile_to) - (int)TileY(tile_from);
	if (dx == 0) {
		if (dy == 0) return DiagDirection::Invalid;
		return (dy < 0 ? DiagDirection::NW : DiagDirection::SE);
	} else {
		if (dy != 0) return DiagDirection::Invalid;
		return (dx < 0 ? DiagDirection::NE : DiagDirection::SW);
	}
}

/**
 * Get a random tile out of a given seed.
 * @param r the random 'seed'
 * @return a valid tile
 */
inline TileIndex RandomTileSeed(uint32_t r)
{
	return Map::WrapToMap(TileIndex{r});
}

/**
 * Get a valid random tile.
 * @note a define so 'random' gets inserted in the place where it is actually
 *       called, thus making the random traces more explicit.
 * @return a valid tile
 */
#define RandomTile() RandomTileSeed(Random())

uint GetClosestWaterDistance(TileIndex tile, bool water);

#endif /* MAP_FUNC_H */
