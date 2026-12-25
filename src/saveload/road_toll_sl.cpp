/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll_sl.cpp Code handling saving and loading of toll booths. */

#include "../stdafx.h"
#include "saveload.h"
#include "../road_toll.h"

#include "../safeguards.h"

static const SaveLoad _toll_booth_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(TollBooth, tile)),
	SaveLoad::Variable<VarFileType::U8>("owner", SLE_OBJECT_ADDRESS(TollBooth, owner)),
	SaveLoad::Variable<VarFileType::U8>("fee_level", SLE_OBJECT_ADDRESS(TollBooth, fee_level)),
	SaveLoad::Variable<VarFileType::U8>("bus_fee_level", SLE_OBJECT_ADDRESS(TollBooth, bus_fee_level), SaveLoadVersion::UndergroundExtras),
	SaveLoad::Variable<VarFileType::U8>("truck_fee_level", SLE_OBJECT_ADDRESS(TollBooth, truck_fee_level), SaveLoadVersion::UndergroundExtras),
	SaveLoad::Variable<VarFileType::U32>("vehicles_this_year", SLE_OBJECT_ADDRESS(TollBooth, vehicles_this_year)),
	SaveLoad::Variable<VarFileType::U32>("vehicles_last_year", SLE_OBJECT_ADDRESS(TollBooth, vehicles_last_year)),
	SaveLoad::Variable<VarFileType::I64>("vehicle_income_this_year", SLE_OBJECT_ADDRESS(TollBooth, vehicle_income_this_year)),
	SaveLoad::Variable<VarFileType::I64>("vehicle_income_last_year", SLE_OBJECT_ADDRESS(TollBooth, vehicle_income_last_year)),
	SaveLoad::Variable<VarFileType::U32>("cars_this_year", SLE_OBJECT_ADDRESS(TollBooth, cars_this_year)),
	SaveLoad::Variable<VarFileType::U32>("cars_last_year", SLE_OBJECT_ADDRESS(TollBooth, cars_last_year)),
	SaveLoad::Variable<VarFileType::I64>("car_income_this_year", SLE_OBJECT_ADDRESS(TollBooth, car_income_this_year)),
	SaveLoad::Variable<VarFileType::I64>("car_income_last_year", SLE_OBJECT_ADDRESS(TollBooth, car_income_last_year)),
	SaveLoad::Variable<VarFileType::U32>("cars_this_month", SLE_OBJECT_ADDRESS(TollBooth, cars_this_month)),
	SaveLoad::Variable<VarFileType::U32>("cars_last_month", SLE_OBJECT_ADDRESS(TollBooth, cars_last_month)),
	SaveLoad::Variable<VarFileType::U32>("paid_this_month", SLE_OBJECT_ADDRESS(TollBooth, paid_this_month), SaveLoadVersion::TrafficLines),
	SaveLoad::Variable<VarFileType::U64>("history_valid", SLE_OBJECT_ADDRESS(TollBooth, history_valid), SaveLoadVersion::TrafficLines),
	SaveLoad::Array<VarFileType::U32, HISTORY_RECORDS>("history_traffic", SLE_OBJECT_ADDRESS(TollBooth, saved_traffic), SaveLoadVersion::TrafficLines),
	SaveLoad::Array<VarFileType::U32, HISTORY_RECORDS>("history_paid", SLE_OBJECT_ADDRESS(TollBooth, saved_paid), SaveLoadVersion::TrafficLines),
};

/** Toll booths on company roads. */
struct TOLLChunkHandler : ChunkHandler {
	TOLLChunkHandler() : ChunkHandler("TOLL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_toll_booth_desc);

		int index = 0;
		for (auto &[tile, tb] : _toll_booths) {
			for (uint i = 0; i < HISTORY_RECORDS; i++) {
				tb.saved_traffic[i] = tb.history[i].traffic;
				tb.saved_paid[i] = tb.history[i].paid;
			}
			SlSetArrayIndex(index++);
			SlObject(&tb, _toll_booth_desc);
		}
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlTableHeader(_toll_booth_desc);

		_toll_booths.clear();
		while (SlIterateArray() != -1) {
			TollBooth tb;
			SlObject(&tb, slt);
			if (IsSavegameVersionBefore(SaveLoadVersion::UndergroundExtras)) {
				/* There was one fee for everybody. */
				tb.bus_fee_level = tb.fee_level;
				tb.truck_fee_level = tb.fee_level;
			}
			for (uint i = 0; i < HISTORY_RECORDS; i++) tb.history[i] = TollHistory{tb.saved_traffic[i], tb.saved_paid[i]};
			_toll_booths[tb.tile] = tb;
		}
	}
};

static const TOLLChunkHandler TOLL;
static const ChunkHandlerRef road_toll_chunk_handlers[] = {
	TOLL,
};

extern const ChunkHandlerTable _road_toll_chunk_handlers(road_toll_chunk_handlers);
