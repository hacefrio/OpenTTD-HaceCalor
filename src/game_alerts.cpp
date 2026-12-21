/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file game_alerts.cpp Smart alerts, the map of jams, and vehicles a line no longer needs.
 *
 * The game already warns about lost vehicles, trains that find no path, old vehicles and vehicles that lost
 * money in a year. These alerts are about what it does not tell: a vehicle that has not moved for weeks, a
 * station where cargo piles up, a whole line losing money, worn rail and contracts running out of time.
 */

#include "stdafx.h"
#include "gameplay.h"
#include "game_stats.h"
#include "vehicle_base.h"
#include "station_base.h"
#include "order_base.h"
#include "company_func.h"
#include "news_func.h"
#include "strings_func.h"
#include "command_func.h"
#include "vehicle_cmd.h"
#include "misc/history_func.hpp"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "table/strings.h"

#include "company_base.h"

#include "network/network_type.h"

#include "safeguards.h"

std::map<TileIndex, uint16_t> _jam_this_month; ///< Days vehicles stood still on each tile this month, not at stations.
std::map<TileIndex, uint16_t> _jam_last_month; ///< The same, last month: shown on the map.
std::vector<VehicleID> _line_vehicles_to_sell; ///< Vehicles of lines with too many vehicles, on their way to a depot to be sold.

static std::map<VehicleID, uint16_t> _stopped_days; ///< Days each vehicle stood still, while it does.
static std::map<StationID, TimerGameEconomy::Date> _station_alerted; ///< When a full station was announced.
static std::map<OrderListID, TimerGameEconomy::Date> _line_alerted; ///< When a line losing money was announced.
static TimerGameEconomy::Date _wear_alerted{}; ///< When worn rail was announced.
static bool _wear_alerted_ever = false; ///< Whether worn rail was announced in this session.

static constexpr uint16_t ALERT_STOPPED_DAYS = 20; ///< Days a vehicle stands still before it is announced.
static constexpr uint ALERT_STATION_WAITING = 3000; ///< Cargo waiting at a station to announce it.

/**
 * How many days vehicles stood still on a tile last month.
 * @param tile The tile.
 * @return Vehicle days.
 */
uint GetJamDays(TileIndex tile)
{
	auto it = _jam_last_month.find(tile);
	return it == _jam_last_month.end() ? 0 : it->second;
}

/** Is a vehicle standing still where it should be moving? */
static bool IsVehicleStuck(const Vehicle *v)
{
	if (v->type != VehicleType::Train && v->type != VehicleType::Road) return false;
	if (!v->IsPrimaryVehicle() || v->vehstatus.Any({VehState::Stopped, VehState::Crashed}) || v->IsChainInDepot()) return false;
	if (v->cur_speed != 0 || v->breakdown_ctr == 1) return false;
	if (v->current_order.IsType(OT_LOADING)) return false;
	return true;
}

/** Each day: count vehicles standing still, and sell the vehicles lines no longer need. */
static const IntervalTimer<TimerGameEconomy> _alerts_daily({TimerGameEconomy::Trigger::Day, TimerGameEconomy::Priority::None}, [](auto) {
	std::map<VehicleID, uint16_t> stopped;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!IsVehicleStuck(v)) continue;
		uint16_t &jam = _jam_this_month[v->tile];
		if (jam < UINT16_MAX) jam++;

		auto it = _stopped_days.find(v->index);
		const uint16_t days = it == _stopped_days.end() ? 1 : static_cast<uint16_t>(std::min<uint>(UINT16_MAX, it->second + 1));
		stopped[v->index] = days;
		if (days == ALERT_STOPPED_DAYS && v->owner == _local_company && _gameplay_options.alerts) {
			AddVehicleAdviceNewsItem(AdviceType::VehicleStopped, GetEncodedString(STR_NEWS_VEHICLE_STOPPED_LONG, v->index, days), v->index);
		}
	}
	_stopped_days = std::move(stopped);

	/* Vehicles a line no longer needs: sold once they stand in a depot. */
	for (auto it = _line_vehicles_to_sell.begin(); it != _line_vehicles_to_sell.end();) {
		Vehicle *v = Vehicle::GetIfValid(*it);
		if (v == nullptr || !v->IsPrimaryVehicle() || !Company::IsValidID(v->owner)) {
			it = _line_vehicles_to_sell.erase(it);
			continue;
		}
		Backup<CompanyID> cur_company(_current_company, v->owner);
		if (v->IsStoppedInDepot()) {
			const CommandCost ret = Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, v->index, true, false, ClientID::Invalid);
			if (ret.Succeeded()) SubtractMoneyFromCompany(v->owner, ret);
			cur_company.Restore();
			it = _line_vehicles_to_sell.erase(it);
			continue;
		}
		if (!v->current_order.IsType(OT_GOTO_DEPOT)) {
			/* Sent again, for example when the depot order was lost. */
			Command<Commands::SendVehicleToDepot>::Do(DoCommandFlag::Execute, v->index, DepotCommandFlags{}, {});
		}
		cur_company.Restore();
		++it;
	}
});

/** Was something announced less than a number of days ago? */
static bool AlertedRecently(TimerGameEconomy::Date when, int days)
{
	return when != TimerGameEconomy::Date{} && TimerGameEconomy::date < when + days;
}

/** Once a month: rotate the jams, and the alerts of the local company. */
void AlertsMonthlyLoop()
{
	_jam_last_month = std::move(_jam_this_month);
	_jam_this_month.clear();

	const CompanyID company = _local_company;
	if (!_gameplay_options.alerts || !Company::IsValidID(company)) return;
	const TimerGameEconomy::Date today = TimerGameEconomy::date;

	/* Stations where cargo piles up. */
	for (const Station *st : Station::Iterate()) {
		if (st->owner != company) continue;
		const uint waiting = GetStationWaitingCargo(st->index);
		if (waiting < ALERT_STATION_WAITING) continue;
		auto it = _station_alerted.find(st->index);
		if (it != _station_alerted.end() && AlertedRecently(it->second, 180)) continue;
		_station_alerted[st->index] = today;
		AddNewsItem(GetEncodedString(STR_NEWS_STATION_FULL, st->index, waiting), NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour}, st->index);
	}

	/* Lines losing money for three months. */
	for (const OrderList *ol : OrderList::Iterate()) {
		const Vehicle *first = ol->GetFirstSharedVehicle();
		if (first == nullptr || first->owner != company) continue;
		const LineStats *stats = GetLineStats(ol->index);
		if (stats == nullptr) continue;
		Money profit = 0;
		bool known = true;
		for (uint age = 0; age < 3; age++) {
			if (!IsValidHistory(stats->valid, HISTORY_MONTH, age)) {
				known = false;
				break;
			}
			profit += stats->history[HISTORY_MONTH.first + age].profit;
		}
		if (!known || profit >= 0) continue;
		auto it = _line_alerted.find(ol->index);
		if (it != _line_alerted.end() && AlertedRecently(it->second, 365)) continue;
		_line_alerted[ol->index] = today;
		AddVehicleAdviceNewsItem(AdviceType::VehicleUnprofitable, GetEncodedString(STR_NEWS_LINE_LOSING, first->index, -profit, ol->GetNumVehicles()), first->index);
	}

	/* Worn rail. */
	TileIndex worst = INVALID_TILE;
	const uint worn = CountWornTracks(company, &worst);
	if (worn > 0 && !(_wear_alerted_ever && AlertedRecently(_wear_alerted, 365))) {
		_wear_alerted = today;
		_wear_alerted_ever = true;
		AddNewsItem(GetEncodedString(STR_NEWS_TRACK_WORN, worn), NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour}, worst);
	}

	/* Contracts running out of time. */
	for (Contract &c : _contracts) {
		if (c.company != company || c.warned || c.goal == 0) continue;
		if (c.deadline - today > 60 || c.progress * 4 >= c.goal * 3) continue;
		c.warned = true;
		AddNewsItem(GetEncodedString(STR_NEWS_CONTRACT_HURRY, GetContractText(c), c.progress, c.goal, c.deadline),
				NewsType::Advice, NewsStyle::Small, {NewsFlag::InColour}, c.town == TownID::Invalid() ? NewsReference{} : NewsReference{c.town});
	}
}
