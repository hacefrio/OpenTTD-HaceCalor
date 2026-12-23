/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file game_stats.h Statistics of a game: profit and load of each line, income of each cargo and station, and the milestones of the game. */

#ifndef GAME_STATS_H
#define GAME_STATS_H

#include "economy_type.h"
#include "cargo_type.h"
#include "company_type.h"
#include "order_type.h"
#include "station_type.h"
#include "town_type.h"
#include "vehicle_type.h"
#include "misc/history_type.hpp"
#include "timer/timer_game_calendar.h"
#include <map>
#include <vector>
#include <string>

/** One month of a line. */
struct LineHistory {
	Money profit = 0; ///< Profit of all vehicles of the line.
	uint8_t load = 0; ///< How full the vehicles were on average, in percent.
};

/** Statistics of one line: vehicles sharing one order list. */
struct LineStats {
	HistoryData<LineHistory> history{}; ///< Each month, for the graph.
	ValidHistoryMask valid = 0; ///< Mask of valid history records.
	uint64_t load_sum = 0; ///< This month: sum of the daily load samples in percent.
	uint32_t load_samples = 0; ///< This month: number of daily load samples.
};

/** What the profit of a vehicle was at the end of the last month. */
struct VehicleProfitMark {
	Money profit = 0; ///< Its profit this year then.
	int32_t age = 0; ///< Its age then, to notice a new vehicle with the same number.
};

/** Income of one company from each cargo. */
struct CargoIncome {
	std::array<Money, NUM_CARGO> this_year{}; ///< This year.
	std::array<Money, NUM_CARGO> last_year{}; ///< Last year.
};

/** Income of the cargo delivered at one station. */
struct StationIncome {
	Money this_month = 0; ///< This month.
	Money last_month = 0; ///< Last month.
};

/** Kinds of milestones. */
enum class MilestoneKind : uint8_t {
	Start, ///< The list of milestones starts.
	FirstVehicle, ///< First vehicle of a kind; value is the #VehicleType.
	FirstLine, ///< First line: two or more vehicles sharing their orders.
	FirstUnderground, ///< First entrance to the underground.
	CompanyValue, ///< Company value over a mark; value is the mark.
	RecordProfit, ///< Best yearly result so far; value is the result.
	TownPopulation, ///< A town reached a population; value is the population.
	End, ///< End marker.
};

/** Something that happened in the game. */
struct Milestone {
	TimerGameCalendar::Date date{}; ///< When.
	MilestoneKind kind = MilestoneKind::Start; ///< What.
	CompanyID company = CompanyID::Invalid(); ///< The company, if any.
	TownID town = TownID::Invalid(); ///< The town, if any.
	int64_t value = 0; ///< A number that depends on the kind.
};

/** What a company has reached so far, to note each milestone once. */
struct CompanyMilestones {
	uint8_t firsts = 0; ///< Bits: one per #VehicleType, then the first line and the first underground entrance.
	uint8_t value_level = 0; ///< Company value marks reached.
	bool has_best = false; ///< Whether #best_result is known.
	Money best_result = 0; ///< Best yearly result so far.
};

static constexpr uint8_t MILESTONE_FIRST_LINE = 4; ///< Bit of #CompanyMilestones::firsts for the first line.
static constexpr uint8_t MILESTONE_FIRST_UNDERGROUND = 5; ///< Bit of #CompanyMilestones::firsts for the first underground entrance.
static constexpr int64_t MILESTONE_VALUE_MARKS[] = {100'000, 1'000'000, 10'000'000, 100'000'000, 1'000'000'000}; ///< Company value marks.
static constexpr uint32_t MILESTONE_TOWN_MARKS[] = {2'500, 5'000, 10'000, 25'000, 50'000, 100'000}; ///< Town population marks.

extern std::map<OrderListID, LineStats> _line_stats;
extern std::map<VehicleID, VehicleProfitMark> _vehicle_profit_marks;
extern std::map<CompanyID, CargoIncome> _cargo_income;
extern std::map<StationID, StationIncome> _station_income;

/** Cargo that one company carried on after another one brought it. */
struct Connection {
	uint64_t amount_this_year = 0; ///< Passengers and cargo this year.
	uint64_t amount_last_year = 0; ///< Last year.
	Money income_this_year = 0; ///< What the company that carried it on was paid for its legs this year.
	Money income_last_year = 0; ///< Last year.
};
extern std::map<std::pair<CompanyID, CompanyID>, Connection> _connections; ///< By the company that carries on, and the one that brought it.
void NoteConnection(CompanyID company, CompanyID from, uint amount, Money income);
extern std::vector<Milestone> _milestones;
extern std::map<CompanyID, CompanyMilestones> _company_milestones;
extern std::map<TownID, uint8_t> _town_milestones;

void ClearGameStats();
void NoteDeliveryIncome(CompanyID company, CargoType cargo, StationID station, Money income);
void NoteUndergroundEntrance(CompanyID company);
void GameStatsMonthlyLoop();
const LineStats *GetLineStats(OrderListID ol);
uint8_t GetLineLoadLastMonth(OrderListID ol);
Money GetStationIncomeLastMonth(StationID st);
uint GetStationWaitingCargo(StationID st);

/** Underground and elevated constructions of one height level. */
struct LevelStats {
	int level = 0; ///< The height level.
	uint rail = 0; ///< Pieces of rail.
	uint road = 0; ///< Tiles of road or tram.
	uint station = 0; ///< Station tiles.
	uint ramps = 0; ///< Ramps to another level, by their upper end.
	uint depots = 0; ///< Depots.
	uint vehicles = 0; ///< Vehicles there now.
	Money upkeep = 0; ///< Extra upkeep a month of the underground there.
};
std::vector<LevelStats> CollectLevelStats(CompanyID company);

std::string ExportStatistics();
std::string GetMilestoneText(const Milestone &m);

void ShowStatisticsWindow();
void ShowLineProfitGraph(OrderListID ol = OrderListID::Invalid());

#endif /* GAME_STATS_H */
