/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file lines.h Lines: vehicles sharing their orders, kept at an even distance and added automatically. */

#ifndef LINES_H
#define LINES_H

#include "vehicle_type.h"
#include "order_type.h"
#include "company_type.h"
#include "timer/timer_game_tick.h"
#include "economy_type.h"
#include "station_type.h"
#include <string>
#include <vector>

struct Order;
struct OrderList;

static constexpr uint LINE_AUTO_ADD_MAX = 16; ///< A line with this many vehicles gets no more automatically.
static constexpr uint LINE_AUTO_ADD_WAITING = 2; ///< A vehicle is added when this many vehicle loads wait at a station.
static constexpr uint LINE_TARGET_MAX = 32; ///< A line gets at most this many vehicles for its target interval.
static constexpr uint16_t LINE_TARGET_MAX_DAYS = 365; ///< Longest target interval of a line.

int GetLineFirstStationOrder(const OrderList *ol);
TimerGameTick::Ticks GetLineInterval(const OrderList *ol);
int64_t GetLineRoundTrip(const OrderList *ol);
uint GetLineTargetVehicles(const OrderList *ol);
bool LineHoldsVehicle(const Vehicle *v);
uint64_t GetNextDeparture(const Order &order);
const Order *GetDepartureOrder(const Vehicle *v);
uint GetDepartureVehicles(const OrderList *ol, const Order &order);
void LineVehicleDeparted(Vehicle *v);
void LineCargoMoved(const Vehicle *front, uint amount);
bool LineNeedsVehicle(const OrderList *ol);
void LinesMonthlyLoop();
void ShowLinesWindow(CompanyID company);

/** One line of a company: vehicles with shared orders, or a vehicle alone with its orders. */
struct LineRow {
	VehicleID first; ///< First vehicle of the line.
	uint vehicles; ///< Number of vehicles.
	Money profit_last_year; ///< Profit of all vehicles last year.
	Money profit_this_year; ///< Profit of all vehicles this year.
	uint32_t delivered; ///< Cargo moved last month.
	bool spread; ///< Vehicles kept at an even distance.
	bool auto_add; ///< Vehicles added automatically.
	uint16_t auto_added; ///< Vehicles added automatically so far.
	StationID from; ///< First station of the line.
	StationID to; ///< Last station of the line that is not the first one.
	uint stations; ///< Number of station orders.
	uint losing; ///< Vehicles of the line that lost money last year.
	uint16_t target_interval; ///< Days between two vehicles the line should have; 0 for none.
};

std::vector<LineRow> CollectLines(CompanyID company);
std::string GetLineRouteText(const LineRow &row);
const Vehicle *GetLineVehicle(const LineRow &row);

/** What waits at one stop for one line. */
struct LineStopWaiting {
	StationID station = StationID::Invalid(); ///< The stop.
	uint waiting = 0; ///< People or cargo waiting for this line.
	uint lines = 0; ///< Lines of the company that stop here and carry the same.
};

/** What waits for a line. */
struct LineWaiting {
	LineRow row{}; ///< The line.
	uint waiting = 0; ///< People or cargo waiting at all its stops.
	uint capacity = 0; ///< How much one vehicle takes.
	bool merged = false; ///< More vehicles with their own orders go the same way: they count as one line.
	std::vector<LineStopWaiting> stops; ///< Its stops, in order.
};

std::vector<LineWaiting> CollectLineWaiting(CompanyID company, bool passengers_only);
void ShowLineWaitingWindow(CompanyID company);

/** What a company did last year, for the annual report. */
struct AnnualReport {
	Money result = 0; ///< Income minus all costs last year.
	uint vehicles = 0; ///< Vehicles of the company.
	Money vehicle_profit = 0; ///< Profit of the vehicles last year.
	uint losing = 0; ///< Vehicles old enough to judge that lost money last year.
	uint64_t passengers = 0; ///< Passengers delivered last year.
	uint64_t other_cargo = 0; ///< Other cargo delivered last year.
	Money tolls = 0; ///< Money other companies and private cars paid at the toll booths last year.
	Money station_fees = 0; ///< Money other companies paid for stopping at the stations last year.
	Money track_fees = 0; ///< Money other companies paid for using the tracks last year.
	std::vector<LineRow> lines; ///< The lines, the best first.
};

AnnualReport MakeAnnualReport(CompanyID company);
void ShowAnnualReport(CompanyID company);

#endif /* LINES_H */
