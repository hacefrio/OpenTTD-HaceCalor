/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file concessions.cpp Living from the infrastructure: what other companies pay for roads, tracks and stations. */

#include "stdafx.h"
#include "challenges.h"
#include "concessions.h"
#include "airport.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "economy_func.h"
#include "gameplay_cmd.h"
#include "map_func.h"
#include "rail_sharing.h"
#include "road_toll.h"
#include "roadstop_base.h"
#include "rock_map.h"
#include "station_base.h"
#include "station_map.h"
#include "tile_map.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "window_func.h"

#include "safeguards.h"

std::map<std::pair<CompanyID, CompanyID>, InfraAccount> _infra_accounts;

/**
 * Pay for using the infrastructure of a company.
 * @param kind What was used.
 * @param v The front vehicle that used it, or nullptr for private cars.
 * @param receiver Who gets the money.
 * @param amount How much.
 */
void PayInfraFee(InfraKind kind, Vehicle *v, Owner receiver, Money amount)
{
	static constexpr ExpensesType COSTS[] = {ExpensesType::TollCosts, ExpensesType::TrackFeeCosts, ExpensesType::StationFeeCosts};
	static constexpr ExpensesType REVENUE[] = {ExpensesType::TollRevenue, ExpensesType::TrackFeeRevenue, ExpensesType::StationFeeRevenue};
	if (amount <= 0 || !Company::IsValidID(receiver)) return;
	if (v != nullptr && Company::IsValidID(v->owner)) {
		AutoRestoreBackup cur_company(_current_company, v->owner);
		SubtractMoneyFromCompany(v->owner, CommandCost(COSTS[to_underlying(kind)], amount));
		v->profit_this_year -= amount << 8;
		_infra_accounts[{receiver, v->owner}].this_year += amount;
	}
	AutoRestoreBackup cur_company(_current_company, receiver);
	SubtractMoneyFromCompany(receiver, CommandCost(REVENUE[to_underlying(kind)], -amount));
	NoteChallengeFees(receiver, amount);
}

/**
 * What stopping once at a station costs.
 * @param level The fee of the station.
 * @param type The kind of vehicle: bigger ones pay more.
 * @return The fee.
 */
Money GetStationFee(uint8_t level, VehicleType type)
{
	uint size = 1;
	switch (type) {
		case VehicleType::Train: size = 4; break;
		case VehicleType::Aircraft: size = 6; break;
		case VehicleType::Ship: size = 3; break;
		default: break;
	}
	return GetTollFee(level) * size / 2;
}

/**
 * What a company pays for stopping once at a station.
 * @param st The station.
 * @param company The company.
 * @param type The kind of vehicle.
 * @return The fee; 0 at its own stations, stops of towns and free ones.
 */
Money GetStationFeeFor(const Station *st, CompanyID company, VehicleType type)
{
	if (!st->shared || st->town_stop || st->owner == company || !Company::IsValidID(st->owner)) return 0;
	return GetStationFee(st->visit_fee, type);
}

/**
 * A vehicle stops at a station: if it is of another company, it pays.
 * @param v The front vehicle.
 * @param st The station.
 */
void ChargeStationFee(Vehicle *v, Station *st)
{
	if (!st->shared || st->town_stop || st->owner == v->owner || !Company::IsValidID(st->owner) || !Company::IsValidID(v->owner)) return;
	/* Whoever built the stop has paid for it already. */
	if (v->type == VehicleType::Road && IsStationRoadStopTile(v->tile) && RoadStop::GetByTile(v->tile, GetRoadStopType(v->tile))->GetBuilder() == v->owner) return;
	const Money fee = GetStationFeeFor(st, v->owner, v->type);
	st->visits_this_year++;
	if (fee <= 0) return;
	st->visit_income_this_year += fee;
	PayInfraFee(InfraKind::Station, v, st->owner, fee);
	if (st->owner == _local_company) ShowCostOrIncomeAnimation(v->x_pos, v->y_pos, v->z_pos, -fee);
}

/**
 * What it would cost today to build a station again, more or less.
 * @param st The station.
 * @return The cost.
 */
Money GetStationValue(const Station *st)
{
	Money value = 0;
	auto count = [&](const TileArea &area, Price price) {
		if (area.tile == INVALID_TILE) return;
		for (TileIndex t : area) {
			if (!IsTileType(t, TileType::Station) || GetStationIndex(t) != st->index) continue;
			value += GetPrice(price, 1, nullptr);
			if (IsUndergroundTile(t)) value += GetExcavationCost(t);
		}
	};
	count(st->train_station, Price::BuildStationRail);
	count(st->bus_station, Price::BuildStationBus);
	count(st->truck_station, Price::BuildStationTruck);
	count(st->ship_station, Price::BuildStationDock);
	if (st->airport.tile != INVALID_TILE) count(st->airport, Price::BuildStationAirport);
	for (const Airport &a : st->more_airports) if (a.tile != INVALID_TILE) count(a, Price::BuildStationAirport);
	return value;
}

/**
 * Income of a whole year: that of last year, or this year so far, if there was none.
 * @param this_year Income this year.
 * @param last_year Income last year.
 * @return The income of a year.
 */
Money GetYearlyIncome(Money this_year, Money last_year)
{
	if (last_year > 0) return last_year;
	return this_year * 12 / (static_cast<int>(TimerGameEconomy::month) + 1);
}

/**
 * Collect the works of a company that earn money from others.
 * @param company The company.
 * @return The works, those that earn most first.
 */
std::vector<ConcessionRow> CollectConcessions(CompanyID company)
{
	std::vector<ConcessionRow> rows;
	const Company *c = Company::GetIfValid(company);
	if (c == nullptr) return rows;

	for (const auto &[tile, tb] : _toll_booths) {
		if (tb.owner != company) continue;
		ConcessionRow &r = rows.emplace_back();
		r.kind = InfraKind::Toll;
		r.tile = tile;
		r.level = tb.bus_fee_level;
		r.uses_this_year = uint64_t{tb.vehicles_this_year} + tb.cars_this_year;
		r.uses_last_year = uint64_t{tb.vehicles_last_year} + tb.cars_last_year;
		r.income_this_year = tb.vehicle_income_this_year + tb.car_income_this_year;
		r.income_last_year = tb.vehicle_income_last_year + tb.car_income_last_year;
		uint booths;
		r.value = GetTollRoadValue(tile, booths);
		/* Several booths on one road pay for it together. */
		if (booths > 1) r.value /= booths;
	}
	for (const Station *st : Station::Iterate()) {
		if (st->owner != company || (!st->shared && st->visit_income_this_year == 0 && st->visit_income_last_year == 0)) continue;
		ConcessionRow &r = rows.emplace_back();
		r.kind = InfraKind::Station;
		r.tile = st->xy;
		r.station = st->index;
		r.level = st->visit_fee;
		r.uses_this_year = st->visits_this_year;
		r.uses_last_year = st->visits_last_year;
		r.income_this_year = st->visit_income_this_year;
		r.income_last_year = st->visit_income_last_year;
		r.value = GetStationValue(st);
	}
	if (c->open_tracks || c->track_fees_this_year != 0 || c->track_fees_last_year != 0) {
		ConcessionRow &r = rows.emplace_back();
		r.kind = InfraKind::Track;
		r.level = c->track_fee_level;
		r.income_this_year = c->track_fees_this_year;
		r.income_last_year = c->track_fees_last_year;
	}
	for (ConcessionRow &r : rows) {
		const Money yearly = GetYearlyIncome(r.income_this_year, r.income_last_year);
		if (yearly > 0 && r.value > 0) r.years = ClampTo<int>((r.value + yearly - 1) / yearly);
	}
	std::ranges::stable_sort(rows, std::greater{}, [](const ConcessionRow &r) { return r.income_this_year + r.income_last_year; });
	return rows;
}

/** Once a month: forget companies that are gone, and start a new year in January. */
void InfraMonthlyLoop()
{
	if (TimerGameEconomy::month == 0) {
		for (auto &[companies, a] : _infra_accounts) a = {0, a.this_year};
		for (Station *st : Station::Iterate()) {
			st->visits_last_year = std::exchange(st->visits_this_year, 0);
			st->visit_income_last_year = std::exchange(st->visit_income_this_year, 0);
		}
	}
	std::erase_if(_infra_accounts, [](const auto &p) { return !Company::IsValidID(p.first.first) || !Company::IsValidID(p.first.second); });
}

static const IntervalTimer<TimerGameEconomy> _infra_monthly({TimerGameEconomy::Trigger::Month, TimerGameEconomy::Priority::None}, [](auto) {
	InfraMonthlyLoop();
});

/**
 * Change what other companies pay to stop at a station.
 * @param flags What to do.
 * @param station_id The station.
 * @param level The fee in tenths of the normal one; 0 is free.
 * @return The cost, or an error.
 */
CommandCost CmdSetStationFee(DoCommandFlags flags, StationID station_id, uint8_t level)
{
	Station *st = Station::GetIfValid(station_id);
	if (st == nullptr || st->town_stop || st->owner == OWNER_NONE || level > STATION_FEE_MAX_LEVEL) return CMD_ERROR;
	CommandCost ret = CheckOwnership(st->owner);
	if (ret.Failed()) return ret;
	if (flags.Test(DoCommandFlag::Execute)) {
		st->visit_fee = level;
		InvalidateWindowClassesData(WindowClass::Concessions);
		SetWindowDirty(WindowClass::StationView, st->index);
	}
	return CommandCost();
}
