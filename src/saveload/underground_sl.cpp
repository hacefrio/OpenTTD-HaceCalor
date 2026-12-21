/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_sl.cpp Code handling saving and loading of ventilation shafts. */

#include "../stdafx.h"
#include "saveload.h"
#include "../underground_economy.h"
#include "../road_toll.h"
#include "../town.h"
#include "../passenger_map.h"

#include "../safeguards.h"

/** One shaft, for saving. */
struct VentShaftSave {
	TileIndex tile = INVALID_TILE; ///< Surface tile of the shaft.
};

static const SaveLoad _vent_shaft_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(VentShaftSave, tile)),
};

/** Ventilation shafts of the underground. */
struct VENTChunkHandler : ChunkHandler {
	VENTChunkHandler() : ChunkHandler("VENT", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_vent_shaft_desc);
		int index = 0;
		for (TileIndex tile : _vent_shafts) {
			VentShaftSave vs{tile};
			SlSetArrayIndex(index++);
			SlObject(&vs, _vent_shaft_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_vent_shaft_desc);
		_vent_shafts.clear();
		while (SlIterateArray() != -1) {
			VentShaftSave vs;
			SlObject(&vs, _vent_shaft_desc);
			_vent_shafts.insert(vs.tile);
		}
		InvalidateVentCoverage();
	}
};

/** Traffic of one road tile, for saving. */
struct RoadTrafficSave {
	TileIndex tile = INVALID_TILE; ///< The road tile.
	uint32_t this_month = 0; ///< Vehicles so far this month.
	uint32_t last_month = 0; ///< Vehicles in the last full month.
};

static const SaveLoad _road_traffic_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(RoadTrafficSave, tile)),
	SaveLoad::Variable<VarFileType::U32>("this_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, this_month)),
	SaveLoad::Variable<VarFileType::U32>("last_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, last_month)),
};

/** Road vehicles counted on each road tile. */
struct TRAFChunkHandler : ChunkHandler {
	TRAFChunkHandler() : ChunkHandler("TRAF", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_road_traffic_desc);
		int index = 0;
		for (const auto &[tile, rt] : _road_traffic) {
			RoadTrafficSave s{tile, rt.this_month, rt.last_month};
			SlSetArrayIndex(index++);
			SlObject(&s, _road_traffic_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_road_traffic_desc);
		_road_traffic.clear();
		while (SlIterateArray() != -1) {
			RoadTrafficSave s;
			SlObject(&s, _road_traffic_desc);
			_road_traffic[s.tile] = RoadTraffic{s.this_month, s.last_month};
		}
	}
};

/** Passengers carried over each place of the map. */
struct PAXTChunkHandler : ChunkHandler {
	PAXTChunkHandler() : ChunkHandler("PAXT", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_road_traffic_desc);
		int index = 0;
		for (const auto &[tile, pt] : _passenger_traffic) {
			RoadTrafficSave s{tile, pt.this_month, pt.last_month};
			SlSetArrayIndex(index++);
			SlObject(&s, _road_traffic_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_road_traffic_desc);
		_passenger_traffic.clear();
		while (SlIterateArray() != -1) {
			RoadTrafficSave s;
			SlObject(&s, _road_traffic_desc);
			_passenger_traffic[s.tile] = PassengerTraffic{s.this_month, s.last_month};
		}
	}
};

/** Population history of one town or of the world, for saving. */
struct PopulationHistorySave {
	ValidHistoryMask valid = 0; ///< Mask of valid records.
	std::array<uint32_t, HISTORY_RECORDS> population{}; ///< Population of each record.
};

static const SaveLoad _population_history_desc[] = {
	SaveLoad::Variable<VarFileType::U64>("valid", SLE_OBJECT_ADDRESS(PopulationHistorySave, valid)),
	SaveLoad::Array<VarFileType::U32, HISTORY_RECORDS>("population", SLE_OBJECT_ADDRESS(PopulationHistorySave, population)),
};

/** Population history for the population graph: index 0 is the world, town N is index N + 1. */
struct POPHChunkHandler : ChunkHandler {
	POPHChunkHandler() : ChunkHandler("POPH", ChunkType::Table) {}

	static void SaveOne(int index, ValidHistoryMask valid, const HistoryData<Town::PopulationHistory> &history)
	{
		PopulationHistorySave s;
		s.valid = valid;
		for (uint i = 0; i < HISTORY_RECORDS; i++) s.population[i] = history[i].population;
		SlSetArrayIndex(index);
		SlObject(&s, _population_history_desc);
	}

	void Save() const override
	{
		SlTableHeader(_population_history_desc);
		SaveOne(0, _world_population_valid, _world_population_history);
		for (const Town *t : Town::Iterate()) SaveOne(t->index.base() + 1, t->population_valid, t->population_history);
	}

	void Load() const override
	{
		SlTableHeader(_population_history_desc);
		int index;
		while ((index = SlIterateArray()) != -1) {
			PopulationHistorySave s;
			SlObject(&s, _population_history_desc);
			HistoryData<Town::PopulationHistory> *history = nullptr;
			ValidHistoryMask *valid = nullptr;
			if (index == 0) {
				history = &_world_population_history;
				valid = &_world_population_valid;
			} else if (Town *t = Town::GetIfValid(index - 1); t != nullptr) {
				history = &t->population_history;
				valid = &t->population_valid;
			}
			if (history == nullptr) continue;
			*valid = s.valid;
			for (uint i = 0; i < HISTORY_RECORDS; i++) (*history)[i].population = s.population[i];
		}
	}
};

static const VENTChunkHandler VENT;
static const TRAFChunkHandler TRAF;
static const POPHChunkHandler POPH;
static const PAXTChunkHandler PAXT;
static const ChunkHandlerRef underground_chunk_handlers[] = {
	VENT,
	TRAF,
	POPH,
	PAXT,
};

extern const ChunkHandlerTable _underground_chunk_handlers(underground_chunk_handlers);
