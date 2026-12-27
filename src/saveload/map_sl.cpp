/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file map_sl.cpp Code handling saving and loading of map. */

#include "../stdafx.h"

#include "saveload.h"
#include "saveload_error.hpp"
#include "compat/map_sl_compat.h"

#include "../map_func.h"
#include "../core/bitmath_func.hpp"
#include "../fios.h"

#include "../safeguards.h"

static uint32_t _map_dim_x;
static uint32_t _map_dim_y;

static const SaveLoad _map_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("dim_x", SLE_GLOBAL_ADDRESS(_map_dim_x), SaveLoadVersion::MultipleRoadStops),
	SaveLoad::Variable<VarFileType::U32>("dim_y", SLE_GLOBAL_ADDRESS(_map_dim_y), SaveLoadVersion::MultipleRoadStops),
};

struct MAPSChunkHandler : ChunkHandler {
	MAPSChunkHandler() : ChunkHandler("MAPS", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_map_desc);

		_map_dim_x = Map::SizeX();
		_map_dim_y = Map::SizeY();

		SlSetArrayIndex(0);
		SlGlobList(_map_desc);
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlCompatTableHeader(_map_desc, _map_sl_compat);

		if (!IsSavegameVersionBefore(SaveLoadVersion::RiffToArray) && SlIterateArray() == -1) return;
		SlGlobList(slt);
		if (!IsSavegameVersionBefore(SaveLoadVersion::RiffToArray) && SlIterateArray() != -1) SlErrorCorrupt("Too many MAPS entries");

		Map::Allocate(_map_dim_x, _map_dim_y);
	}

	void LoadCheck(size_t) const override
	{
		const std::vector<SaveLoad> slt = SlCompatTableHeader(_map_desc, _map_sl_compat);

		if (!IsSavegameVersionBefore(SaveLoadVersion::RiffToArray) && SlIterateArray() == -1) return;
		SlGlobList(slt);
		if (!IsSavegameVersionBefore(SaveLoadVersion::RiffToArray) && SlIterateArray() != -1) SlErrorCorrupt("Too many MAPS entries");

		_load_check_data.map_size_x = _map_dim_x;
		_load_check_data.map_size_y = _map_dim_y;
	}
};

/**
 * Get the number of tiles stored in the map arrays of the savegame being loaded.
 * Savegames from before the underground only contain the surface, those with two or four
 * full layers stored them all; newer ones store the surface there and the underground in MAPU.
 * @return The number of tiles to load.
 */
static uint GetSavedMapSize()
{
	if (IsSavegameVersionBefore(SaveLoadVersion::UndergroundLayer)) return Map::Size();
	if (IsSavegameVersionBefore(SaveLoadVersion::UndergroundLayers)) return Map::Size() * 2;
	if (IsSavegameVersionBefore(SaveLoadVersion::UndergroundLevels)) return Map::Size() * 4;
	return Map::Size();
}

/**
 * Get where a tile of the map arrays of the savegame being loaded goes. Old savegames had
 * full underground layers right below each other; layer k becomes height level -k.
 * @param i The index in the savegame.
 * @return The tile.
 */
static TileIndex LoadedTile(TileIndex i)
{
	if (i.base() < Map::Size()) return i;
	const int old_layer = static_cast<int>(i.base() / Map::Size());
	return TileOnLayer(i, GetLevelLayer(-old_layer));
}

static constexpr uint MAP_SL_BUF_SIZE = MIN_MAP_SIZE * MIN_MAP_SIZE; ///< Buffer size for saving/loading the map array. Sized to the smallest map.

struct MAPTChunkHandler : ChunkHandler {
	MAPTChunkHandler() : ChunkHandler("MAPT", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).type() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).type();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAPHChunkHandler : ChunkHandler {
	MAPHChunkHandler() : ChunkHandler("MAPH", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).height() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).height();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAPOChunkHandler : ChunkHandler {
	MAPOChunkHandler() : ChunkHandler("MAPO", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m1() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m1();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAP2ChunkHandler : ChunkHandler {
	MAP2ChunkHandler() : ChunkHandler("MAP2", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy(buf.data(), MAP_SL_BUF_SIZE,
				/* In those versions the m2 was 8 bits */
				IsSavegameVersionBefore(SaveLoadVersion::BigMap) ? VarType{VarFileType::U8, VarMemType::U16} : VarTypes::U16
			);
			for (auto b : buf) Tile(LoadedTile(i++)).m2() = b;
		}
	}

	void Save() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(static_cast<uint32_t>(size) * sizeof(uint16_t));
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m2();
			SlCopy<VarFileType::U16>(buf);
		}
	}
};

struct M3LOChunkHandler : ChunkHandler {
	M3LOChunkHandler() : ChunkHandler("M3LO", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m3() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m3();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct M3HIChunkHandler : ChunkHandler {
	M3HIChunkHandler() : ChunkHandler("M3HI", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m4() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m4();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAP5ChunkHandler : ChunkHandler {
	MAP5ChunkHandler() : ChunkHandler("MAP5", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m5() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m5();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAPEChunkHandler : ChunkHandler {
	MAPEChunkHandler() : ChunkHandler("MAPE", ChunkType::Riff) {}

	void Load() const override
	{
		uint size = GetSavedMapSize();

		if (IsSavegameVersionBefore(SaveLoadVersion::BridgeWormhole)) {
			/* Since this loads 4 tiles per read byte, amend the buffer size to suit. */
			std::array<uint8_t, MAP_SL_BUF_SIZE / 4> buf;
			for (TileIndex i{}; i != size;) {
				SlCopy<VarFileType::U8>(buf);
				for (auto b : buf) {
					Tile(LoadedTile(i++)).m6() = GB(b, 0, 2);
					Tile(LoadedTile(i++)).m6() = GB(b, 2, 2);
					Tile(LoadedTile(i++)).m6() = GB(b, 4, 2);
					Tile(LoadedTile(i++)).m6() = GB(b, 6, 2);
				}
			}
		} else {
			std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
			for (TileIndex i{}; i != size;) {
				SlCopy<VarFileType::U8>(buf);
				for (auto b : buf) Tile(LoadedTile(i++)).m6() = b;
			}
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m6();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAP7ChunkHandler : ChunkHandler {
	MAP7ChunkHandler() : ChunkHandler("MAP7", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U8>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m7() = b;
		}
	}

	void Save() const override
	{
		std::array<uint8_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(size);
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m7();
			SlCopy<VarFileType::U8>(buf);
		}
	}
};

struct MAP8ChunkHandler : ChunkHandler {
	MAP8ChunkHandler() : ChunkHandler("MAP8", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U16>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m8() = b;
		}
	}

	void Save() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(static_cast<uint32_t>(size) * sizeof(uint16_t));
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m8();
			SlCopy<VarFileType::U16>(buf);
		}
	}
};

/** The bits of owners that do not fit in their old place. */
struct MAP9ChunkHandler : ChunkHandler {
	MAP9ChunkHandler() : ChunkHandler("MAP9", ChunkType::Riff) {}

	void Load() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = GetSavedMapSize();

		for (TileIndex i{}; i != size;) {
			SlCopy<VarFileType::U16>(buf);
			for (auto b : buf) Tile(LoadedTile(i++)).m9() = b;
		}
	}

	void Save() const override
	{
		std::array<uint16_t, MAP_SL_BUF_SIZE> buf;
		uint size = Map::Size();

		SlSetLength(static_cast<uint32_t>(size) * sizeof(uint16_t));
		for (TileIndex i{}; i != size;) {
			for (auto &b : buf) b = Tile(i++).m9();
			SlCopy<VarFileType::U16>(buf);
		}
	}
};

/** Size of one stored underground page in the savegame: layer, page number and the tile data. */
static constexpr size_t MAPU_PAGE_TILES = UNDERGROUND_PAGE_SIZE * UNDERGROUND_PAGE_SIZE;
static constexpr size_t MAPU_RECORD_SIZE = 2 + 4 + MAPU_PAGE_TILES * 14;
static constexpr size_t MAPU_OLD_RECORD_SIZE = 2 + 4 + MAPU_PAGE_TILES * 12; ///< The size before there could be 100 companies.

/**
 * Get the first tile of an underground page.
 * @param layer The underground layer.
 * @param page The page number within the layer.
 * @return The tile at the north corner of the page.
 */
static TileIndex FirstTileOfPage(uint layer, uint page)
{
	const uint x = (page << UNDERGROUND_PAGE_BITS) & Map::MaxX();
	const uint y = (page >> (Map::LogX() - UNDERGROUND_PAGE_BITS)) << UNDERGROUND_PAGE_BITS;
	return TileXY(x, y + layer * Map::SizeY());
}

/** The underground: only the pages where something was dug. */
struct MAPUChunkHandler : ChunkHandler {
	MAPUChunkHandler() : ChunkHandler("MAPU", ChunkType::Riff) {}

	void Save() const override
	{
		const uint pages_per_layer = Map::Size() >> (2 * UNDERGROUND_PAGE_BITS);
		std::vector<std::pair<uint, uint>> pages;
		for (uint layer = MAP_LAYER_UNDERGROUND; layer < Map::LayerCount(); layer++) {
			for (uint page = 0; page < pages_per_layer; page++) {
				if (Map::IsStored(FirstTileOfPage(layer, page))) pages.emplace_back(layer, page);
			}
		}

		SlSetLength(pages.size() * MAPU_RECORD_SIZE);
		std::array<uint8_t, MAPU_RECORD_SIZE> buf;
		for (const auto &[layer, page] : pages) {
			size_t pos = 0;
			auto put8 = [&](uint8_t v) { buf[pos++] = v; };
			auto put16 = [&](uint16_t v) { put8(GB(v, 8, 8)); put8(GB(v, 0, 8)); };
			put16(static_cast<uint16_t>(layer));
			put16(static_cast<uint16_t>(page >> 16));
			put16(static_cast<uint16_t>(page));
			const TileIndex first = FirstTileOfPage(layer, page);
			for (uint y = 0; y < UNDERGROUND_PAGE_SIZE; y++) {
				for (uint x = 0; x < UNDERGROUND_PAGE_SIZE; x++) {
					Tile t(TileAddXY(first, x, y));
					put8(t.type()); put8(t.height()); put8(t.m1()); put16(t.m2());
					put8(t.m3()); put8(t.m4()); put8(t.m5()); put8(t.m6()); put8(t.m7()); put16(t.m8()); put16(t.m9());
				}
			}
			assert(pos == MAPU_RECORD_SIZE);
			SlCopy<VarFileType::U8>(buf);
		}
	}

	void Load() const override
	{
		const size_t length = SlGetFieldLength();
		const bool old = IsSavegameVersionBefore(SaveLoadVersion::HundredCompanies);
		const size_t record_size = old ? MAPU_OLD_RECORD_SIZE : MAPU_RECORD_SIZE;
		if (length % record_size != 0) SlErrorCorrupt("Invalid MAPU chunk length");
		const uint pages_per_layer = Map::Size() >> (2 * UNDERGROUND_PAGE_BITS);
		std::array<uint8_t, MAPU_RECORD_SIZE> buf;
		for (size_t n = length / record_size; n > 0; n--) {
			std::span<uint8_t> record{buf.data(), record_size};
			SlCopy<VarFileType::U8>(record);
			size_t pos = 0;
			auto get8 = [&]() { return buf[pos++]; };
			auto get16 = [&]() { uint16_t hi = get8(); return static_cast<uint16_t>((hi << 8) | get8()); };
			const uint layer = get16();
			uint page = static_cast<uint>(get16()) << 16;
			page |= get16();
			if (layer < MAP_LAYER_UNDERGROUND || layer >= Map::LayerCount() || page >= pages_per_layer) SlErrorCorrupt("Invalid MAPU page");
			const TileIndex first = FirstTileOfPage(layer, page);
			for (uint y = 0; y < UNDERGROUND_PAGE_SIZE; y++) {
				for (uint x = 0; x < UNDERGROUND_PAGE_SIZE; x++) {
					Tile t(TileAddXY(first, x, y));
					t.type() = get8(); t.height() = get8(); t.m1() = get8(); t.m2() = get16();
					t.m3() = get8(); t.m4() = get8(); t.m5() = get8(); t.m6() = get8(); t.m7() = get8(); t.m8() = get16();
					if (!old) t.m9() = get16();
				}
			}
		}
	}
};

static const MAPSChunkHandler MAPS;
static const MAPTChunkHandler MAPT;
static const MAPHChunkHandler MAPH;
static const MAPOChunkHandler MAPO;
static const MAP2ChunkHandler MAP2;
static const M3LOChunkHandler M3LO;
static const M3HIChunkHandler M3HI;
static const MAP5ChunkHandler MAP5;
static const MAPEChunkHandler MAPE;
static const MAP7ChunkHandler MAP7;
static const MAP8ChunkHandler MAP8;
static const MAP9ChunkHandler MAP9;
static const MAPUChunkHandler MAPU;
static const ChunkHandlerRef map_chunk_handlers[] = {
	MAPS,
	MAPT,
	MAPH,
	MAPO,
	MAP2,
	M3LO,
	M3HI,
	MAP5,
	MAPE,
	MAP7,
	MAP8,
	MAP9,
	MAPU,
};

extern const ChunkHandlerTable _map_chunk_handlers(map_chunk_handlers);
