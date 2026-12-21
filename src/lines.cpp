/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file lines.cpp Lines: vehicles sharing their orders, kept at an even distance and added automatically. */

#include "stdafx.h"
#include "lines.h"
#include "order_base.h"
#include "network/network_type.h"
#include "order_cmd.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "vehicle_cmd.h"
#include "station_base.h"
#include "company_base.h"
#include "company_func.h"
#include "command_func.h"
#include "core/backup_type.hpp"
#include "window_func.h"

#include "safeguards.h"

/**
 * The first order of a line that sends its vehicles to a station.
 * @param ol The orders of the line.
 * @return Index of the order, or -1 when the line has no station.
 */
int GetLineFirstStationOrder(const OrderList *ol)
{
	if (ol == nullptr) return -1;
	for (VehicleOrderID i = 0; i < ol->GetNumOrders(); i++) {
		if (ol->GetOrderAt(i)->IsType(OT_GOTO_STATION)) return i;
	}
	return -1;
}

/**
 * The time between two vehicles of a line that are spread evenly: a round trip divided by the number of vehicles.
 * The round trip is the time travelled between all orders and waited at every station but the first one,
 * because a vehicle waiting there to keep its distance would make the round trip look longer and longer.
 * @param ol The orders of the line.
 * @return Ticks between two vehicles, or 0 when not known yet (a vehicle did not drive the whole line yet).
 */
TimerGameTick::Ticks GetLineInterval(const OrderList *ol)
{
	if (ol == nullptr || ol->GetNumVehicles() < 2) return 0;
	const int first = GetLineFirstStationOrder(ol);
	if (first < 0) return 0;
	int64_t round_trip = 0;
	for (VehicleOrderID i = 0; i < ol->GetNumOrders(); i++) {
		const Order *o = ol->GetOrderAt(i);
		if (o->IsType(OT_IMPLICIT)) continue;
		if (o->GetTravelTime() == 0) return 0;
		round_trip += o->GetTravelTime();
		if (i != first) round_trip += o->GetWaitTime();
	}
	return static_cast<TimerGameTick::Ticks>(round_trip / ol->GetNumVehicles());
}

/**
 * Whether the vehicle of a spread line has to wait longer at the first station, to keep its distance to the vehicle before it.
 * @param v The vehicle that finished loading.
 * @return True to keep waiting (and loading).
 */
bool LineHoldsVehicle(const Vehicle *v)
{
	const OrderList *ol = v->orders;
	if (ol == nullptr || !ol->spread || ol->GetNumVehicles() < 2) return false;
	const int first = GetLineFirstStationOrder(ol);
	if (first < 0 || v->cur_real_order_index != first) return false;
	if (v->current_order.GetDestination() != ol->GetOrderAt(first)->GetDestination()) return false;
	const TimerGameTick::Ticks interval = GetLineInterval(ol);
	if (interval <= 0 || ol->last_departure == 0) return false;
	return TimerGameTick::counter < ol->last_departure + static_cast<uint64_t>(interval);
}

/**
 * A vehicle left a station: remember when a vehicle last left the first station of its line.
 * @param v The vehicle.
 */
void LineVehicleDeparted(Vehicle *v)
{
	OrderList *ol = v->orders;
	if (ol == nullptr) return;
	const int first = GetLineFirstStationOrder(ol);
	if (first < 0 || v->cur_real_order_index != first) return;
	if (v->last_station_visited != ol->GetOrderAt(first)->GetDestination().ToStationID()) return;
	ol->last_departure = TimerGameTick::counter;
}

/**
 * Cargo was delivered or transferred by a vehicle: count it for its line.
 * @param front The vehicle.
 * @param amount Amount of cargo.
 */
void LineCargoMoved(const Vehicle *front, uint amount)
{
	if (front == nullptr || front->orders == nullptr) return;
	OrderList *ol = front->orders;
	ol->delivered_this_month = static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, static_cast<uint64_t>(ol->delivered_this_month) + amount));
}

/**
 * Whether a line earns money and much cargo waits for it at one of its stations.
 * @param ol The orders of the line.
 * @return True when one more vehicle would help.
 */
bool LineNeedsVehicle(const OrderList *ol)
{
	const Vehicle *first = ol->GetFirstSharedVehicle();
	if (first == nullptr || ol->GetNumVehicles() >= LINE_AUTO_ADD_MAX) return false;

	/* The line has to earn money: last year when its vehicles are old enough, else this year. */
	Money last_year = 0, this_year = 0;
	bool old = false;
	for (const Vehicle *u = first; u != nullptr; u = u->NextShared()) {
		last_year += u->profit_last_year;
		this_year += u->profit_this_year;
		if (u->economy_age >= VEHICLE_PROFIT_MIN_AGE) old = true;
	}
	if ((old ? last_year : this_year) <= 0) return false;

	/* Cargo the vehicles carry, and how much one vehicle takes. */
	std::array<uint, NUM_CARGO> capacity{};
	for (const Vehicle *u = first; u != nullptr; u = u->Next()) {
		if (u->cargo_cap > 0 && IsValidCargoType(u->cargo_type)) capacity[u->cargo_type] += u->cargo_cap;
	}

	for (VehicleOrderID i = 0; i < ol->GetNumOrders(); i++) {
		const Order *o = ol->GetOrderAt(i);
		if (!o->IsType(OT_GOTO_STATION)) continue;
		const Station *st = Station::GetIfValid(o->GetDestination().ToStationID());
		if (st == nullptr) continue;
		for (uint ci = 0; ci < NUM_CARGO; ci++) {
			const CargoType c = static_cast<CargoType>(ci);
			if (capacity[c] == 0 || !st->goods[c].HasData()) continue;
			if (st->goods[c].GetData().cargo.AvailableCount() > LINE_AUTO_ADD_WAITING * capacity[c]) return true;
		}
	}
	return false;
}

/** Once a month: count the cargo of a new month, and add vehicles to lines that need them. */
void LinesMonthlyLoop()
{
	std::vector<OrderList *> needy;
	for (OrderList *ol : OrderList::Iterate()) {
		ol->delivered_last_month = ol->delivered_this_month;
		ol->delivered_this_month = 0;
		if (ol->auto_add && ol->GetFirstSharedVehicle() != nullptr && LineNeedsVehicle(ol)) needy.push_back(ol);
	}

	for (OrderList *ol : needy) {
		Vehicle *v = ol->GetFirstSharedVehicle();
		if (v == nullptr || !Company::IsValidID(v->owner)) continue;
		/* Only when the company can easily pay for it: twice what the vehicle is worth. */
		Money value = 0;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) value += u->value;
		if (Company::Get(v->owner)->money < 2 * value) continue;
		const ClosestDepot depot = v->FindClosestDepot();
		if (!depot.found) continue;

		Backup<CompanyID> cur_company(_current_company, v->owner);
		auto [cost, new_id] = Command<Commands::CloneVehicle>::Do(DoCommandFlag::Execute, depot.location, v->index, true);
		if (cost.Succeeded() && new_id != VehicleID::Invalid()) {
			SubtractMoneyFromCompany(v->owner, cost);
			Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, new_id, false);
			ol->auto_added++;
		}
		cur_company.Restore();
	}
	InvalidateWindowClassesData(WindowClass::Lines);
}

/**
 * Change the options of a line.
 * @param flags Operation to perform.
 * @param veh A vehicle of the line.
 * @param spread Keep the vehicles at an even distance.
 * @param auto_add Add vehicles automatically.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetLineOptions(DoCommandFlags flags, VehicleID veh, bool spread, bool auto_add)
{
	Vehicle *v = Vehicle::GetIfValid(veh);
	if (v == nullptr || !IsCompanyBuildableVehicleType(v) || !v->IsPrimaryVehicle() || v->orders == nullptr) return CMD_ERROR;

	CommandCost ret = CheckOwnership(v->owner);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		v->orders->spread = spread;
		v->orders->auto_add = auto_add;
		InvalidateWindowClassesData(WindowClass::Lines);
	}
	return CommandCost();
}
