/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file concessions.h Living from the infrastructure: what other companies pay for roads, tracks and stations. */

#ifndef CONCESSIONS_H
#define CONCESSIONS_H

#include "company_type.h"
#include "economy_type.h"
#include "station_type.h"
#include "tile_type.h"
#include "vehicle_type.h"
#include <map>
#include <vector>

struct Station;

/** What another company is paid for. */
enum class InfraKind : uint8_t {
	Toll, ///< A toll booth.
	Track, ///< Open tracks.
	Station, ///< Stopping at a common station.
	End,
};

static constexpr uint8_t STATION_FEE_NORMAL_LEVEL = 10; ///< The normal fee of a station.
static constexpr uint8_t STATION_FEE_MAX_LEVEL = 100; ///< The highest fee: ten times the normal one.

/** What one company paid another one for all its infrastructure. */
struct InfraAccount {
	Money this_year = 0; ///< This year.
	Money last_year = 0; ///< Last year.
};
extern std::map<std::pair<CompanyID, CompanyID>, InfraAccount> _infra_accounts; ///< By the company that gets the money, and the one that pays.

/** A work that earns money from others: a toll booth, a common station or the open tracks. */
struct ConcessionRow {
	InfraKind kind = InfraKind::Toll; ///< What it is.
	TileIndex tile{}; ///< Where it is; not for tracks.
	StationID station = StationID::Invalid(); ///< The station.
	uint8_t level = 0; ///< Its fee in tenths of the normal one.
	uint64_t uses_this_year = 0; ///< Who paid this year.
	uint64_t uses_last_year = 0; ///< Last year.
	Money income_this_year = 0; ///< Income this year.
	Money income_last_year = 0; ///< Income last year.
	Money value = 0; ///< What it would cost today, more or less; 0 if unknown.
	int years = -1; ///< Years of income that pay for it; -1 without income.
};

void PayInfraFee(InfraKind kind, Vehicle *v, Owner receiver, Money amount);
Money GetStationFee(uint8_t level, VehicleType type);
Money GetStationFeeFor(const Station *st, CompanyID company, VehicleType type);
void ChargeStationFee(Vehicle *v, Station *st);
Money GetStationValue(const Station *st);
Money GetYearlyIncome(Money this_year, Money last_year);
std::vector<ConcessionRow> CollectConcessions(CompanyID company);
void InfraMonthlyLoop();
void ShowConcessionsWindow(CompanyID company);

#endif /* CONCESSIONS_H */
