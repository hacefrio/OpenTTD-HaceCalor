/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file map.cpp Base functions related to the map and distances on them. */

#include "stdafx.h"
#include "debug.h"
#include "water_map.h"
#include "error_func.h"
#include "pathfinder/water_regions.h"
#include "rock_map.h"

#include "safeguards.h"

/* static */ uint Map::log_x;     ///< 2^_map_log_x == _map_size_x
/* static */ uint Map::log_y;     ///< 2^_map_log_y == _map_size_y
/* static */ uint Map::size_x;    ///< Size of the map along the X
/* static */ uint Map::size_y;    ///< Size of the map along the Y
/* static */ uint Map::size;      ///< The number of tiles on the map
/* static */ uint Map::tile_mask; ///< _map_size - 1 (to mask the mapsize)

/* static */ uint Map::initial_land_count; ///< Initial number of land tiles on the map.

/* static */ std::unique_ptr<Tile::TileBase[]> Tile::base_tiles; ///< Base tiles of the map
/* static */ std::unique_ptr<Tile::TileExtended[]> Tile::extended_tiles; ///< Extended tiles of the map
/* static */ uint Tile::surface_size; ///< Number of surface tiles.
/* static */ std::vector<std::unique_ptr<std::unique_ptr<Tile::UndergroundPage>[]>> Tile::underground_pages; ///< Underground pages per layer.
/* static */ std::vector<std::vector<uint16_t>> Tile::stored_layers; ///< Layers with a page, per page position.
/* static */ std::vector<std::vector<Tile::UndergroundPage *>> Tile::stored_pages; ///< Those pages.
/* static */ std::unique_ptr<uint8_t[]> Tile::built_hint; ///< Whether something may be built on the layers, per surface tile.

/* static */ std::unique_ptr<uint64_t[]> Tile::loop_hint; ///< Whether a layer may need the tile loop, one bit per surface tile.

/* static */ uint Map::layer_count; ///< Number of layers, surface included.
/* static */ int Map::top_level; ///< Height level of underground layer 1.

void InitializeUndergroundTile(TileIndex tile);

/**
 * Get the number of underground pages in one layer.
 * @return Pages per layer.
 */
static inline uint PagesPerLayer()
{
	return Map::Size() >> (2 * UNDERGROUND_PAGE_BITS);
}

/**
 * Get the page number of an underground tile within its layer.
 * @param offset The tile's index within its layer.
 * @return The page number.
 */
static inline uint PageOfOffset(uint offset)
{
	const uint x = offset & Map::MaxX();
	const uint y = offset >> Map::LogX();
	return ((y >> UNDERGROUND_PAGE_BITS) << (Map::LogX() - UNDERGROUND_PAGE_BITS)) | (x >> UNDERGROUND_PAGE_BITS);
}

/**
 * Get the position of an underground tile within its page.
 * @param index The tile index.
 * @return The offset in the page.
 */
/* static */ uint Tile::GetUndergroundPageOffset(uint index)
{
	const uint x = index & Map::MaxX();
	const uint y = index >> Map::LogX();
	return ((y & (UNDERGROUND_PAGE_SIZE - 1)) << UNDERGROUND_PAGE_BITS) | (x & (UNDERGROUND_PAGE_SIZE - 1));
}

/**
 * Get the page holding an underground tile, creating it (as solid rock) when it does not exist yet.
 * @param index The tile index; must be an underground tile.
 * @return The page.
 */
/* static */ Tile::UndergroundPage &Tile::GetUndergroundPage(uint index)
{
	assert(index >= Tile::surface_size && index < Map::TotalSize());
	const uint layer = index >> (Map::LogX() + Map::LogY());
	auto &pages = Tile::underground_pages[layer];
	if (pages == nullptr) pages = std::make_unique<std::unique_ptr<UndergroundPage>[]>(PagesPerLayer());

	const uint page_number = PageOfOffset(index & (Map::Size() - 1));
	auto &page = pages[page_number];
	if (page == nullptr) [[unlikely]] {
		page = std::make_unique<UndergroundPage>();
		auto &layers = Tile::stored_layers[page_number];
		const auto where = std::ranges::upper_bound(layers, static_cast<uint16_t>(layer)) - layers.begin();
		layers.insert(layers.begin() + where, static_cast<uint16_t>(layer));
		Tile::stored_pages[page_number].insert(Tile::stored_pages[page_number].begin() + where, page.get());
		/* Fill the new page; tiles of it already resolve to this page. */
		const uint offset = index & (Map::Size() - 1);
		const uint x0 = (offset & Map::MaxX()) & ~(UNDERGROUND_PAGE_SIZE - 1);
		const uint y0 = ((offset >> Map::LogX()) & ~(UNDERGROUND_PAGE_SIZE - 1)) + layer * Map::SizeY();
		for (uint y = 0; y < UNDERGROUND_PAGE_SIZE; y++) {
			for (uint x = 0; x < UNDERGROUND_PAGE_SIZE; x++) {
				InitializeUndergroundTile(TileXY(x0 + x, y0 + y));
			}
		}
	}
	return *page;
}

/**
 * Check whether a tile is stored: surface tiles always are, underground tiles only
 * once something was dug near them. Tiles that are not stored are untouched solid rock.
 * Use this to look at underground tiles without creating their pages.
 * @param tile The tile.
 * @return True when the tile is stored.
 */
/* static */ bool Map::IsStored(TileIndex tile)
{
	const uint index = tile.base();
	if (index < Map::size) return true;
	if (index >= Map::TotalSize()) return false;
	const auto &pages = Tile::underground_pages[index >> (Map::log_x + Map::log_y)];
	return pages != nullptr && pages[PageOfOffset(index & Map::tile_mask)] != nullptr;
}

/**
 * Get the underground layers that have tiles stored below a surface tile (or near it:
 * a whole page is stored at a time). Other layers are untouched solid rock there.
 * @param tile A tile on any layer; only its position counts.
 * @return The layers, highest first.
 */
/* static */ std::span<const uint16_t> Map::StoredLayersBelow(TileIndex tile)
{
	return Tile::stored_layers[PageOfOffset(tile.base() & Map::tile_mask)];
}

/** Find again where something is built on the layers, after loading a game: loading writes the tiles directly. */
/* static */ void Map::RebuildBuiltHints()
{
	std::fill_n(Tile::built_hint.get(), Map::size, static_cast<uint8_t>(0));
	std::fill_n(Tile::loop_hint.get(), Map::size / 64, uint64_t{0});
	for (TileIndex t : Map::IterateUnderground()) {
		const TileType type = GetTileType(t);
		if (type == TileType::Void) continue;
		if (type != TileType::Rock || GB(Tile(t).type(), 2, 2) != 0) Map::SetBuiltHint(t.base());
		/* Rock with a deposit that is not dug out yet, as in Map::ForEachActiveLayer(). */
		if (type == TileType::Rock && (Tile(t).m5() & 1) == 0 && (Tile(t).m5() & 6) != 0) Map::SetLoopHint(t.base());
	}
}

/**
 * Get the first stored tile at or after an index.
 * @param index The index to start at; must be underground.
 * @return The first stored tile index, or TotalSize() when there is none.
 */
/* static */ uint Map::SkipUnallocated(uint index)
{
	const uint total = Map::TotalSize();
	while (index < total) {
		const uint layer = index >> (Map::log_x + Map::log_y);
		const auto &pages = Tile::underground_pages[layer];
		if (pages == nullptr) {
			index = (layer + 1) * Map::size;
			continue;
		}
		if (pages[PageOfOffset(index & Map::tile_mask)] != nullptr) return index;
		/* Go to the start of the next page on this row. */
		index = (index | (UNDERGROUND_PAGE_SIZE - 1)) + 1;
	}
	return total;
}

/**
 * Free the underground pages that are untouched solid rock, for example after loading
 * a game stored in a format that kept every underground tile.
 */
/* static */ void Map::CompactUnderground()
{
	for (uint layer = MAP_LAYER_UNDERGROUND; layer < Map::layer_count; layer++) {
		auto &pages = Tile::underground_pages[layer];
		if (pages == nullptr) continue;
		bool any = false;
		for (uint p = 0; p < PagesPerLayer(); p++) {
			if (pages[p] == nullptr) continue;
			/* Compare with a fresh page at the same place. */
			auto stored = std::move(pages[p]);
			auto forget = [p, layer]() {
				auto &layers = Tile::stored_layers[p];
				const auto where = std::ranges::find(layers, static_cast<uint16_t>(layer)) - layers.begin();
				layers.erase(layers.begin() + where);
				Tile::stored_pages[p].erase(Tile::stored_pages[p].begin() + where);
			};
			forget(); // The fresh page is listed instead.
			const uint px = (p << UNDERGROUND_PAGE_BITS) & Map::MaxX();
			const uint py = (p >> (Map::log_x - UNDERGROUND_PAGE_BITS)) << UNDERGROUND_PAGE_BITS;
			Tile::GetUndergroundPage(TileXY(px, py + layer * Map::size_y).base());
			auto bytes_equal = [](const auto &a, const auto &b) {
				const auto *pa = reinterpret_cast<const uint8_t *>(&a);
				const auto *pb = reinterpret_cast<const uint8_t *>(&b);
				return std::equal(pa, pa + sizeof(a), pb);
			};
			const bool same = bytes_equal(stored->base, pages[p]->base) && bytes_equal(stored->extended, pages[p]->extended);
			if (same) {
				pages[p] = nullptr;
				forget();
			} else {
				pages[p] = std::move(stored);
				Tile::stored_pages[p][std::ranges::find(Tile::stored_layers[p], static_cast<uint16_t>(layer)) - Tile::stored_layers[p].begin()] = pages[p].get();
				any = true;
			}
		}
		if (!any) pages = nullptr;
	}
}

/**
 * Count the underground pages that are stored.
 * @return The number of pages.
 */
/**
 * Does an underground layer have any stored tiles at all?
 * @param layer The layer.
 * @return true when something on the layer was ever dug out.
 */
/* static */ bool Map::LayerHasPages(uint layer)
{
	if (layer == MAP_LAYER_SURFACE) return true;
	if (layer >= Map::layer_count) return false;
	return Tile::underground_pages[layer] != nullptr;
}

/* static */ size_t Map::CountUndergroundPages()
{
	size_t count = 0;
	for (uint layer = MAP_LAYER_UNDERGROUND; layer < Map::layer_count; layer++) {
		const auto &pages = Tile::underground_pages[layer];
		if (pages == nullptr) continue;
		for (uint p = 0; p < PagesPerLayer(); p++) count += pages[p] != nullptr ? 1 : 0;
	}
	return count;
}


/**
 * (Re)allocates a map with the given dimension
 * @param size_x the width of the map along the NE/SW edge
 * @param size_y the 'height' of the map along the SE/NW edge
 */
/* static */ void Map::Allocate(uint size_x, uint size_y)
{
	/* Make sure that the map size is within the limits and that
	 * size of both axes is a power of 2. */
	if (!IsInsideMM(size_x, MIN_MAP_SIZE, MAX_MAP_SIZE + 1) ||
			!IsInsideMM(size_y, MIN_MAP_SIZE, MAX_MAP_SIZE + 1) ||
			(size_x & (size_x - 1)) != 0 ||
			(size_y & (size_y - 1)) != 0) {
		FatalError("Invalid map size");
	}

	Debug(Facility::Map, Severity::Error, "Allocating map of size {}x{}", size_x, size_y);

	Map::log_x = FindFirstBit(size_x);
	Map::log_y = FindFirstBit(size_y);
	Map::size_x = size_x;
	Map::size_y = size_y;
	Map::size = size_x * size_y;
	Map::tile_mask = Map::size - 1;

	/* One underground layer per height level, from the highest possible terrain down to
	 * below sea level. Keep all tile indices below 2^31, which limits the levels on huge maps. */
	const uint max_layers = static_cast<uint>((1ULL << 31) / Map::size);
	const int wanted_top = static_cast<int>(MAX_TILE_HEIGHT) - 1;
	const uint levels = std::min<uint>(wanted_top + UNDERGROUND_DEPTH + 1, max_layers - 1);
	Map::layer_count = levels + 1;
	Map::top_level = static_cast<int>(levels) - UNDERGROUND_DEPTH - 1;

	Tile::surface_size = Map::size;
	Tile::base_tiles = std::make_unique<Tile::TileBase[]>(Map::size);
	Tile::extended_tiles = std::make_unique<Tile::TileExtended[]>(Map::size);
	Tile::underground_pages.clear();
	Tile::underground_pages.resize(Map::layer_count);
	Tile::stored_layers.clear();
	Tile::stored_layers.resize(PagesPerLayer());
	Tile::stored_pages.clear();
	Tile::stored_pages.resize(PagesPerLayer());
	Tile::built_hint = std::make_unique<uint8_t[]>(Map::size);
	Tile::loop_hint = std::make_unique<uint64_t[]>(Map::size / 64);

	AllocateWaterRegions();
	InitializeUndergroundLayer();
}

/* static */ void Map::CountLandTiles()
{
	/* Count number of tiles that are land. */
	Map::initial_land_count = 0;
	for (const auto tile : Map::Iterate()) {
		Map::initial_land_count += IsWaterTile(tile) ? 0 : 1;
	}

	/* Compensate for default values being set for (or users are most familiar with) at least
	 * very low sea level. Dividing by 12 adds roughly 8%. */
	Map::initial_land_count += Map::initial_land_count / 12;
	Map::initial_land_count = std::min(Map::initial_land_count, Map::size);
}

/**
 * Get a tile from the virtual XY-coordinate.
 * Coordinates outside of the map are clamped to the map edge.
 * @param x The virtual x coordinate of the tile.
 * @param y The virtual y coordinate of the tile.
 * @return The TileIndex calculated by the coordinate, clamped to the map bounds.
 */
TileIndex TileVirtXYClampedToMap(int x, int y)
{
	return TileIndex{(static_cast<uint>(Clamp<int>(y / static_cast<int>(TILE_SIZE), 0, Map::MaxY())) << Map::LogX()) + static_cast<uint>(Clamp<int>(x / static_cast<int>(TILE_SIZE), 0, Map::MaxX()))};
}

#ifdef _DEBUG
TileIndex TileAdd(TileIndex tile, TileIndexDiff offset)
{
	int dx = offset & Map::MaxX();
	if (dx >= (int)Map::SizeX() / 2) dx -= Map::SizeX();
	int dy = (offset - dx) / (int)Map::SizeX();

	uint32_t x = TileX(tile) + dx;
	uint32_t y = TileY(tile) + dy;

	assert(x < Map::SizeX());
	assert(y < Map::SizeY() * Map::LayerCount());
	assert(TileXY(x, y) == tile + offset);

	return TileXY(x, y);
}
#endif

/**
 * This function checks if we add addx/addy to tile, if we
 * do wrap around the edges. For example, tile = (10,2) and
 * addx = +3 and addy = -4. This function will now return
 * INVALID_TILE, because the y is wrapped. This is needed in
 * for example, farmland. When the tile is not wrapped,
 * the result will be tile + TileDiffXY(addx, addy)
 *
 * @param tile the 'starting' point of the adding
 * @param addx the amount of tiles in the X direction to add
 * @param addy the amount of tiles in the Y direction to add
 * @return translated tile, or INVALID_TILE when it would've wrapped.
 */
TileIndex TileAddWrap(TileIndex tile, int addx, int addy)
{
	const uint layer = GetTileLayer(tile);
	uint x = TileX(tile) + addx;
	uint y = TileLayerY(tile) + addy;

	/* Disallow void tiles at the north border. The underground layer always has a void border. */
	if ((x == 0 || y == 0) && (_settings_game.construction.freeform_edges || layer != MAP_LAYER_SURFACE)) return INVALID_TILE;

	/* Are we about to wrap? */
	if (x >= Map::MaxX() || y >= Map::MaxY()) return INVALID_TILE;

	return TileXY(x, y + layer * Map::SizeY());
}

/** 'Lookup table' for tile offsets given an Axis */
extern const AxisIndexArray<TileIndexDiffC> _tileoffs_by_axis{{{
	{1, 0}, // Axis::X
	{0, 1}, // Axis::Y
}}};

/** 'Lookup table' for tile offsets given a DiagDirection */
extern const DiagDirectionIndexArray<TileIndexDiffC> _tileoffs_by_diagdir{{{
	{-1,  0}, // DiagDirection::NE
	{ 0,  1}, // DiagDirection::SE
	{ 1,  0}, // DiagDirection::SW
	{ 0, -1}, // DiagDirection::NW
}}};

/** 'Lookup table' for tile offsets given a Direction */
extern const DirectionIndexArray<TileIndexDiffC> _tileoffs_by_dir{{{
	{-1, -1}, // Direction::N
	{-1,  0}, // Direction::NE
	{-1,  1}, // Direction::E
	{ 0,  1}, // Direction::SE
	{ 1,  1}, // Direction::S
	{ 1,  0}, // Direction::SW
	{ 1, -1}, // Direction::W
	{ 0, -1}, // Direction::NW
}}};

/**
 * Gets the Manhattan distance between the two given tiles.
 * The Manhattan distance is the sum of the delta of both the
 * X and Y component.
 * Also known as L1-Norm
 * @param t0 the start tile
 * @param t1 the end tile
 * @return the distance
 */
uint DistanceManhattan(TileIndex t0, TileIndex t1)
{
	const uint dx = Delta(TileX(t0), TileX(t1));
	const uint dy = Delta(TileLayerY(t0), TileLayerY(t1));
	return dx + dy;
}


/**
 * Gets the 'Square' distance between the two given tiles.
 * The 'Square' distance is the square of the shortest (straight line)
 * distance between the two tiles.
 * Also known as Euclidean- or L2-Norm squared.
 * @param t0 the start tile
 * @param t1 the end tile
 * @return the distance
 */
uint DistanceSquare(TileIndex t0, TileIndex t1)
{
	const int dx = TileX(t0) - TileX(t1);
	const int dy = TileLayerY(t0) - TileLayerY(t1);
	return dx * dx + dy * dy;
}


/**
 * Gets the biggest distance component (x or y) between the two given tiles.
 * Also known as L-Infinity-Norm.
 * @param t0 the start tile
 * @param t1 the end tile
 * @return the distance
 */
uint DistanceMax(TileIndex t0, TileIndex t1)
{
	const uint dx = Delta(TileX(t0), TileX(t1));
	const uint dy = Delta(TileLayerY(t0), TileLayerY(t1));
	return std::max(dx, dy);
}


/**
 * Gets the biggest distance component (x or y) between the two given tiles
 * plus the Manhattan distance, i.e. two times the biggest distance component
 * and once the smallest component.
 * @param t0 the start tile
 * @param t1 the end tile
 * @return the distance
 */
uint DistanceMaxPlusManhattan(TileIndex t0, TileIndex t1)
{
	const uint dx = Delta(TileX(t0), TileX(t1));
	const uint dy = Delta(TileLayerY(t0), TileLayerY(t1));
	return dx > dy ? 2 * dx + dy : 2 * dy + dx;
}

/**
 * Param the minimum distance to an edge
 * @param tile the tile to get the distance from
 * @return the distance from the edge in tiles
 */
uint DistanceFromEdge(TileIndex tile)
{
	const uint xl = TileX(tile);
	const uint yl = TileLayerY(tile);
	const uint xh = Map::SizeX() - 1 - xl;
	const uint yh = Map::SizeY() - 1 - yl;
	const uint minl = std::min(xl, yl);
	const uint minh = std::min(xh, yh);
	return std::min(minl, minh);
}

/**
 * Gets the distance to the edge of the map in given direction.
 * @param tile the tile to get the distance from
 * @param dir the direction of interest
 * @return the distance from the edge in tiles
 */
uint DistanceFromEdgeDir(TileIndex tile, DiagDirection dir)
{
	switch (dir) {
		case DiagDirection::NE: return             TileX(tile) - (_settings_game.construction.freeform_edges ? 1 : 0);
		case DiagDirection::NW: return             TileLayerY(tile) - (_settings_game.construction.freeform_edges ? 1 : 0);
		case DiagDirection::SW: return Map::MaxX() - TileX(tile) - 1;
		case DiagDirection::SE: return Map::MaxY() - TileLayerY(tile) - 1;
		default: NOT_REACHED();
	}
}

/**
 * Finds the distance for the closest tile with water/land given a tile
 * @param tile  the tile to find the distance too
 * @param water whether to find water or land
 * @return distance to nearest water (max 0x7F) / land (max 0x1FF; 0x200 if there is no land)
 */
uint GetClosestWaterDistance(TileIndex tile, bool water)
{
	if (HasTileWaterGround(tile) == water) return 0;

	uint max_dist = water ? 0x7F : 0x200;

	int x = TileX(tile);
	int y = TileY(tile);

	uint max_x = Map::MaxX();
	uint max_y = Map::MaxY();
	uint min_xy = _settings_game.construction.freeform_edges ? 1 : 0;

	/* go in a 'spiral' with increasing manhattan distance in each iteration */
	for (uint dist = 1; dist < max_dist; dist++) {
		/* next 'diameter' */
		y--;

		/* going counter-clockwise around this square */
		for (DiagDirection dir : EnumRange(DiagDirection::End)) {
			static constexpr DiagDirectionIndexArray<int8_t> ddx{-1,  1,  1, -1};
			static constexpr DiagDirectionIndexArray<int8_t> ddy{ 1,  1, -1, -1};

			int dx = ddx[dir];
			int dy = ddy[dir];

			/* each side of this square has length 'dist' */
			for (uint a = 0; a < dist; a++) {
				/* TileType::Void tiles are not checked (interval is [min; max) for IsInsideMM())*/
				if (IsInsideMM(x, min_xy, max_x) && IsInsideMM(y, min_xy, max_y)) {
					TileIndex t = TileXY(x, y);
					if (HasTileWaterGround(t) == water) return dist;
				}
				x += dx;
				y += dy;
			}
		}
	}

	if (!water) {
		/* no land found - is this a water-only map? */
		for (const auto t : Map::Iterate()) {
			if (!IsTileType(t, TileType::Void) && !IsTileType(t, TileType::Water)) return 0x1FF;
		}
	}

	return max_dist;
}
