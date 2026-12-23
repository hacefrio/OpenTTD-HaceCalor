/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fares.cpp Prices of the tickets of passengers, and how passengers choose between companies. */

#include "stdafx.h"
#include "fares.h"
#include "cargotype.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "gameplay_cmd.h"
#include "order_base.h"
#include "station_base.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "town.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "window_func.h"

#include "safeguards.h"

static constexpr size_t FARE_MAX_TOWNS = 16; ///< Towns of a line that are compared with other lines.

/**
 * Get the price a company asks for a type of transport, when the line has no price of its own.
 * @param company The company.
 * @param type The type of transport.
 * @return The price, in percent of the normal one.
 */
uint GetCompanyFare(CompanyID company, VehicleType type)
{
	const Company *c = Company::GetIfValid(company);
	if (c == nullptr) return FARE_NORMAL;
	const uint own = IsCompanyBuildableVehicleType(type) ? c->fares[1 + to_underlying(type)] : 0;
	return own != 0 ? own : c->fares[0];
}

/**
 * Get the price of a line.
 * @param ol The line.
 * @return The price, in percent of the normal one.
 */
uint GetLineFare(const OrderList *ol)
{
	if (ol->fare != 0) return ol->fare;
	const Vehicle *v = ol->GetFirstSharedVehicle();
	return v == nullptr ? FARE_NORMAL : GetCompanyFare(v->owner, v->type);
}

/**
 * Get the price passengers of a vehicle pay.
 * @param front The first part of the vehicle.
 * @return The price, in percent of the normal one.
 */
uint GetVehicleFare(const Vehicle *front)
{
	return front->orders != nullptr && front->orders->fare != 0 ? front->orders->fare : GetCompanyFare(front->owner, front->type);
}

/**
 * Check if a line has room for passengers.
 * @param ol The line.
 * @return True if its first vehicle takes passengers.
 */
bool IsPassengerLine(const OrderList *ol)
{
	for (const Vehicle *v = ol->GetFirstSharedVehicle(); v != nullptr; v = v->Next()) {
		if (v->cargo_cap > 0 && IsValidCargoType(v->cargo_type) && IsCargoInClass(v->cargo_type, CargoClass::Passengers)) return true;
	}
	return false;
}

/** What a line offers to its passengers. */
static FareService GetService(const OrderList *ol)
{
	const Vehicle *v = ol->GetFirstSharedVehicle();
	return {v->owner, GetLineFare(ol), static_cast<uint>(std::max(1, v->GetDisplayMaxSpeed()))};
}

/** Each company counts once: with its cheapest service, and of those the fastest. */
static void AddService(std::vector<FareService> &services, const FareService &s)
{
	auto it = std::ranges::find(services, s.company, &FareService::company);
	if (it == services.end()) {
		services.push_back(s);
	} else if (s.fare < it->fare || (s.fare == it->fare && s.speed > it->speed)) {
		*it = s;
	}
}

/**
 * Get how many of the passengers choose a service. Half of them are thrifty and look at the price only; the other
 * half are in a hurry, and pay for speed as long as it is worth it.
 * @param mine The service.
 * @param others The other ways to make the same trip.
 * @return The passengers that choose it, in percent; all of them when there is no other.
 */
uint GetFareShare(const FareService &mine, std::span<const FareService> others)
{
	if (others.empty()) return 100;
	auto thrifty = [](const FareService &s) { return uint64_t{100'000'000} / (uint64_t{s.fare} * s.fare); };
	auto hurried = [](const FareService &s) { return uint64_t{s.speed} * 100'000 / s.fare; };
	uint64_t all_thrifty = thrifty(mine), all_hurried = hurried(mine);
	for (const FareService &s : others) {
		all_thrifty += thrifty(s);
		all_hurried += hurried(s);
	}
	return Clamp<uint>(static_cast<uint>(50 * thrifty(mine) / all_thrifty + 50 * hurried(mine) / all_hurried), 5, 95);
}

/** The pairs of towns a line joins; a line inside one town joins it with itself. */
static std::vector<TownPair> GetTownPairs(const OrderList *ol)
{
	std::vector<TownID> towns;
	StationID first = StationID::Invalid();
	bool two_stations = false;
	for (const Order &o : ol->GetOrders()) {
		if (!o.IsType(OT_GOTO_STATION)) continue;
		const Station *st = Station::GetIfValid(o.GetDestination().ToStationID());
		if (st == nullptr || st->town == nullptr) continue;
		if (first == StationID::Invalid()) first = st->index;
		two_stations |= st->index != first;
		if (towns.size() < FARE_MAX_TOWNS && std::ranges::find(towns, st->town->index) == towns.end()) towns.push_back(st->town->index);
	}
	std::vector<TownPair> pairs;
	if (!two_stations) return pairs;
	if (towns.size() == 1) pairs.emplace_back(towns[0], towns[0]);
	std::ranges::sort(towns);
	for (size_t i = 0; i < towns.size(); i++) {
		for (size_t j = i + 1; j < towns.size(); j++) pairs.emplace_back(towns[i], towns[j]);
	}
	return pairs;
}

/**
 * Collect what all companies offer to passengers.
 * @return The services between each pair of towns.
 */
FareServices CollectFareServices()
{
	FareServices services;
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *v = ol->GetFirstSharedVehicle();
		if (v == nullptr || !v->IsPrimaryVehicle() || !Company::IsValidID(v->owner) || !IsPassengerLine(ol)) continue;
		const FareService s = GetService(ol);
		for (const TownPair &pair : GetTownPairs(ol)) AddService(services[pair], s);
	}
	return services;
}

/**
 * Get how many passengers a line attracts because of its price and its rivals.
 * @param ol The line, with vehicles.
 * @param services What everybody offers.
 * @return The passengers, in percent of the normal number.
 */
uint GetLineAppeal(const OrderList *ol, const FareServices &services)
{
	const FareService mine = GetService(ol);
	/* Dear tickets keep people at home: the most money without rivals is earned at about 130 percent. */
	const int demand = 160 - static_cast<int>(mine.fare) * 6 / 10;

	/* On each trip the strongest rival counts. */
	int change = 0, trips = 0;
	for (const TownPair &pair : GetTownPairs(ol)) {
		trips++;
		auto it = services.find(pair);
		if (it == services.end()) continue;
		uint worst = 100;
		for (const FareService &other : it->second) {
			if (other.company != mine.company) worst = std::min(worst, GetFareShare(mine, {&other, 1}));
		}
		if (worst != 100) change += Clamp(static_cast<int>(worst) - 50, -40, 20);
	}
	return static_cast<uint>(std::max(10, demand + (trips == 0 ? 0 : change / trips)));
}

/**
 * Get what other companies offer for the trips of a line.
 * @param ol The line.
 * @param services What everybody offers.
 * @return The other services, the cheapest first.
 */
std::vector<FareService> GetRivalServices(const OrderList *ol, const FareServices &services)
{
	std::vector<FareService> rivals;
	const Vehicle *v = ol->GetFirstSharedVehicle();
	if (v == nullptr) return rivals;
	for (const TownPair &pair : GetTownPairs(ol)) {
		auto it = services.find(pair);
		if (it == services.end()) continue;
		for (const FareService &s : it->second) if (s.company != v->owner) AddService(rivals, s);
	}
	std::ranges::stable_sort(rivals, {}, &FareService::fare);
	return rivals;
}

/** Work out again how many passengers come to each station. A station with several lines is as good as the best one. */
void UpdateFareAppeal()
{
	const FareServices services = CollectFareServices();
	std::map<StationID, uint> best;
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *v = ol->GetFirstSharedVehicle();
		if (v == nullptr || !v->IsPrimaryVehicle() || !Company::IsValidID(v->owner) || !IsPassengerLine(ol)) continue;
		const uint appeal = GetLineAppeal(ol, services);
		for (const Order &o : ol->GetOrders()) {
			if (!o.IsType(OT_GOTO_STATION)) continue;
			uint &b = best[o.GetDestination().ToStationID()];
			b = std::max(b, appeal);
		}
	}
	for (Station *st : Station::Iterate()) {
		auto it = best.find(st->index);
		st->fare_appeal = it == best.end() ? FARE_APPEAL_NORMAL : static_cast<uint16_t>(it->second);
	}
}

static const IntervalTimer<TimerGameEconomy> _fares_daily({TimerGameEconomy::Trigger::Day, TimerGameEconomy::Priority::None}, [](auto) {
	UpdateFareAppeal();
});

/** The next station of a line after a station, in the order the vehicle goes. */
static StationID GetNextStation(const OrderList *ol, StationID from)
{
	const std::span<const Order> orders = ol->GetOrders();
	for (size_t i = 0; i < orders.size(); i++) {
		if (!orders[i].IsType(OT_GOTO_STATION) || orders[i].GetDestination() != from) continue;
		for (size_t j = 1; j < orders.size(); j++) {
			const Order &o = orders[(i + j) % orders.size()];
			if (o.IsType(OT_GOTO_STATION) && o.GetDestination() != from) return o.GetDestination().ToStationID();
		}
	}
	return StationID::Invalid();
}

/**
 * Count the passengers waiting at the station of a vehicle that can get on it: those for its next stations, and
 * those who don't mind where they go.
 * @param front The first part of the vehicle, that is loading.
 * @return The passengers.
 */
uint CountPassengersTowards(const Vehicle *front)
{
	const Station *st = Station::GetIfValid(front->last_station_visited);
	if (st == nullptr) return 0;
	std::vector<StationID> next;
	front->GetNextStoppingStation(next);
	next.push_back(StationID::Invalid());
	std::ranges::sort(next);
	next.erase(std::unique(next.begin(), next.end()), next.end());

	uint count = 0;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (!IsCargoInClass(cs->Index(), CargoClass::Passengers)) continue;
		const GoodsEntry &ge = st->goods[cs->Index()];
		if (!ge.HasData()) continue;
		for (StationID n : next) {
			const auto [begin, end] = ge.GetData().cargo.Packets()->equal_range(n);
			for (auto it = begin; it != end; ++it) count += (*it)->Count();
		}
	}
	return count;
}

/**
 * Get how many of the passengers waiting at a common station let a vehicle go, because they prefer another company
 * that goes from there to the same station.
 * @param front The first part of the vehicle, that just arrived.
 * @return The passengers that stay.
 */
uint16_t GetPassengersForOthers(const Vehicle *front)
{
	const Station *st = Station::GetIfValid(front->last_station_visited);
	if (st == nullptr || !st->shared || front->orders == nullptr || !Company::IsValidID(front->owner) || !IsPassengerLine(front->orders)) return 0;
	const StationID next = GetNextStation(front->orders, st->index);
	if (next == StationID::Invalid()) return 0;

	std::vector<FareService> others;
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *v = ol->GetFirstSharedVehicle();
		if (v == nullptr || v->owner == front->owner || !v->IsPrimaryVehicle() || !Company::IsValidID(v->owner)) continue;
		if (GetNextStation(ol, st->index) != next || !IsPassengerLine(ol)) continue;
		AddService(others, GetService(ol));
	}
	if (others.empty()) return 0;
	return ClampTo<uint16_t>(CountPassengersTowards(front) * (100 - GetFareShare(GetService(front->orders), others)) / 100);
}

/** Check a price given by a player. */
static bool IsValidFare(uint16_t percent)
{
	return percent >= FARE_MIN && percent <= FARE_MAX;
}

/** Show the change right away. */
static void FaresChanged()
{
	UpdateFareAppeal();
	InvalidateWindowClassesData(WindowClass::Fares);
	SetWindowClassesDirty(WindowClass::Lines);
}

/**
 * Change the prices of a company.
 * @param flags What to do.
 * @param target 0 for all its lines, or 1 plus a #VehicleType for one type of transport.
 * @param percent The price in percent of the normal one; 0 for a type of transport that has no price of its own.
 * @return The cost, or an error.
 */
CommandCost CmdSetFare(DoCommandFlags flags, uint8_t target, uint16_t percent)
{
	Company *c = Company::GetIfValid(_current_company);
	if (c == nullptr || target >= c->fares.size()) return CMD_ERROR;
	if (!IsValidFare(percent) && (percent != 0 || target == 0)) return CMD_ERROR;
	if (flags.Test(DoCommandFlag::Execute)) {
		c->fares[target] = percent;
		FaresChanged();
	}
	return CommandCost();
}

/**
 * Change the price of a line.
 * @param flags What to do.
 * @param veh A vehicle of the line.
 * @param percent The price in percent of the normal one; 0 to use that of the company.
 * @return The cost, or an error.
 */
CommandCost CmdSetLineFare(DoCommandFlags flags, VehicleID veh, uint16_t percent)
{
	Vehicle *v = Vehicle::GetIfValid(veh);
	if (v == nullptr || !IsCompanyBuildableVehicleType(v) || !v->IsPrimaryVehicle() || v->orders == nullptr) return CMD_ERROR;
	if (!IsValidFare(percent) && percent != 0) return CMD_ERROR;

	CommandCost ret = CheckOwnership(v->owner);
	if (ret.Failed()) return ret;

	if (flags.Test(DoCommandFlag::Execute)) {
		v->orders->fare = percent;
		FaresChanged();
	}
	return CommandCost();
}
