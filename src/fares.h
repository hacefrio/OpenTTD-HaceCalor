/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fares.h Prices of the tickets of passengers, and how passengers choose between companies. */

#ifndef FARES_H
#define FARES_H

#include "company_type.h"
#include "station_type.h"
#include "vehicle_type.h"
#include "town_type.h"
#include <map>
#include <span>
#include <vector>

struct OrderList;

static constexpr uint16_t FARE_MIN = 50; ///< Lowest price, in percent of the normal one.
static constexpr uint16_t FARE_MAX = 300; ///< Highest price, in percent of the normal one.
static constexpr uint16_t FARE_NORMAL = 100; ///< The normal price.
static constexpr uint16_t FARE_APPEAL_NORMAL = 100; ///< Passengers that come to a station, in percent, when nothing changes their mind.
static constexpr uint FARE_GIVE_IN_DAYS = 3; ///< Days a vehicle waits until the passengers that preferred another company get on.

/** A way to make a trip: what it costs and how fast it goes. */
struct FareService {
	CompanyID company; ///< Who offers it.
	uint fare; ///< Price in percent of the normal one.
	uint speed; ///< Highest speed of the vehicles.
};

using TownPair = std::pair<TownID, TownID>; ///< Two towns, the lowest number first.
using FareServices = std::map<TownPair, std::vector<FareService>>; ///< What each company offers between two towns.

uint GetCompanyFare(CompanyID company, VehicleType type);
uint GetLineFare(const OrderList *ol);
uint GetVehicleFare(const Vehicle *front);
bool IsPassengerLine(const OrderList *ol);

uint GetFareShare(const FareService &mine, std::span<const FareService> others);
FareServices CollectFareServices();
std::vector<FareService> GetRivalServices(const OrderList *ol, const FareServices &services);
uint GetLineAppeal(const OrderList *ol, const FareServices &services);
void UpdateFareAppeal();
uint16_t GetPassengersForOthers(const Vehicle *front);
uint CountPassengersTowards(const Vehicle *front);

void ShowFaresWindow(CompanyID company);

#endif /* FARES_H */
