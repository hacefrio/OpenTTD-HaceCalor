/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file game_stats.cpp Statistics of a game: profit and load of each line, income of each cargo and station, and the milestones of the game. */

#include "stdafx.h"
#include "concessions.h"
#include "game_stats.h"
#include "vehicle_base.h"
#include "order_base.h"
#include "company_base.h"
#include "station_base.h"
#include "town.h"
#include "lines.h"
#include "cargotype.h"
#include "currency_func.h"
#include "fileio_func.h"
#include "fileio_type.h"
#include "map_func.h"
#include "rail_map.h"
#include "road_map.h"
#include "tunnel_map.h"
#include "tunnelbridge_map.h"
#include "station_map.h"
#include "underground_economy.h"
#include "strings_func.h"
#include "window_func.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "timer/timer_game_calendar.h"
#include "misc/history_func.hpp"
#include "genworld.h"

#include "table/strings.h"

#include "safeguards.h"

std::map<OrderListID, LineStats> _line_stats; ///< Statistics of each line.
std::map<VehicleID, VehicleProfitMark> _vehicle_profit_marks; ///< Profit of each vehicle at the end of the last month.
std::map<CompanyID, CargoIncome> _cargo_income; ///< Income of each company from each cargo.
std::map<StationID, StationIncome> _station_income; ///< Income of the cargo delivered at each station.
std::map<std::pair<CompanyID, CompanyID>, Connection> _connections; ///< Cargo that companies pass on to each other.
std::vector<Milestone> _milestones; ///< Milestones of the game, oldest first.
std::map<CompanyID, CompanyMilestones> _company_milestones; ///< Milestones each company has reached.
std::map<TownID, uint8_t> _town_milestones; ///< Population marks each town has reached.

/** Forget all statistics, for a new game. */
void ClearGameStats()
{
	_line_stats.clear();
	_vehicle_profit_marks.clear();
	_cargo_income.clear();
	_station_income.clear();
	_connections.clear();
	_infra_accounts.clear();
	_milestones.clear();
	_company_milestones.clear();
	_town_milestones.clear();
}

/**
 * Lines: a quarter or year of a line is the profit of all its months, and their average load.
 * @param history The months.
 * @return The quarter or year.
 */
template <>
LineHistory SumHistory(std::span<const LineHistory> history)
{
	Money profit = 0;
	uint load = 0;
	for (const LineHistory &h : history) {
		profit += h.profit;
		load += h.load;
	}
	return {profit, static_cast<uint8_t>(load / std::max<size_t>(1, std::size(history)))};
}

/**
 * Cargo was delivered: count its income for the company and for the station.
 * @param company Company that delivered it.
 * @param cargo The cargo.
 * @param station Where it was delivered.
 * @param income What it paid.
 */
void NoteDeliveryIncome(CompanyID company, CargoType cargo, StationID station, Money income)
{
	if (Company::IsValidID(company) && IsValidCargoType(cargo)) _cargo_income[company].this_year[cargo] += income;
	if (station != StationID::Invalid()) _station_income[station].this_month += income;
}

/**
 * A company was paid for a leg: count it if another company brought the cargo.
 * @param company The company that was paid.
 * @param from The company of the leg before.
 * @param amount How much cargo.
 * @param income What it was paid.
 */
void NoteConnection(CompanyID company, CompanyID from, uint amount, Money income)
{
	if (company == from || !Company::IsValidID(company) || !Company::IsValidID(from)) return;
	Connection &c = _connections[{company, from}];
	c.amount_this_year += amount;
	c.income_this_year += income;
}

/** Add a milestone of now. */
static void AddMilestone(MilestoneKind kind, CompanyID company, TownID town, int64_t value)
{
	_milestones.push_back({TimerGameCalendar::date, kind, company, town, value});
	InvalidateWindowClassesData(WindowClass::Milestones);
}

/**
 * A company built an entrance to the underground.
 * @param company The company.
 */
void NoteUndergroundEntrance(CompanyID company)
{
	if (!Company::IsValidID(company) || _milestones.empty()) return;
	CompanyMilestones &cm = _company_milestones[company];
	if (HasBit(cm.firsts, MILESTONE_FIRST_UNDERGROUND)) return;
	SetBit(cm.firsts, MILESTONE_FIRST_UNDERGROUND);
	AddMilestone(MilestoneKind::FirstUnderground, company, TownID::Invalid(), 0);
}

/** Once a day: how full is each vehicle of a line. */
static const IntervalTimer<TimerGameEconomy> _line_load_daily({TimerGameEconomy::Trigger::Day, TimerGameEconomy::Priority::None}, [](auto) {
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->orders == nullptr || v->vehstatus.Test(VehState::Crashed) || v->IsStoppedInDepot()) continue;
		uint capacity = 0;
		uint load = 0;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
			capacity += u->cargo_cap;
			load += u->cargo.StoredCount();
		}
		if (capacity == 0) continue;
		LineStats &ls = _line_stats[v->orders->index];
		ls.load_sum += std::min<uint>(100, load * 100 / capacity);
		ls.load_samples++;
	}
});

/** Check the milestones of the companies and towns, once a month. */
static void CheckMilestones()
{
	/* While the map is made the towns still grow: nothing to note yet. */
	if (_generating_world) return;

	/* The first time, what has been reached already is no news. */
	const bool quiet = _milestones.empty();
	if (quiet) AddMilestone(MilestoneKind::Start, CompanyID::Invalid(), TownID::Invalid(), 0);

	std::map<CompanyID, uint8_t> firsts;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || !Company::IsValidID(v->owner) || v->type > VehicleType::Aircraft) continue;
		SetBit(firsts[v->owner], to_underlying(v->type));
	}
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *v = ol->GetFirstSharedVehicle();
		if (v != nullptr && ol->GetNumVehicles() >= 2 && Company::IsValidID(v->owner)) SetBit(firsts[v->owner], MILESTONE_FIRST_LINE);
	}

	for (const Company *c : Company::Iterate()) {
		CompanyMilestones &cm = _company_milestones[c->index];
		const uint8_t now = firsts[c->index];
		for (uint8_t bit = 0; bit <= MILESTONE_FIRST_LINE; bit++) {
			if (!HasBit(now, bit) || HasBit(cm.firsts, bit)) continue;
			SetBit(cm.firsts, bit);
			if (quiet) continue;
			if (bit == MILESTONE_FIRST_LINE) {
				AddMilestone(MilestoneKind::FirstLine, c->index, TownID::Invalid(), 0);
			} else {
				AddMilestone(MilestoneKind::FirstVehicle, c->index, TownID::Invalid(), bit);
			}
		}

		const Money value = CalculateCompanyValue(c);
		while (cm.value_level < std::size(MILESTONE_VALUE_MARKS) && value >= MILESTONE_VALUE_MARKS[cm.value_level]) {
			if (!quiet) AddMilestone(MilestoneKind::CompanyValue, c->index, TownID::Invalid(), MILESTONE_VALUE_MARKS[cm.value_level]);
			cm.value_level++;
		}

		/* A new year: the result of the year that ended, before the yearly loop moves it. */
		if (TimerGameEconomy::month == 0) {
			Money result = 0;
			for (ExpensesType et : EnumRange(ExpensesType::End)) result -= c->yearly_expenses[0][et];
			if (cm.has_best && result > cm.best_result && result > 0) AddMilestone(MilestoneKind::RecordProfit, c->index, TownID::Invalid(), result.base());
			if (!cm.has_best || result > cm.best_result) cm.best_result = result;
			cm.has_best = true;
		}
	}
	for (auto it = _company_milestones.begin(); it != _company_milestones.end();) {
		it = Company::IsValidID(it->first) ? std::next(it) : _company_milestones.erase(it);
	}

	for (const Town *t : Town::Iterate()) {
		/* A town seen for the first time: what it has already reached is no news. */
		auto [it, first_time] = _town_milestones.try_emplace(t->index, 0);
		uint8_t &level = it->second;
		while (level < std::size(MILESTONE_TOWN_MARKS) && t->cache.population >= MILESTONE_TOWN_MARKS[level]) {
			if (!quiet && !first_time) AddMilestone(MilestoneKind::TownPopulation, CompanyID::Invalid(), t->index, MILESTONE_TOWN_MARKS[level]);
			level++;
		}
	}
	for (auto it = _town_milestones.begin(); it != _town_milestones.end();) {
		it = Town::IsValidID(it->first) ? std::next(it) : _town_milestones.erase(it);
	}
}

/** Once a month: the profit and load of each line, the income of each station, and the milestones. */
void GameStatsMonthlyLoop()
{
	/* Profit of each vehicle this month: what it has more than at the end of last month. */
	const bool new_year = TimerGameEconomy::month == 0;
	std::map<OrderListID, Money> line_profit;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle()) continue;
		VehicleProfitMark &mark = _vehicle_profit_marks[v->index];
		const int32_t age = v->economy_age.base();
		if (age < mark.age) mark = {};
		if (v->orders != nullptr) line_profit[v->orders->index] += v->profit_this_year - mark.profit;
		/* On the first day of a year the yearly loop sets the profit of this year to 0 right after this. */
		mark.profit = new_year ? Money{0} : v->profit_this_year;
		mark.age = age;
	}
	for (auto it = _vehicle_profit_marks.begin(); it != _vehicle_profit_marks.end();) {
		const Vehicle *v = Vehicle::GetIfValid(it->first);
		it = (v != nullptr && v->IsPrimaryVehicle()) ? std::next(it) : _vehicle_profit_marks.erase(it);
	}

	for (const OrderList *ol : OrderList::Iterate()) {
		if (ol->GetFirstSharedVehicle() != nullptr) _line_stats[ol->index];
	}
	for (auto it = _line_stats.begin(); it != _line_stats.end();) {
		const OrderList *ol = OrderList::GetIfValid(it->first);
		if (ol == nullptr || ol->GetFirstSharedVehicle() == nullptr) {
			it = _line_stats.erase(it);
			continue;
		}
		LineStats &ls = it->second;
		auto lp = line_profit.find(it->first);
		/* The profit of vehicles is kept in 256ths. */
		ls.history.front() = LineHistory{lp != line_profit.end() ? (lp->second >> 8) : Money{0}, static_cast<uint8_t>(ls.load_samples == 0 ? 0 : ls.load_sum / ls.load_samples)};
		ls.load_sum = 0;
		ls.load_samples = 0;
		UpdateValidHistory(ls.valid, HISTORY_YEAR, TimerGameEconomy::month);
		RotateHistory(ls.history, ls.valid, HISTORY_YEAR, TimerGameEconomy::month);
		++it;
	}

	for (auto it = _station_income.begin(); it != _station_income.end();) {
		if (!Station::IsValidID(it->first) || (it->second.this_month == 0 && it->second.last_month == 0)) {
			it = _station_income.erase(it);
			continue;
		}
		it->second.last_month = it->second.this_month;
		it->second.this_month = 0;
		++it;
	}

	if (new_year) {
		for (auto &[company, ci] : _cargo_income) {
			ci.last_year = ci.this_year;
			ci.this_year = {};
		}
		for (auto &[companies, c] : _connections) c = {0, c.amount_this_year, 0, c.income_this_year};
	}
	for (auto it = _cargo_income.begin(); it != _cargo_income.end();) {
		it = Company::IsValidID(it->first) ? std::next(it) : _cargo_income.erase(it);
	}

	std::erase_if(_connections, [](const auto &p) { return !Company::IsValidID(p.first.first) || !Company::IsValidID(p.first.second); });

	CheckMilestones();
	InvalidateWindowClassesData(WindowClass::LineProfitGraph);
	InvalidateWindowClassesData(WindowClass::Statistics);
}

/**
 * The statistics of a line.
 * @param ol The order list of the line.
 * @return The statistics, or nullptr when there are none yet.
 */
const LineStats *GetLineStats(OrderListID ol)
{
	auto it = _line_stats.find(ol);
	return it == _line_stats.end() ? nullptr : &it->second;
}

/**
 * How full the vehicles of a line were last month.
 * @param ol The order list of the line.
 * @return Percent.
 */
uint8_t GetLineLoadLastMonth(OrderListID ol)
{
	const LineStats *ls = GetLineStats(ol);
	if (ls == nullptr || !HasBit(ls->valid, HISTORY_MONTH.first)) return 0;
	return ls->history[HISTORY_MONTH.first].load;
}

/**
 * Income of the cargo delivered at a station last month.
 * @param st The station.
 * @return The income.
 */
Money GetStationIncomeLastMonth(StationID st)
{
	auto it = _station_income.find(st);
	return it == _station_income.end() ? Money{0} : it->second.last_month;
}

/**
 * Cargo waiting at a station, all kinds together.
 * @param st The station.
 * @return Units of cargo.
 */
uint GetStationWaitingCargo(StationID st)
{
	const Station *s = Station::GetIfValid(st);
	if (s == nullptr) return 0;
	uint waiting = 0;
	for (const GoodsEntry &ge : s->goods) {
		if (ge.HasData()) waiting += ge.GetData().cargo.AvailableCount();
	}
	return waiting;
}

/**
 * The constructions of a company on each level other than the surface.
 * @param company The company.
 * @return One entry per level with constructions, the highest first.
 */
std::vector<LevelStats> CollectLevelStats(CompanyID company)
{
	std::map<int, LevelStats, std::greater<int>> levels;
	for (TileIndex t : Map::IterateUnderground()) {
		if (GetUndergroundOwner(t) != company) continue;
		const int level = GetLayerLevel(GetTileLayer(t));
		LevelStats &ls = levels[level];
		ls.level = level;
		ls.upkeep += GetUndergroundMaintenanceCost(t);
		switch (GetTileType(t)) {
			case TileType::Railway:
				if (IsRailDepot(t)) {
					ls.depots++;
				} else {
					ls.rail += GetTrackBits(t).Count();
				}
				break;
			case TileType::Road:
				if (IsRoadDepot(t)) {
					ls.depots++;
				} else {
					ls.road++;
					if (IsLevelCrossing(t)) ls.rail++;
				}
				break;
			case TileType::Station:
				ls.station++;
				break;
			case TileType::TunnelBridge:
				if (IsTunnel(t) && IsLayerTunnel(t) && !IsLayerTunnelLowerEnd(t)) ls.ramps++;
				break;
			default: break;
		}
	}
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->owner != company || v->tile == INVALID_TILE || !IsUndergroundTile(v->tile)) continue;
		const int level = GetLayerLevel(GetTileLayer(v->tile));
		LevelStats &ls = levels[level];
		ls.level = level;
		ls.vehicles++;
	}
	std::vector<LevelStats> result;
	for (const auto &[level, ls] : levels) result.push_back(ls);
	return result;
}

/** Make text safe for a field of a CSV file separated by semicolons. */
static std::string CsvText(std::string text)
{
	std::string result;
	for (char c : text) {
		if (c == ';' || c == '\n' || c == '\r' || c == '"') {
			result += ',';
		} else {
			result += c;
		}
	}
	return result;
}

/** Money in the currency of the game, for a CSV file. */
static int64_t CsvMoney(Money m)
{
	return m.base() * GetCurrency().rate;
}

/** Year and month, some months ago, as text for a CSV file. */
static std::string CsvMonth(uint months_ago)
{
	int total = TimerGameEconomy::year.base() * 12 + TimerGameEconomy::month - static_cast<int>(months_ago);
	return fmt::format("{}-{:02}", total / 12, total % 12 + 1);
}

/**
 * Write the statistics of the game to CSV files for a spreadsheet.
 * @return The folder with the files, or an empty string when they could not be written.
 */
std::string ExportStatistics()
{
	const std::string dir = _personal_dir + "estadisticas" PATHSEP;
	FioCreateDirectory(dir);
	bool ok = true;
	auto write = [&](const std::string &name, const std::string &text) {
		auto f = FileHandle::Open(dir + name, "wb");
		if (!f.has_value()) {
			ok = false;
			return;
		}
		/* A byte order mark: spreadsheets then show accents right. */
		fmt::print(*f, "\xEF\xBB\xBF{}", text);
	};

	/* Population: each town and the whole map, each of the last 24 months. */
	std::string text = "Pueblo";
	for (uint i = HISTORY_PERIODS; i >= 1; i--) text += ";" + CsvMonth(i);
	text += "\n";
	auto population_row = [&](const std::string &name, const HistoryData<Town::PopulationHistory> &history, ValidHistoryMask valid) {
		text += CsvText(name);
		for (uint i = HISTORY_PERIODS; i >= 1; i--) {
			Town::PopulationHistory h{};
			text += ";";
			if (GetHistory(history, valid, HISTORY_MONTH, i - 1, h)) text += fmt::format("{}", h.population);
		}
		text += "\n";
	};
	population_row("Todo el mapa", _world_population_history, _world_population_valid);
	for (const Town *t : Town::Iterate()) population_row(GetString(STR_TOWN_NAME, t->index), t->population_history, t->population_valid);
	write("poblacion.csv", text);

	/* Companies: the last quarters. */
	text = "Empresa;Trimestre;Ingresos;Gastos;Carga entregada;Valor de la empresa;Puntaje\n";
	for (const Company *c : Company::Iterate()) {
		for (int q = 0; q < c->num_valid_stat_ent && q < MAX_HISTORY_QUARTERS; q++) {
			const CompanyEconomyEntry &e = c->old_economy[q];
			text += fmt::format("{};hace {} trimestre(s);{};{};{};{};{}\n", CsvText(GetString(STR_COMPANY_NAME, c->index)), q + 1,
				CsvMoney(e.income), CsvMoney(e.expenses), e.delivered_cargo.GetSum<uint>(), CsvMoney(e.company_value), e.performance_history);
		}
	}
	write("empresas.csv", text);

	/* Lines: totals, and the profit of each month. */
	text = "Empresa;Linea;Ruta;Vehiculos;Ganancia este año;Ganancia año pasado;Ocupacion mes pasado (%)";
	for (uint i = HISTORY_PERIODS; i >= 1; i--) text += ";Ganancia " + CsvMonth(i);
	text += "\n";
	for (const Company *c : Company::Iterate()) {
		for (const LineRow &row : CollectLines(c->index)) {
			const Vehicle *v = Vehicle::Get(row.first);
			text += fmt::format("{};{};{};{};{};{};{}", CsvText(GetString(STR_COMPANY_NAME, c->index)), CsvText(GetString(STR_VEHICLE_NAME, v->index)),
				CsvText(GetLineRouteText(row)), row.vehicles, CsvMoney(row.profit_this_year), CsvMoney(row.profit_last_year), GetLineLoadLastMonth(v->orders->index));
			const LineStats *ls = GetLineStats(v->orders->index);
			for (uint i = HISTORY_PERIODS; i >= 1; i--) {
				LineHistory h{};
				text += ";";
				if (ls != nullptr && GetHistory(ls->history, ls->valid, HISTORY_MONTH, i - 1, h)) text += fmt::format("{}", CsvMoney(h.profit));
			}
			text += "\n";
		}
	}
	write("lineas.csv", text);

	/* Stations. */
	text = "Estacion;Empresa;Ingresos mes pasado;Carga esperando\n";
	for (const Station *st : Station::Iterate()) {
		text += fmt::format("{};{};{};{}\n", CsvText(GetString(STR_STATION_NAME, st->index)),
			Company::IsValidID(st->owner) ? CsvText(GetString(STR_COMPANY_NAME, st->owner)) : std::string{},
			CsvMoney(GetStationIncomeLastMonth(st->index)), GetStationWaitingCargo(st->index));
	}
	write("estaciones.csv", text);

	/* Income of each cargo. */
	text = "Empresa;Carga;Ingresos este año;Ingresos año pasado\n";
	for (const auto &[company, ci] : _cargo_income) {
		for (const CargoSpec *cs : _sorted_standard_cargo_specs) {
			const CargoType c = cs->Index();
			if (ci.this_year[c] == 0 && ci.last_year[c] == 0) continue;
			text += fmt::format("{};{};{};{}\n", CsvText(GetString(STR_COMPANY_NAME, company)), CsvText(GetString(cs->name)), CsvMoney(ci.this_year[c]), CsvMoney(ci.last_year[c]));
		}
	}
	write("ingresos_por_carga.csv", text);

	/* Milestones. */
	text = "Fecha;Hito\n";
	for (const Milestone &m : _milestones) text += fmt::format("{};{}\n", CsvText(GetString(STR_JUST_DATE_LONG, m.date)), CsvText(GetMilestoneText(m)));
	write("hitos.csv", text);

	return ok ? dir : std::string{};
}

/**
 * The text of a milestone, without its date.
 * @param m The milestone.
 * @return The text.
 */
std::string GetMilestoneText(const Milestone &m)
{
	const std::string company = Company::IsValidID(m.company) ? GetString(STR_COMPANY_NAME, m.company) : GetString(STR_STATS_MILESTONE_GONE_COMPANY);
	switch (m.kind) {
		case MilestoneKind::Start: return GetString(STR_STATS_MILESTONE_START);
		case MilestoneKind::FirstVehicle: return GetString(STR_STATS_MILESTONE_FIRST_TRAIN + std::min<int64_t>(m.value, 3), company);
		case MilestoneKind::FirstLine: return GetString(STR_STATS_MILESTONE_FIRST_LINE, company);
		case MilestoneKind::FirstUnderground: return GetString(STR_STATS_MILESTONE_FIRST_UNDERGROUND, company);
		case MilestoneKind::CompanyValue: return GetString(STR_STATS_MILESTONE_COMPANY_VALUE, company, m.value);
		case MilestoneKind::RecordProfit: return GetString(STR_STATS_MILESTONE_RECORD_PROFIT, company, m.value);
		case MilestoneKind::TownPopulation:
			if (!Town::IsValidID(m.town)) return GetString(STR_STATS_MILESTONE_GONE_TOWN, m.value);
			return GetString(STR_STATS_MILESTONE_TOWN, m.town, m.value);
		default: return {};
	}
}
