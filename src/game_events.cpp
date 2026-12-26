/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file game_events.cpp Random events and contracts.
 *
 * Events: a town holds a festival or gets tourists and makes more passengers; an industry strikes and produces
 * nothing, or booms and produces twice as much. Disasters and recessions of the game are something else.
 *
 * Contracts: a town or industry asks for an amount of cargo within a year and pays a reward for it, on top of
 * the normal income; the first company to accept one gets it. Subsidies of the game pay more for a route instead.
 */

#include "stdafx.h"
#include "signal_rules.h"
#include "gameplay.h"
#include "town_growth.h"
#include "town_stops.h"
#include "gameplay_cmd.h"
#include "town.h"
#include "industry.h"
#include "station_base.h"
#include "company_base.h"
#include "company_func.h"
#include "cargotype.h"
#include "economy_func.h"
#include "news_func.h"
#include "strings_func.h"
#include "window_func.h"
#include "core/random_func.hpp"
#include "genworld.h"
#include "table/strings.h"

#include "command_func.h"
#include "core/backup_type.hpp"

#include "settings_type.h"
#include "timer/timer_game_calendar.h"
#include "safeguards.h"

GameplayOptions _gameplay_options; ///< What the gameplay features of this game do.
std::vector<GameEvent> _game_events; ///< Random events going on.
std::vector<Contract> _contracts; ///< Contracts offered or accepted.
uint32_t _next_contract_id = 1; ///< Number of the next contract.

/**
 * How much passengers and mail a town makes because of events.
 * @param town The town.
 * @return Percent of the normal amount.
 */
uint GetTownEventPercent(TownID town)
{
	uint percent = 100;
	for (const GameEvent &e : _game_events) {
		if (e.town != town) continue;
		if (e.kind == GameEventKind::Festival) percent = percent * 2;
		if (e.kind == GameEventKind::Tourists) percent = percent * 3 / 2;
	}
	return percent;
}

/**
 * How much an industry produces because of events.
 * @param industry The industry.
 * @return Percent of the normal amount.
 */
uint GetIndustryEventPercent(IndustryID industry)
{
	uint percent = 100;
	for (const GameEvent &e : _game_events) {
		if (e.industry != industry) continue;
		if (e.kind == GameEventKind::Strike) return 0;
		if (e.kind == GameEventKind::Boom) percent = percent * 2;
	}
	return percent;
}

/** Does a town or industry already have an event? */
static bool HasEvent(TownID town, IndustryID industry)
{
	return std::ranges::any_of(_game_events, [&](const GameEvent &e) {
		return (town != TownID::Invalid() && e.town == town) || (industry != IndustryID::Invalid() && e.industry == industry);
	});
}

/** Does an industry produce something? */
static bool IndustryProduces(const Industry *i)
{
	return std::ranges::any_of(i->produced, [](const auto &p) { return IsValidCargoType(p.cargo) && p.rate > 0; });
}

/** End the events whose time is over, and start a new one now and then. */
static void UpdateEvents()
{
	const TimerGameEconomy::Date today = TimerGameEconomy::date;
	for (auto it = _game_events.begin(); it != _game_events.end();) {
		const bool town_gone = it->town != TownID::Invalid() && !Town::IsValidID(it->town);
		const bool industry_gone = it->industry != IndustryID::Invalid() && !Industry::IsValidID(it->industry);
		if (it->end <= today || town_gone || industry_gone) {
			it = _game_events.erase(it);
		} else {
			++it;
		}
	}

	if (!_gameplay_options.events || _game_events.size() >= 3 || !Chance16(1, 3)) return;

	const GameEventKind kind = static_cast<GameEventKind>(RandomRange(to_underlying(GameEventKind::End)));
	GameEvent e;
	e.kind = kind;
	e.start = today;
	if (kind == GameEventKind::Festival || kind == GameEventKind::Tourists) {
		const uint min_population = kind == GameEventKind::Festival ? 1000 : 2000;
		std::vector<Town *> towns;
		for (Town *t : Town::Iterate()) {
			if (t->cache.population >= min_population && !HasEvent(t->index, IndustryID::Invalid())) towns.push_back(t);
		}
		if (towns.empty()) return;
		const Town *t = towns[RandomRange(static_cast<uint32_t>(towns.size()))];
		e.town = t->index;
		e.end = today + (kind == GameEventKind::Festival ? 30 : 90);
		_game_events.push_back(e);
		AddNewsItem(GetEncodedString(kind == GameEventKind::Festival ? STR_NEWS_EVENT_FESTIVAL : STR_NEWS_EVENT_TOURISTS, t->index),
				NewsType::General, NewsStyle::Normal, {}, t->index);
	} else {
		std::vector<Industry *> industries;
		for (Industry *i : Industry::Iterate()) {
			if (IndustryProduces(i) && !HasEvent(TownID::Invalid(), i->index)) industries.push_back(i);
		}
		if (industries.empty()) return;
		const Industry *i = industries[RandomRange(static_cast<uint32_t>(industries.size()))];
		e.industry = i->index;
		e.town = TownID::Invalid();
		e.end = today + (kind == GameEventKind::Strike ? 30 : 60);
		_game_events.push_back(e);
		AddIndustryNewsItem(GetEncodedString(kind == GameEventKind::Strike ? STR_NEWS_EVENT_STRIKE : STR_NEWS_EVENT_BOOM, i->index),
				NewsType::IndustryNobody, i->index);
	}
	InvalidateWindowClassesData(WindowClass::Contracts);
}

/**
 * The text of a contract: what has to be delivered where.
 * @param c The contract.
 * @return The text.
 */
std::string GetContractText(const Contract &c)
{
	if (c.kind == ContractKind::TownHighway) return GetString(STR_TENDER_HIGHWAY, c.town, c.other_town);
	if (c.kind == ContractKind::TownRail) return GetString(STR_TENDER_RAIL, c.town, c.other_town);
	if (c.kind == ContractKind::IndustrySupply) return GetString(STR_CONTRACT_INDUSTRY, c.cargo, c.goal, c.industry);
	return GetString(STR_CONTRACT_TOWN, c.cargo, c.goal, c.town);
}

/** Offer a new contract of a town: passengers or mail delivered at its stations. */
static bool OfferTownContract(Contract &c)
{
	std::vector<Town *> towns;
	for (Town *t : Town::Iterate()) {
		if (t->cache.population < 800) continue;
		if (std::ranges::any_of(_contracts, [t](const Contract &o) { return o.town == t->index && o.kind == ContractKind::TownDelivery; })) continue;
		towns.push_back(t);
	}
	if (towns.empty()) return false;
	const Town *t = towns[RandomRange(static_cast<uint32_t>(towns.size()))];

	/* Passengers mostly, sometimes mail. */
	std::vector<CargoType> cargoes;
	for (const CargoSpec *cs : CargoSpec::Iterate()) {
		if (!cs->IsValid()) continue;
		if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) {
			cargoes.insert(cargoes.end(), 3, cs->Index());
		} else if (IsCargoInClass(cs->Index(), CargoClass::Mail)) {
			cargoes.push_back(cs->Index());
		}
	}
	if (cargoes.empty()) return false;
	c.kind = ContractKind::TownDelivery;
	c.town = t->index;
	c.cargo = cargoes[RandomRange(static_cast<uint32_t>(cargoes.size()))];
	const bool mail = IsCargoInClass(c.cargo, CargoClass::Mail);
	c.goal = std::max<uint32_t>(mail ? 100 : 300, t->cache.population / (mail ? 12 : 4) / 50 * 50);
	return true;
}

/** Offer a new contract of an industry: a cargo it accepts. */
static bool OfferIndustryContract(Contract &c)
{
	std::vector<std::pair<Industry *, CargoType>> choices;
	for (Industry *i : Industry::Iterate()) {
		if (std::ranges::any_of(_contracts, [i](const Contract &o) { return o.industry == i->index; })) continue;
		for (const auto &a : i->accepted) {
			if (IsValidCargoType(a.cargo)) choices.emplace_back(i, a.cargo);
		}
	}
	if (choices.empty()) return false;
	const auto &[i, cargo] = choices[RandomRange(static_cast<uint32_t>(choices.size()))];
	c.kind = ContractKind::IndustrySupply;
	c.industry = i->index;
	c.town = i->town == nullptr ? TownID::Invalid() : i->town->index;
	c.cargo = cargo;
	c.goal = (500 + RandomRange(4) * 250);
	return true;
}

/** End offers nobody took, check deadlines, and offer a new contract now and then. */
static void UpdateContracts()
{
	const TimerGameEconomy::Date today = TimerGameEconomy::date;
	for (auto it = _contracts.begin(); it != _contracts.end();) {
		Contract &c = *it;
		const bool gone = (c.kind == ContractKind::TownDelivery && !Town::IsValidID(c.town)) ||
				(c.kind == ContractKind::IndustrySupply && !Industry::IsValidID(c.industry)) ||
				(c.IsTender() && (!Town::IsValidID(c.town) || !Town::IsValidID(c.other_town)));
		if (gone) {
			it = _contracts.erase(it);
			continue;
		}
		if (c.company == CompanyID::Invalid()) {
			if (c.offer_end <= today && c.IsTender()) ResolveTender(c);
			if (c.offer_end <= today && c.company == CompanyID::Invalid()) {
				it = _contracts.erase(it);
				continue;
			}
		} else if (!Company::IsValidID(c.company)) {
			it = _contracts.erase(it);
			continue;
		} else if (c.deadline <= today) {
			/* Not done in time: the town is disappointed. */
			if (Town::IsValidID(c.town)) {
				Backup<CompanyID> cur_company(_current_company, c.company);
				ChangeTownRating(Town::Get(c.town), -150, RATING_MINIMUM, DoCommandFlag::Execute);
				cur_company.Restore();
			}
			if (c.IsTender()) {
				/* The advance back, and a fine. */
				const Money fine = c.reward * (TENDER_ADVANCE + TENDER_FINE) / 100;
				SubtractMoneyFromCompany(c.company, CommandCost(ExpensesType::ContractRevenue, fine));
				AddNewsItem(GetEncodedString(STR_NEWS_TENDER_FAILED, GetString(STR_COMPANY_NAME, c.company), GetContractText(c), fine), NewsType::General, NewsStyle::Normal, {}, c.town);
				it = _contracts.erase(it);
				continue;
			}
			AddNewsItem(GetEncodedString(STR_NEWS_CONTRACT_FAILED, GetString(STR_COMPANY_NAME, c.company), GetContractText(c)),
					NewsType::General, NewsStyle::Normal, {}, c.town == TownID::Invalid() ? NewsReference{} : NewsReference{c.town});
			it = _contracts.erase(it);
			continue;
		}
		++it;
	}

	const uint offers = static_cast<uint>(std::ranges::count_if(_contracts, [](const Contract &c) { return c.company == CompanyID::Invalid() && !c.IsTender(); }));
	if (offers >= CONTRACT_MAX_OFFERS || !Chance16(1, 2)) return;

	Contract c;
	const bool ok = Chance16(1, 2) ? OfferTownContract(c) : OfferIndustryContract(c);
	if (!ok) return;
	c.id = _next_contract_id++;
	c.offer_end = today + 90;
	/* The reward: about what the cargo earns over a middle distance, paid on top of the normal income. */
	c.reward = std::max<Money>(GetTransportedGoodsIncome(c.goal, 60, 20, c.cargo), 10'000);
	_contracts.push_back(c);
	AddNewsItem(GetEncodedString(STR_NEWS_CONTRACT_OFFERED, GetContractText(c), c.reward),
			NewsType::General, NewsStyle::Normal, {}, c.kind == ContractKind::IndustrySupply ? NewsReference{c.industry} : NewsReference{c.town});
	InvalidateWindowClassesData(WindowClass::Contracts);
}

/** Count a delivery for the accepted contracts it is part of; pay the reward when one is done. */
static void AddContractProgress(Contract &c, uint amount)
{
	c.progress += amount;
	if (c.progress < c.goal) return;

	/* Done: the reward, and the town likes the company. */
	const CompanyID company = c.company;
	Backup<CompanyID> cur_company(_current_company, company);
	SubtractMoneyFromCompany(company, CommandCost(ExpensesType::ContractRevenue, -c.reward));
	if (Town::IsValidID(c.town)) ChangeTownRating(Town::Get(c.town), 200, RATING_MAXIMUM, DoCommandFlag::Execute);
	cur_company.Restore();
	AddNewsItem(GetEncodedString(STR_NEWS_CONTRACT_DONE, GetString(STR_COMPANY_NAME, company), GetContractText(c), c.reward),
			NewsType::General, NewsStyle::Normal, {}, c.town == TownID::Invalid() ? NewsReference{} : NewsReference{c.town});
	c.goal = 0; // Marks it for removal below.
}

/** Remove the contracts that were done. */
static void RemoveDoneContracts()
{
	std::erase_if(_contracts, [](const Contract &c) { return c.goal == 0; });
	InvalidateWindowClassesData(WindowClass::Contracts);
}

/**
 * Cargo was delivered at a station: count it for contracts of its town.
 * @param company The company that delivered.
 * @param cargo The cargo.
 * @param station Where it was delivered.
 * @param amount How much.
 */
void NoteContractTownDelivery(CompanyID company, CargoType cargo, StationID station, uint amount)
{
	if (IsCargoInClass(cargo, CargoClass::Passengers)) NoteChallengePassengers(company, amount);
	if (_contracts.empty() || amount == 0) return;
	const Station *st = Station::GetIfValid(station);
	if (st == nullptr || st->town == nullptr) return;
	bool done = false;
	for (Contract &c : _contracts) {
		if (c.kind != ContractKind::TownDelivery || c.company != company || c.cargo != cargo || c.town != st->town->index || c.goal == 0) continue;
		AddContractProgress(c, amount);
		done |= c.goal == 0;
	}
	if (done) RemoveDoneContracts();
	SetWindowDirty(WindowClass::Contracts, 0);
}

/**
 * Cargo was delivered to an industry: count it for contracts of the industry.
 * @param company The company that delivered.
 * @param industry The industry.
 * @param cargo The cargo.
 * @param amount How much the industry took.
 */
void NoteContractIndustryDelivery(CompanyID company, IndustryID industry, CargoType cargo, uint amount)
{
	if (_contracts.empty() || amount == 0) return;
	bool done = false;
	for (Contract &c : _contracts) {
		if (c.kind != ContractKind::IndustrySupply || c.company != company || c.cargo != cargo || c.industry != industry || c.goal == 0) continue;
		AddContractProgress(c, amount);
		done |= c.goal == 0;
	}
	if (done) RemoveDoneContracts();
	SetWindowDirty(WindowClass::Contracts, 0);
}

/**
 * Accept a contract that is offered.
 * @param flags Operation to perform.
 * @param contract_id The number of the contract.
 * @return The cost of this operation or an error.
 */
CommandCost CmdAcceptContract(DoCommandFlags flags, uint32_t contract_id)
{
	if (!Company::IsValidID(_current_company)) return CMD_ERROR;
	auto it = std::ranges::find_if(_contracts, [contract_id](const Contract &c) { return c.id == contract_id; });
	if (it == _contracts.end() || it->company != CompanyID::Invalid() || it->IsTender()) return CommandCost(STR_ERROR_CONTRACT_TAKEN);
	const uint mine = static_cast<uint>(std::ranges::count_if(_contracts, [](const Contract &c) { return c.company == _current_company && !c.IsTender(); }));
	if (mine >= CONTRACT_MAX_PER_COMPANY) return CommandCost(STR_ERROR_CONTRACT_TOO_MANY);

	if (flags.Test(DoCommandFlag::Execute)) {
		it->company = _current_company;
		it->deadline = TimerGameEconomy::date + CONTRACT_DAYS;
		it->progress = 0;
		InvalidateWindowClassesData(WindowClass::Contracts);
	}
	return CommandCost();
}

/** Whether the local company has a station of its own at a town, or takes cargo from an industry. */
static bool LocalCompanyServes(const Town *t, const Industry *i)
{
	for (const Station *st : Station::Iterate()) {
		if (st->owner != _local_company) continue;
		if (t != nullptr && st->town == t) return true;
		if (i != nullptr && i->stations_near.contains(const_cast<Station *>(st))) return true;
	}
	return false;
}

/**
 * Tell the other companies about a new line. It changes nothing in the game: players only read about it.
 * @param flags Operation to perform.
 * @param kind Kind of line.
 * @param from Town or industry where it starts.
 * @param to Town or industry where it ends.
 * @return The cost of this operation or an error.
 */
CommandCost CmdAnnounceLine(DoCommandFlags flags, LineKind kind, uint16_t from, uint16_t to)
{
	const Company *c = Company::GetIfValid(_current_company);
	if (c == nullptr || kind >= LineKind::End) return CMD_ERROR;
	const bool freight = kind == LineKind::Truck || kind == LineKind::FreightTrain;
	const Town *ta = freight ? nullptr : Town::GetIfValid(from), *tb = freight ? nullptr : Town::GetIfValid(to);
	const Industry *ia = freight ? Industry::GetIfValid(from) : nullptr, *ib = freight ? Industry::GetIfValid(to) : nullptr;
	if (freight ? (ia == nullptr || ib == nullptr) : (ta == nullptr || tb == nullptr)) return CMD_ERROR;
	if (!flags.Test(DoCommandFlag::Execute) || _current_company == _local_company) return CommandCost();

	const bool mine = Company::IsValidID(_local_company) && (LocalCompanyServes(ta, ia) || LocalCompanyServes(tb, ib));
	/* Buses and lorries are many: only those where the player is matter. */
	if (!mine && (kind == LineKind::Bus || kind == LineKind::Truck)) return CommandCost();

	const std::string name = GetString(STR_COMPANY_NAME, c->index);
	const StringID what = STR_NEWS_RIVAL_BUS + to_underlying(kind);
	const NewsType type = mine ? NewsType::CompanyInfo : NewsType::ArrivalOther;
	if (freight) {
		AddNewsItem(GetEncodedString(mine ? STR_NEWS_RIVAL_INDUSTRIES_MINE : STR_NEWS_RIVAL_INDUSTRIES, name, what, ia->index, ib->index), type, NewsStyle::Normal, {}, ia->index, ib->index);
	} else {
		AddNewsItem(GetEncodedString(mine ? STR_NEWS_RIVAL_TOWNS_MINE : STR_NEWS_RIVAL_TOWNS, name, what, ta->index, tb->index), type, NewsStyle::Normal, {}, ta->index, tb->index);
	}
	return CommandCost();
}

/**
 * The date to show the player for a date of the accounts. With longer years the calendar falls behind the accounts,
 * so a deadline has to be told in the calendar the player sees.
 * @param date Date of the accounts.
 * @return The date of the calendar at that moment.
 */
TimerGameEconomy::Date GetShownDate(TimerGameEconomy::Date date)
{
	if (TimerGameEconomy::UsingWallclockUnits()) return date;
	int days = (date - TimerGameEconomy::date).base();
	const int minutes = _settings_game.economy.minutes_per_calendar_year;
	if (minutes != CalendarTime::FROZEN_MINUTES_PER_YEAR) days = static_cast<int>(static_cast<int64_t>(days) * CalendarTime::DEF_MINUTES_PER_YEAR / minutes);
	return TimerGameEconomy::Date{std::max(0, TimerGameCalendar::date.base() + days)};
}

/**
 * Turn a gameplay feature on or off for the whole game.
 * @param flags Operation to perform.
 * @param option Which feature.
 * @param value On (1) or off (0), or the number for the options that are more than a switch.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetGameplayOptions(DoCommandFlags flags, GameplayOption option, uint16_t value)
{
	if (option >= GameplayOption::End) return CMD_ERROR;
	if (option == GameplayOption::YearLength) {
		if (value != CalendarTime::FROZEN_MINUTES_PER_YEAR && !IsInsideMM(value, CalendarTime::DEF_MINUTES_PER_YEAR, CalendarTime::MAX_MINUTES_PER_YEAR + 1)) return CMD_ERROR;
	} else if (option == GameplayOption::RoadJoining) {
		if (value >= to_underlying(RoadJoining::End)) return CMD_ERROR;
	} else if (value > (option == GameplayOption::RivalRoadVehicles ? 10000 : 1)) {
		return CMD_ERROR;
	}
	if (flags.Test(DoCommandFlag::Execute)) {
		switch (option) {
			case GameplayOption::Events: _gameplay_options.events = value != 0; break;
			case GameplayOption::TrackWear: _gameplay_options.track_wear = value != 0; break;
			case GameplayOption::Alerts: _gameplay_options.alerts = value != 0; break;
			case GameplayOption::TownStops: _gameplay_options.town_stops = value != 0; break;
			case GameplayOption::RivalRoadVehicles: _gameplay_options.rival_road_vehicles = value; break;
			case GameplayOption::RoadJoining: _gameplay_options.road_joining = static_cast<RoadJoining>(value); break;
			case GameplayOption::TownGrowth:
				_gameplay_options.town_growth = value != 0;
				for (Town *t : Town::Iterate()) UpdateTownService(t);
				InvalidateWindowClassesData(WindowClass::TownView);
				break;
			case GameplayOption::YearLength: _settings_game.economy.minutes_per_calendar_year = value; break;
			default: break;
		}
		InvalidateWindowClassesData(WindowClass::Contracts);
	}
	return CommandCost();
}

void TrackWearMonthlyLoop();
void AlertsMonthlyLoop();

/** Once a month: events, contracts, track wear and alerts. */
void GameplayMonthlyLoop()
{
	if (_generating_world) return;
	BuildTownStops();
	UpdateEvents();
	UpdateContracts();
	UpdateTenders();
	ChallengesMonthlyLoop();
	TrackWearMonthlyLoop();
	AlertsMonthlyLoop();
}

/** Forget everything, for a new or loaded game. */
void ClearGameplay()
{
	_gameplay_options = {};
	_game_events.clear();
	_contracts.clear();
	ClearChallenges();
	_signal_rules.clear();
	_next_contract_id = 1;
	_track_wear.clear();
	_track_renewal.clear();
	_jam_this_month.clear();
	_jam_last_month.clear();
	_line_vehicles_to_sell.clear();
}
