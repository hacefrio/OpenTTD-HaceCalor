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
#include "../concessions.h"
#include "../signal_rules.h"
#include "../rail_map.h"
#include "../game_stats.h"
#include "../gameplay.h"
#include "../challenges.h"
#include "../build_plan.h"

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
	uint32_t cars_this_month = 0; ///< Private cars so far this month.
	uint32_t cars_last_month = 0; ///< Private cars in the last full month.
};

static const SaveLoad _road_traffic_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(RoadTrafficSave, tile)),
	SaveLoad::Variable<VarFileType::U32>("this_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, this_month)),
	SaveLoad::Variable<VarFileType::U32>("last_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, last_month)),
	SaveLoad::Variable<VarFileType::U32>("cars_this_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, cars_this_month)),
	SaveLoad::Variable<VarFileType::U32>("cars_last_month", SLE_OBJECT_ADDRESS(RoadTrafficSave, cars_last_month)),
};

/** Road vehicles counted on each road tile. */
struct TRAFChunkHandler : ChunkHandler {
	TRAFChunkHandler() : ChunkHandler("TRAF", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_road_traffic_desc);
		int index = 0;
		for (const auto &[tile, rt] : _road_traffic) {
			RoadTrafficSave s{tile, rt.this_month, rt.last_month, rt.cars_this_month, rt.cars_last_month};
			SlSetArrayIndex(index++);
			SlObject(&s, _road_traffic_desc);
		}
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlTableHeader(_road_traffic_desc);
		_road_traffic.clear();
		while (SlIterateArray() != -1) {
			RoadTrafficSave s;
			SlObject(&s, slt);
			_road_traffic[s.tile] = RoadTraffic{s.this_month, s.last_month, s.cars_this_month, s.cars_last_month};
		}
		UpdateBusyRoads();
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
		const std::vector<SaveLoad> slt = SlTableHeader(_road_traffic_desc);
		_passenger_traffic.clear();
		while (SlIterateArray() != -1) {
			RoadTrafficSave s;
			SlObject(&s, slt);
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

/** Statistics of one line, for saving. */
struct LineStatsSave {
	uint32_t order_list = 0; ///< The order list of the line.
	uint64_t valid = 0; ///< Mask of valid records.
	std::array<int64_t, HISTORY_RECORDS> profit{}; ///< Profit of each record.
	std::array<uint8_t, HISTORY_RECORDS> load{}; ///< Load of each record.
	uint64_t load_sum = 0; ///< Load samples this month.
	uint32_t load_samples = 0; ///< Number of load samples this month.
};

static const SaveLoad _line_stats_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("order_list", SLE_OBJECT_ADDRESS(LineStatsSave, order_list)),
	SaveLoad::Variable<VarFileType::U64>("valid", SLE_OBJECT_ADDRESS(LineStatsSave, valid)),
	SaveLoad::Array<VarFileType::I64, HISTORY_RECORDS>("profit", SLE_OBJECT_ADDRESS(LineStatsSave, profit)),
	SaveLoad::Array<VarFileType::U8, HISTORY_RECORDS>("load", SLE_OBJECT_ADDRESS(LineStatsSave, load)),
	SaveLoad::Variable<VarFileType::U64>("load_sum", SLE_OBJECT_ADDRESS(LineStatsSave, load_sum)),
	SaveLoad::Variable<VarFileType::U32>("load_samples", SLE_OBJECT_ADDRESS(LineStatsSave, load_samples)),
};

/** Profit and load of each line over time. */
struct LNSTChunkHandler : ChunkHandler {
	LNSTChunkHandler() : ChunkHandler("LNST", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_line_stats_desc);
		int index = 0;
		for (const auto &[ol, ls] : _line_stats) {
			LineStatsSave s;
			s.order_list = ol.base();
			s.valid = ls.valid;
			for (uint i = 0; i < HISTORY_RECORDS; i++) {
				s.profit[i] = ls.history[i].profit.base();
				s.load[i] = ls.history[i].load;
			}
			s.load_sum = ls.load_sum;
			s.load_samples = ls.load_samples;
			SlSetArrayIndex(index++);
			SlObject(&s, _line_stats_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_line_stats_desc);
		_line_stats.clear();
		while (SlIterateArray() != -1) {
			LineStatsSave s;
			SlObject(&s, _line_stats_desc);
			LineStats &ls = _line_stats[OrderListID(s.order_list)];
			ls.valid = s.valid;
			for (uint i = 0; i < HISTORY_RECORDS; i++) ls.history[i] = LineHistory{s.profit[i], s.load[i]};
			ls.load_sum = s.load_sum;
			ls.load_samples = s.load_samples;
		}
	}
};

/** Profit of one vehicle at the end of the last month, for saving. */
struct VehicleProfitMarkSave {
	uint32_t vehicle = 0; ///< The vehicle.
	int64_t profit = 0; ///< Its profit this year then.
	int32_t age = 0; ///< Its age then.
};

static const SaveLoad _vehicle_profit_mark_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("vehicle", SLE_OBJECT_ADDRESS(VehicleProfitMarkSave, vehicle)),
	SaveLoad::Variable<VarFileType::I64>("profit", SLE_OBJECT_ADDRESS(VehicleProfitMarkSave, profit)),
	SaveLoad::Variable<VarFileType::I32>("age", SLE_OBJECT_ADDRESS(VehicleProfitMarkSave, age)),
};

/** Profit of each vehicle at the end of the last month, to know the profit of each month. */
struct VPMKChunkHandler : ChunkHandler {
	VPMKChunkHandler() : ChunkHandler("VPMK", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_vehicle_profit_mark_desc);
		int index = 0;
		for (const auto &[v, mark] : _vehicle_profit_marks) {
			VehicleProfitMarkSave s{v.base(), mark.profit.base(), mark.age};
			SlSetArrayIndex(index++);
			SlObject(&s, _vehicle_profit_mark_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_vehicle_profit_mark_desc);
		_vehicle_profit_marks.clear();
		while (SlIterateArray() != -1) {
			VehicleProfitMarkSave s;
			SlObject(&s, _vehicle_profit_mark_desc);
			_vehicle_profit_marks[VehicleID(s.vehicle)] = VehicleProfitMark{s.profit, s.age};
		}
	}
};

/** Income of one company from each cargo, for saving. */
struct CargoIncomeSave {
	uint8_t company = 0; ///< The company.
	std::array<int64_t, NUM_CARGO> this_year{}; ///< This year.
	std::array<int64_t, NUM_CARGO> last_year{}; ///< Last year.
};

static const SaveLoad _cargo_income_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(CargoIncomeSave, company)),
	SaveLoad::Array<VarFileType::I64, NUM_CARGO>("this_year", SLE_OBJECT_ADDRESS(CargoIncomeSave, this_year)),
	SaveLoad::Array<VarFileType::I64, NUM_CARGO>("last_year", SLE_OBJECT_ADDRESS(CargoIncomeSave, last_year)),
};

/** Income of each company from each cargo. */
struct CINCChunkHandler : ChunkHandler {
	CINCChunkHandler() : ChunkHandler("CINC", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_cargo_income_desc);
		int index = 0;
		for (const auto &[c, ci] : _cargo_income) {
			CargoIncomeSave s;
			s.company = c.base();
			for (uint i = 0; i < NUM_CARGO; i++) {
				s.this_year[i] = ci.this_year[i].base();
				s.last_year[i] = ci.last_year[i].base();
			}
			SlSetArrayIndex(index++);
			SlObject(&s, _cargo_income_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_cargo_income_desc);
		_cargo_income.clear();
		while (SlIterateArray() != -1) {
			CargoIncomeSave s;
			SlObject(&s, _cargo_income_desc);
			CargoIncome &ci = _cargo_income[CompanyID(s.company)];
			for (uint i = 0; i < NUM_CARGO; i++) {
				ci.this_year[i] = s.this_year[i];
				ci.last_year[i] = s.last_year[i];
			}
		}
	}
};

/** Cargo passed on between two companies, for saving. */
struct ConnectionSave {
	uint8_t company = 0; ///< Company that carried it on.
	uint8_t from = 0; ///< Company that brought it.
	Connection c{}; ///< The numbers.
};

static const SaveLoad _connection_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(ConnectionSave, company)),
	SaveLoad::Variable<VarFileType::U8>("from", SLE_OBJECT_ADDRESS(ConnectionSave, from)),
	SaveLoad::Variable<VarFileType::U64>("amount_this_year", SLE_OBJECT_ADDRESS(ConnectionSave, c.amount_this_year)),
	SaveLoad::Variable<VarFileType::U64>("amount_last_year", SLE_OBJECT_ADDRESS(ConnectionSave, c.amount_last_year)),
	SaveLoad::Variable<VarFileType::I64>("income_this_year", SLE_OBJECT_ADDRESS(ConnectionSave, c.income_this_year)),
	SaveLoad::Variable<VarFileType::I64>("income_last_year", SLE_OBJECT_ADDRESS(ConnectionSave, c.income_last_year)),
};

/** Cargo passed on between companies. */
struct CONNChunkHandler : ChunkHandler {
	CONNChunkHandler() : ChunkHandler("CONN", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_connection_desc);
		int index = 0;
		for (const auto &[companies, c] : _connections) {
			ConnectionSave s{companies.first.base(), companies.second.base(), c};
			SlSetArrayIndex(index++);
			SlObject(&s, _connection_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_connection_desc);
		_connections.clear();
		while (SlIterateArray() != -1) {
			ConnectionSave s;
			SlObject(&s, _connection_desc);
			_connections[{CompanyID(s.company), CompanyID(s.from)}] = s.c;
		}
	}
};

/** What one company paid another one, for saving. */
struct InfraAccountSave {
	uint8_t receiver = 0; ///< Who got it.
	uint8_t payer = 0; ///< Who paid.
	InfraAccount a{}; ///< The numbers.
};

static const SaveLoad _infra_account_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("receiver", SLE_OBJECT_ADDRESS(InfraAccountSave, receiver)),
	SaveLoad::Variable<VarFileType::U8>("payer", SLE_OBJECT_ADDRESS(InfraAccountSave, payer)),
	SaveLoad::Variable<VarFileType::I64>("this_year", SLE_OBJECT_ADDRESS(InfraAccountSave, a.this_year)),
	SaveLoad::Variable<VarFileType::I64>("last_year", SLE_OBJECT_ADDRESS(InfraAccountSave, a.last_year)),
};

/** What companies paid each other for their roads, tracks and stations. */
struct INFAChunkHandler : ChunkHandler {
	INFAChunkHandler() : ChunkHandler("INFA", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_infra_account_desc);
		int index = 0;
		for (const auto &[companies, a] : _infra_accounts) {
			InfraAccountSave s{companies.first.base(), companies.second.base(), a};
			SlSetArrayIndex(index++);
			SlObject(&s, _infra_account_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_infra_account_desc);
		_infra_accounts.clear();
		while (SlIterateArray() != -1) {
			InfraAccountSave s;
			SlObject(&s, _infra_account_desc);
			_infra_accounts[{CompanyID(s.receiver), CompanyID(s.payer)}] = s.a;
		}
	}
};

/** Income of one station, for saving. */
struct StationIncomeSave {
	uint16_t station = 0; ///< The station.
	int64_t this_month = 0; ///< This month.
	int64_t last_month = 0; ///< Last month.
};

static const SaveLoad _station_income_desc[] = {
	SaveLoad::Variable<VarFileType::U16>("station", SLE_OBJECT_ADDRESS(StationIncomeSave, station)),
	SaveLoad::Variable<VarFileType::I64>("this_month", SLE_OBJECT_ADDRESS(StationIncomeSave, this_month)),
	SaveLoad::Variable<VarFileType::I64>("last_month", SLE_OBJECT_ADDRESS(StationIncomeSave, last_month)),
};

/** Income of the cargo delivered at each station. */
struct SINCChunkHandler : ChunkHandler {
	SINCChunkHandler() : ChunkHandler("SINC", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_station_income_desc);
		int index = 0;
		for (const auto &[st, si] : _station_income) {
			StationIncomeSave s{st.base(), si.this_month.base(), si.last_month.base()};
			SlSetArrayIndex(index++);
			SlObject(&s, _station_income_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_station_income_desc);
		_station_income.clear();
		while (SlIterateArray() != -1) {
			StationIncomeSave s;
			SlObject(&s, _station_income_desc);
			_station_income[StationID(s.station)] = StationIncome{s.this_month, s.last_month};
		}
	}
};

/** One milestone, for saving. */
struct MilestoneSave {
	int32_t date = 0; ///< When.
	uint8_t kind = 0; ///< What.
	uint8_t company = 0; ///< The company.
	uint16_t town = 0; ///< The town.
	int64_t value = 0; ///< A number that depends on the kind.
};

static const SaveLoad _milestone_desc[] = {
	SaveLoad::Variable<VarFileType::I32>("date", SLE_OBJECT_ADDRESS(MilestoneSave, date)),
	SaveLoad::Variable<VarFileType::U8>("kind", SLE_OBJECT_ADDRESS(MilestoneSave, kind)),
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(MilestoneSave, company)),
	SaveLoad::Variable<VarFileType::U16>("town", SLE_OBJECT_ADDRESS(MilestoneSave, town)),
	SaveLoad::Variable<VarFileType::I64>("value", SLE_OBJECT_ADDRESS(MilestoneSave, value)),
};

/** The milestones of the game. */
struct MILEChunkHandler : ChunkHandler {
	MILEChunkHandler() : ChunkHandler("MILE", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_milestone_desc);
		int index = 0;
		for (const Milestone &m : _milestones) {
			MilestoneSave s{m.date.base(), to_underlying(m.kind), m.company.base(), m.town.base(), m.value};
			SlSetArrayIndex(index++);
			SlObject(&s, _milestone_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_milestone_desc);
		_milestones.clear();
		while (SlIterateArray() != -1) {
			MilestoneSave s;
			SlObject(&s, _milestone_desc);
			if (s.kind >= to_underlying(MilestoneKind::End)) continue;
			_milestones.push_back({TimerGameCalendar::Date{s.date}, static_cast<MilestoneKind>(s.kind), CompanyID(s.company), TownID(s.town), s.value});
		}
	}
};

/** What one company or town has reached, for saving. */
struct MilestoneStateSave {
	uint16_t id = 0; ///< The company or town.
	uint8_t firsts = 0; ///< Firsts reached; companies only.
	uint8_t level = 0; ///< Value or population marks reached.
	bool has_best = false; ///< Whether the best result is known; companies only.
	int64_t best = 0; ///< Best yearly result; companies only.
};

static const SaveLoad _milestone_state_desc[] = {
	SaveLoad::Variable<VarFileType::U16>("id", SLE_OBJECT_ADDRESS(MilestoneStateSave, id)),
	SaveLoad::Variable<VarFileType::U8>("firsts", SLE_OBJECT_ADDRESS(MilestoneStateSave, firsts)),
	SaveLoad::Variable<VarFileType::U8>("level", SLE_OBJECT_ADDRESS(MilestoneStateSave, level)),
	SaveLoad::Variable<VarFileType::Bool>("has_best", SLE_OBJECT_ADDRESS(MilestoneStateSave, has_best)),
	SaveLoad::Variable<VarFileType::I64>("best", SLE_OBJECT_ADDRESS(MilestoneStateSave, best)),
};

/** What each company has reached, so each milestone is noted once. */
struct CMILChunkHandler : ChunkHandler {
	CMILChunkHandler() : ChunkHandler("CMIL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_milestone_state_desc);
		int index = 0;
		for (const auto &[c, cm] : _company_milestones) {
			MilestoneStateSave s{c.base(), cm.firsts, cm.value_level, cm.has_best, cm.best_result.base()};
			SlSetArrayIndex(index++);
			SlObject(&s, _milestone_state_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_milestone_state_desc);
		_company_milestones.clear();
		while (SlIterateArray() != -1) {
			MilestoneStateSave s;
			SlObject(&s, _milestone_state_desc);
			_company_milestones[CompanyID(static_cast<uint8_t>(s.id))] = CompanyMilestones{s.firsts, s.level, s.has_best, s.best};
		}
	}
};

/** What population each town has reached, so each milestone is noted once. */
struct TMILChunkHandler : ChunkHandler {
	TMILChunkHandler() : ChunkHandler("TMIL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_milestone_state_desc);
		int index = 0;
		for (const auto &[t, level] : _town_milestones) {
			MilestoneStateSave s{t.base(), 0, level, false, 0};
			SlSetArrayIndex(index++);
			SlObject(&s, _milestone_state_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_milestone_state_desc);
		_town_milestones.clear();
		while (SlIterateArray() != -1) {
			MilestoneStateSave s;
			SlObject(&s, _milestone_state_desc);
			_town_milestones[TownID(s.id)] = s.level;
		}
	}
};

/** The gameplay options and counters, for saving. */
struct GameplaySave {
	bool events = true; ///< Random events.
	bool track_wear = true; ///< Track wear.
	bool alerts = true; ///< Smart alerts.
	bool town_stops = true; ///< Common stops of towns.
	uint16_t rival_road_vehicles = GameplayOptions{}.rival_road_vehicles; ///< Road vehicles of a rival at most.
	uint8_t road_joining = to_underlying(GameplayOptions{}.road_joining); ///< Who may make junctions on the roads of companies.
	uint32_t next_contract_id = 1; ///< Number of the next contract.
	bool town_growth = GameplayOptions{}.town_growth; ///< Towns grow with the quality of their transport.
};

static const SaveLoad _gameplay_desc[] = {
	SaveLoad::Variable<VarFileType::Bool>("events", SLE_OBJECT_ADDRESS(GameplaySave, events)),
	SaveLoad::Variable<VarFileType::Bool>("track_wear", SLE_OBJECT_ADDRESS(GameplaySave, track_wear)),
	SaveLoad::Variable<VarFileType::Bool>("alerts", SLE_OBJECT_ADDRESS(GameplaySave, alerts)),
	SaveLoad::Variable<VarFileType::Bool>("town_stops", SLE_OBJECT_ADDRESS(GameplaySave, town_stops), SaveLoadVersion::TownStops),
	SaveLoad::Variable<VarFileType::U16>("rival_road_vehicles", SLE_OBJECT_ADDRESS(GameplaySave, rival_road_vehicles), SaveLoadVersion::RivalVehicles),
	SaveLoad::Variable<VarFileType::U8>("road_joining", SLE_OBJECT_ADDRESS(GameplaySave, road_joining)),
	SaveLoad::Variable<VarFileType::U32>("next_contract_id", SLE_OBJECT_ADDRESS(GameplaySave, next_contract_id)),
	SaveLoad::Variable<VarFileType::Bool>("town_growth", SLE_OBJECT_ADDRESS(GameplaySave, town_growth)),
};

/** The gameplay options. */
struct GPLOChunkHandler : ChunkHandler {
	GPLOChunkHandler() : ChunkHandler("GPLO", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_gameplay_desc);
		GameplaySave s{_gameplay_options.events, _gameplay_options.track_wear, _gameplay_options.alerts, _gameplay_options.town_stops, _gameplay_options.rival_road_vehicles, to_underlying(_gameplay_options.road_joining), _next_contract_id, _gameplay_options.town_growth};
		SlSetArrayIndex(0);
		SlObject(&s, _gameplay_desc);
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlTableHeader(_gameplay_desc);
		while (SlIterateArray() != -1) {
			GameplaySave s;
			SlObject(&s, slt);
			_gameplay_options = {s.events, s.track_wear, s.alerts, s.town_stops, s.rival_road_vehicles, s.road_joining < to_underlying(RoadJoining::End) ? static_cast<RoadJoining>(s.road_joining) : RoadJoining::Companies, s.town_growth};
			_next_contract_id = s.next_contract_id;
		}
	}
};

/** One random event, for saving. */
struct GameEventSave {
	uint8_t kind = 0; ///< What happens.
	uint16_t town = 0; ///< The town.
	uint16_t industry = 0; ///< The industry.
	int32_t start = 0; ///< When it started.
	int32_t end = 0; ///< When it ends.
};

static const SaveLoad _game_event_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("kind", SLE_OBJECT_ADDRESS(GameEventSave, kind)),
	SaveLoad::Variable<VarFileType::U16>("town", SLE_OBJECT_ADDRESS(GameEventSave, town)),
	SaveLoad::Variable<VarFileType::U16>("industry", SLE_OBJECT_ADDRESS(GameEventSave, industry)),
	SaveLoad::Variable<VarFileType::I32>("start", SLE_OBJECT_ADDRESS(GameEventSave, start)),
	SaveLoad::Variable<VarFileType::I32>("end", SLE_OBJECT_ADDRESS(GameEventSave, end)),
};

/** The random events going on. */
struct GEVTChunkHandler : ChunkHandler {
	GEVTChunkHandler() : ChunkHandler("GEVT", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_game_event_desc);
		int index = 0;
		for (const GameEvent &e : _game_events) {
			GameEventSave s{to_underlying(e.kind), e.town.base(), e.industry.base(), e.start.base(), e.end.base()};
			SlSetArrayIndex(index++);
			SlObject(&s, _game_event_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_game_event_desc);
		_game_events.clear();
		while (SlIterateArray() != -1) {
			GameEventSave s;
			SlObject(&s, _game_event_desc);
			if (s.kind >= to_underlying(GameEventKind::End)) continue;
			_game_events.push_back({static_cast<GameEventKind>(s.kind), TownID(s.town), IndustryID(s.industry), TimerGameEconomy::Date{s.start}, TimerGameEconomy::Date{s.end}});
		}
	}
};

/** One contract, for saving. */
struct ContractSave {
	uint32_t id = 0; ///< Number.
	uint8_t kind = 0; ///< What has to be done.
	uint16_t town = 0; ///< The town.
	uint16_t industry = 0; ///< The industry.
	uint8_t cargo = 0; ///< The cargo.
	uint32_t goal = 0; ///< Amount to deliver.
	uint32_t progress = 0; ///< Amount delivered.
	int64_t reward = 0; ///< The reward.
	uint8_t company = 0; ///< Who accepted it.
	int32_t offer_end = 0; ///< When the offer ends.
	int32_t deadline = 0; ///< When it has to be done.
	bool warned = false; ///< The company was warned.
	uint16_t other_town = 0; ///< Second town of a tender.
	std::array<int64_t, MAX_COMPANIES> bids{}; ///< Bids for a tender.
};

static const SaveLoad _contract_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("id", SLE_OBJECT_ADDRESS(ContractSave, id)),
	SaveLoad::Variable<VarFileType::U8>("kind", SLE_OBJECT_ADDRESS(ContractSave, kind)),
	SaveLoad::Variable<VarFileType::U16>("town", SLE_OBJECT_ADDRESS(ContractSave, town)),
	SaveLoad::Variable<VarFileType::U16>("industry", SLE_OBJECT_ADDRESS(ContractSave, industry)),
	SaveLoad::Variable<VarFileType::U8>("cargo", SLE_OBJECT_ADDRESS(ContractSave, cargo)),
	SaveLoad::Variable<VarFileType::U32>("goal", SLE_OBJECT_ADDRESS(ContractSave, goal)),
	SaveLoad::Variable<VarFileType::U32>("progress", SLE_OBJECT_ADDRESS(ContractSave, progress)),
	SaveLoad::Variable<VarFileType::I64>("reward", SLE_OBJECT_ADDRESS(ContractSave, reward)),
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(ContractSave, company)),
	SaveLoad::Variable<VarFileType::I32>("offer_end", SLE_OBJECT_ADDRESS(ContractSave, offer_end)),
	SaveLoad::Variable<VarFileType::I32>("deadline", SLE_OBJECT_ADDRESS(ContractSave, deadline)),
	SaveLoad::Variable<VarFileType::Bool>("warned", SLE_OBJECT_ADDRESS(ContractSave, warned)),
	SaveLoad::Variable<VarFileType::U16>("other_town", SLE_OBJECT_ADDRESS(ContractSave, other_town)),
	SaveLoad::Array<VarFileType::I64, OLD_MAX_COMPANIES>("bids", SLE_OBJECT_ADDRESS(ContractSave, bids), SaveLoadVersion::MinVersion, SaveLoadVersion::HundredCompanies),
	SaveLoad::Array<VarFileType::I64, MAX_COMPANIES>("bids", SLE_OBJECT_ADDRESS(ContractSave, bids), SaveLoadVersion::HundredCompanies),
};

/** One rule of a signal, for saving. */
struct SignalRuleSave {
	TileIndex tile = INVALID_TILE; ///< Where the signal is.
	uint8_t track = 0; ///< Its track.
	uint8_t effect = 0; ///< What the rule does.
	bool negate = false; ///< It is the other way round.
	uint8_t condition = 0; ///< Which trains it is for.
	uint32_t value = 0; ///< Value of the condition.
};

static const SaveLoad _signal_rule_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(SignalRuleSave, tile)),
	SaveLoad::Variable<VarFileType::U8>("track", SLE_OBJECT_ADDRESS(SignalRuleSave, track)),
	SaveLoad::Variable<VarFileType::U8>("effect", SLE_OBJECT_ADDRESS(SignalRuleSave, effect)),
	SaveLoad::Variable<VarFileType::Bool>("negate", SLE_OBJECT_ADDRESS(SignalRuleSave, negate)),
	SaveLoad::Variable<VarFileType::U8>("condition", SLE_OBJECT_ADDRESS(SignalRuleSave, condition)),
	SaveLoad::Variable<VarFileType::U32>("value", SLE_OBJECT_ADDRESS(SignalRuleSave, value)),
};

/** The rules of the signals. */
struct SGRLChunkHandler : ChunkHandler {
	SGRLChunkHandler() : ChunkHandler("SGRL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_signal_rule_desc);
		int index = 0;
		for (const auto &[place, rules] : _signal_rules) {
			for (const SignalRule &r : rules) {
				SignalRuleSave s{place.first, place.second, to_underlying(r.effect), r.negate, to_underlying(r.condition), r.value};
				SlSetArrayIndex(index++);
				SlObject(&s, _signal_rule_desc);
			}
		}
	}

	void Load() const override
	{
		SlTableHeader(_signal_rule_desc);
		_signal_rules.clear();
		while (SlIterateArray() != -1) {
			SignalRuleSave s;
			SlObject(&s, _signal_rule_desc);
			if (s.effect >= to_underlying(SignalRuleEffect::End) || s.condition >= to_underlying(SignalRuleCondition::End) || s.track > to_underlying(Track::Right)) continue;
			_signal_rules[{s.tile, s.track}].push_back({static_cast<SignalRuleEffect>(s.effect), s.negate, static_cast<SignalRuleCondition>(s.condition), s.value});
		}
	}
};

/** The contracts offered and accepted. */
struct CNTRChunkHandler : ChunkHandler {
	CNTRChunkHandler() : ChunkHandler("CNTR", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_contract_desc);
		int index = 0;
		for (const Contract &c : _contracts) {
			ContractSave s{c.id, to_underlying(c.kind), c.town.base(), c.industry.base(), c.cargo, c.goal, c.progress, c.reward.base(),
					static_cast<uint8_t>(c.company.base()), c.offer_end.base(), c.deadline.base(), c.warned, c.other_town.base(), c.bids};
			SlSetArrayIndex(index++);
			SlObject(&s, _contract_desc);
		}
	}

	void Load() const override
	{
		/* Older games have no tenders. */
		const std::vector<SaveLoad> slt = SlTableHeader(_contract_desc);
		_contracts.clear();
		while (SlIterateArray() != -1) {
			ContractSave s;
			SlObject(&s, slt);
			if (s.kind >= to_underlying(ContractKind::End)) continue;
			Contract c;
			c.id = s.id;
			c.kind = static_cast<ContractKind>(s.kind);
			c.town = TownID(s.town);
			c.industry = IndustryID(s.industry);
			c.cargo = static_cast<CargoType>(s.cargo);
			c.goal = s.goal;
			c.progress = s.progress;
			c.reward = s.reward;
			c.company = CompanyID(s.company);
			c.offer_end = TimerGameEconomy::Date{s.offer_end};
			c.deadline = TimerGameEconomy::Date{s.deadline};
			c.warned = s.warned;
			c.other_town = TownID(s.other_town);
			c.bids = s.bids;
			_contracts.push_back(c);
		}
	}
};

/** One challenge going on or medal won, for saving. */
struct ChallengeSave {
	uint8_t company = 0; ///< The company.
	uint8_t kind = 0; ///< The challenge.
	uint8_t medal = 0; ///< The medal, when it was won; 0 for the challenge going on.
	int32_t start = 0; ///< When it started.
	int64_t base = 0; ///< What there was at the start.
	int64_t counted = 0; ///< What was added up since then.
	int64_t progress = 0; ///< How far it is.
	uint16_t town = 0; ///< The town that has to grow.
};

static const SaveLoad _challenge_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(ChallengeSave, company)),
	SaveLoad::Variable<VarFileType::U8>("kind", SLE_OBJECT_ADDRESS(ChallengeSave, kind)),
	SaveLoad::Variable<VarFileType::U8>("medal", SLE_OBJECT_ADDRESS(ChallengeSave, medal)),
	SaveLoad::Variable<VarFileType::I32>("start", SLE_OBJECT_ADDRESS(ChallengeSave, start)),
	SaveLoad::Variable<VarFileType::I64>("base", SLE_OBJECT_ADDRESS(ChallengeSave, base)),
	SaveLoad::Variable<VarFileType::I64>("counted", SLE_OBJECT_ADDRESS(ChallengeSave, counted)),
	SaveLoad::Variable<VarFileType::I64>("progress", SLE_OBJECT_ADDRESS(ChallengeSave, progress)),
	SaveLoad::Variable<VarFileType::U16>("town", SLE_OBJECT_ADDRESS(ChallengeSave, town)),
};

/** The challenges of the companies, and their medals. */
struct CHALChunkHandler : ChunkHandler {
	CHALChunkHandler() : ChunkHandler("CHAL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_challenge_desc);
		int index = 0;
		auto save = [&index](ChallengeSave s) {
			SlSetArrayIndex(index++);
			SlObject(&s, _challenge_desc);
		};
		for (const auto &[c, ch] : _challenges) save({static_cast<uint8_t>(c.base()), to_underlying(ch.kind), 0, ch.start.base(), ch.base, ch.counted, ch.progress, ch.town.base()});
		for (const auto &[key, medal] : _challenge_medals) save({static_cast<uint8_t>(key.first.base()), to_underlying(key.second), to_underlying(medal)});
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlTableHeader(_challenge_desc);
		ClearChallenges();
		while (SlIterateArray() != -1) {
			ChallengeSave s;
			SlObject(&s, slt);
			if (s.kind >= to_underlying(ChallengeKind::End) || s.medal > to_underlying(Medal::Gold)) continue;
			const CompanyID c(s.company);
			const ChallengeKind kind = static_cast<ChallengeKind>(s.kind);
			if (s.medal != 0) {
				_challenge_medals[{c, kind}] = static_cast<Medal>(s.medal);
			} else {
				_challenges[c] = Challenge{kind, TimerGameEconomy::Date{s.start}, s.base, s.counted, s.progress, TownID(s.town)};
			}
		}
	}
};

/** A number for each tile, for saving. */
struct TileCountSave {
	TileIndex tile = INVALID_TILE; ///< The tile.
	uint16_t count = 0; ///< The number.
};

static const SaveLoad _tile_count_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(TileCountSave, tile)),
	SaveLoad::Variable<VarFileType::U16>("count", SLE_OBJECT_ADDRESS(TileCountSave, count)),
};

/** Save or load a number for each tile. */
static void SaveTileCounts(const std::map<TileIndex, uint16_t> &counts)
{
	SlTableHeader(_tile_count_desc);
	int index = 0;
	for (const auto &[tile, count] : counts) {
		TileCountSave s{tile, count};
		SlSetArrayIndex(index++);
		SlObject(&s, _tile_count_desc);
	}
}

/** Load a number for each tile. */
static void LoadTileCounts(std::map<TileIndex, uint16_t> &counts)
{
	SlTableHeader(_tile_count_desc);
	counts.clear();
	while (SlIterateArray() != -1) {
		TileCountSave s;
		SlObject(&s, _tile_count_desc);
		counts[s.tile] = s.count;
	}
}

/** The wear of the rail. */
struct TWEAChunkHandler : ChunkHandler {
	TWEAChunkHandler() : ChunkHandler("TWEA", ChunkType::Table) {}
	void Save() const override { SaveTileCounts(_track_wear); }
	void Load() const override { LoadTileCounts(_track_wear); }
};

/** Where vehicles stood still last month. */
struct JAMSChunkHandler : ChunkHandler {
	JAMSChunkHandler() : ChunkHandler("JAMS", ChunkType::Table) {}
	void Save() const override { SaveTileCounts(_jam_last_month); }
	void Load() const override { LoadTileCounts(_jam_last_month); }
};

/** Where vehicles stand still this month, so players that join see the same next month. */
struct JAMTChunkHandler : ChunkHandler {
	JAMTChunkHandler() : ChunkHandler("JAMT", ChunkType::Table) {}
	void Save() const override { SaveTileCounts(_jam_this_month); }
	void Load() const override { LoadTileCounts(_jam_this_month); }
};

/** A vehicle, for saving. */
struct VehicleRefSave {
	uint32_t vehicle = 0; ///< The vehicle.
};

static const SaveLoad _vehicle_ref_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("vehicle", SLE_OBJECT_ADDRESS(VehicleRefSave, vehicle)),
};

/** Vehicles lines no longer need, on their way to be sold. */
struct LSELChunkHandler : ChunkHandler {
	LSELChunkHandler() : ChunkHandler("LSEL", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_vehicle_ref_desc);
		int index = 0;
		for (VehicleID v : _line_vehicles_to_sell) {
			VehicleRefSave s{v.base()};
			SlSetArrayIndex(index++);
			SlObject(&s, _vehicle_ref_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_vehicle_ref_desc);
		_line_vehicles_to_sell.clear();
		while (SlIterateArray() != -1) {
			VehicleRefSave s;
			SlObject(&s, _vehicle_ref_desc);
			_line_vehicles_to_sell.push_back(VehicleID(s.vehicle));
		}
	}
};

/** The plan on one tile, for saving. */
struct PlanTileSave {
	TileIndex tile = INVALID_TILE; ///< The tile.
	uint8_t company = 0; ///< Whose plan.
	uint8_t tracks = 0; ///< Planned rail.
	uint8_t railtype = 0; ///< Its rail type.
	uint8_t road = 0; ///< Planned road pieces.
	uint8_t roadtype = 0; ///< Their road type.
};

static const SaveLoad _plan_tile_desc[] = {
	SaveLoad::Variable<VarFileType::U32>("tile", SLE_OBJECT_ADDRESS(PlanTileSave, tile)),
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(PlanTileSave, company)),
	SaveLoad::Variable<VarFileType::U8>("tracks", SLE_OBJECT_ADDRESS(PlanTileSave, tracks)),
	SaveLoad::Variable<VarFileType::U8>("railtype", SLE_OBJECT_ADDRESS(PlanTileSave, railtype)),
	SaveLoad::Variable<VarFileType::U8>("road", SLE_OBJECT_ADDRESS(PlanTileSave, road)),
	SaveLoad::Variable<VarFileType::U8>("roadtype", SLE_OBJECT_ADDRESS(PlanTileSave, roadtype)),
};

/** The plans of the companies. */
struct PLANChunkHandler : ChunkHandler {
	PLANChunkHandler() : ChunkHandler("PLAN", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_plan_tile_desc);
		int index = 0;
		for (const auto &[tile, p] : _build_plan) {
			PlanTileSave s{tile, p.company.base(), p.tracks.base(), static_cast<uint8_t>(p.railtype), p.road.base(), static_cast<uint8_t>(p.roadtype)};
			SlSetArrayIndex(index++);
			SlObject(&s, _plan_tile_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_plan_tile_desc);
		_build_plan.clear();
		while (SlIterateArray() != -1) {
			PlanTileSave s;
			SlObject(&s, _plan_tile_desc);
			PlanTile p;
			p.company = CompanyID(s.company);
			p.tracks = TrackBits{s.tracks};
			p.railtype = static_cast<RailType>(s.railtype);
			p.road = RoadBits{s.road};
			p.roadtype = static_cast<RoadType>(s.roadtype);
			_build_plan[s.tile] = p;
		}
	}
};

/** A planned construction, for saving. */
struct PlanObjectSave {
	uint8_t company = 0; ///< Whose plan.
	uint8_t kind = 0; ///< What it is.
	std::string args; ///< The arguments of its command, in hexadecimal.
};

static const SaveLoad _plan_object_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(PlanObjectSave, company)),
	SaveLoad::Variable<VarFileType::U8>("kind", SLE_OBJECT_ADDRESS(PlanObjectSave, kind)),
	SaveLoad::String("args", SLE_OBJECT_ADDRESS(PlanObjectSave, args)),
};

/** The planned constructions other than rail and roads. */
struct PLNOChunkHandler : ChunkHandler {
	PLNOChunkHandler() : ChunkHandler("PLNO", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_plan_object_desc);
		int index = 0;
		for (const PlanObject &o : _build_plan_objects) {
			PlanObjectSave s{o.company.base(), to_underlying(o.kind), {}};
			for (uint8_t b : o.args) s.args += fmt::format("{:02x}", b);
			SlSetArrayIndex(index++);
			SlObject(&s, _plan_object_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_plan_object_desc);
		_build_plan_objects.clear();
		while (SlIterateArray() != -1) {
			PlanObjectSave s;
			SlObject(&s, _plan_object_desc);
			if (s.kind >= to_underlying(PlanObjectKind::End)) continue;
			PlanObject o{CompanyID(s.company), static_cast<PlanObjectKind>(s.kind), {}};
			auto digit = [](char c) -> uint8_t { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
			for (size_t i = 0; i + 1 < s.args.size(); i += 2) o.args.push_back(static_cast<uint8_t>(digit(s.args[i]) << 4 | digit(s.args[i + 1])));
			_build_plan_objects.push_back(std::move(o));
		}
		PlanObjectsChanged();
	}
};

/** The automatic track renewal of a company, for saving. */
struct TrackRenewalSave {
	uint8_t company = 0; ///< The company.
	bool enabled = false; ///< Whether it is on.
	uint8_t percent = 0; ///< Wear to renew at.
	int64_t budget = 0; ///< Most money a month.
	int64_t spent_last_month = 0; ///< Spent last month.
	uint32_t renewed_last_month = 0; ///< Tiles renewed last month.
};

static const SaveLoad _track_renewal_desc[] = {
	SaveLoad::Variable<VarFileType::U8>("company", SLE_OBJECT_ADDRESS(TrackRenewalSave, company)),
	SaveLoad::Variable<VarFileType::Bool>("enabled", SLE_OBJECT_ADDRESS(TrackRenewalSave, enabled)),
	SaveLoad::Variable<VarFileType::U8>("percent", SLE_OBJECT_ADDRESS(TrackRenewalSave, percent)),
	SaveLoad::Variable<VarFileType::I64>("budget", SLE_OBJECT_ADDRESS(TrackRenewalSave, budget)),
	SaveLoad::Variable<VarFileType::I64>("spent_last_month", SLE_OBJECT_ADDRESS(TrackRenewalSave, spent_last_month)),
	SaveLoad::Variable<VarFileType::U32>("renewed_last_month", SLE_OBJECT_ADDRESS(TrackRenewalSave, renewed_last_month)),
};

/** The automatic track renewal of the companies. */
struct TRNWChunkHandler : ChunkHandler {
	TRNWChunkHandler() : ChunkHandler("TRNW", ChunkType::Table) {}

	void Save() const override
	{
		SlTableHeader(_track_renewal_desc);
		int index = 0;
		for (const auto &[company, r] : _track_renewal) {
			TrackRenewalSave s{company.base(), r.enabled, r.percent, r.budget.base(), r.spent_last_month.base(), r.renewed_last_month};
			SlSetArrayIndex(index++);
			SlObject(&s, _track_renewal_desc);
		}
	}

	void Load() const override
	{
		SlTableHeader(_track_renewal_desc);
		_track_renewal.clear();
		while (SlIterateArray() != -1) {
			TrackRenewalSave s;
			SlObject(&s, _track_renewal_desc);
			_track_renewal[CompanyID(s.company)] = {s.enabled, s.percent, s.budget, s.spent_last_month, s.renewed_last_month};
		}
	}
};

static const VENTChunkHandler VENT;
static const TRAFChunkHandler TRAF;
static const POPHChunkHandler POPH;
static const PAXTChunkHandler PAXT;
static const LNSTChunkHandler LNST;
static const VPMKChunkHandler VPMK;
static const CINCChunkHandler CINC;
static const SINCChunkHandler SINC;
static const CONNChunkHandler CONN;
static const MILEChunkHandler MILE;
static const CMILChunkHandler CMIL;
static const TMILChunkHandler TMIL;
static const GPLOChunkHandler GPLO;
static const GEVTChunkHandler GEVT;
static const CNTRChunkHandler CNTR;
static const CHALChunkHandler CHAL;
static const TWEAChunkHandler TWEA;
static const JAMSChunkHandler JAMS;
static const JAMTChunkHandler JAMT;
static const INFAChunkHandler INFA;
static const LSELChunkHandler LSEL;
static const PLANChunkHandler PLAN;
static const PLNOChunkHandler PLNO;
static const TRNWChunkHandler TRNW;
static const SGRLChunkHandler SGRL;
static const ChunkHandlerRef underground_chunk_handlers[] = {
	VENT,
	TRAF,
	POPH,
	PAXT,
	LNST,
	VPMK,
	CINC,
	SINC,
	CONN,
	MILE,
	CMIL,
	TMIL,
	GPLO,
	GEVT,
	CNTR,
	CHAL,
	TWEA,
	JAMS,
	JAMT,
	INFA,
	LSEL,
	PLAN,
	PLNO,
	TRNW,
	SGRL,
};

extern const ChunkHandlerTable _underground_chunk_handlers(underground_chunk_handlers);
