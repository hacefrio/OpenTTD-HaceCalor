/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file tenders.cpp Tenders: a town wants a highway or a train to another town, and pays the company that asks the least.
 *
 * Every company may send one secret bid until the tender closes. The cheapest one wins; a good name in the town counts
 * for up to a tenth of the price. The winner gets a part of its price at once and the rest when it is ready. When it is
 * not ready in time, it gives the advance back and pays a fine. What it built stays its own, so it may ask a toll.
 */

#include "stdafx.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "highway.h"
#include "private_cars.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/backup_type.hpp"
#include "core/random_func.hpp"
#include "landscape.h"
#include "news_func.h"
#include "road_func.h"
#include "road_map.h"
#include "station_base.h"
#include "strings_func.h"
#include "tilearea_spiral.h"
#include "town.h"
#include "train.h"
#include "window_func.h"

#include <set>

#include "table/strings.h"

#include "safeguards.h"

static constexpr uint TENDER_FAST_SEARCH = 30000; ///< Places looked at for each try of a highway by a computer player.

/** The road in the middle of a town, or #INVALID_TILE. */
static TileIndex GetTownRoad(const Town *t)
{
	for (TileIndex tile : SpiralTileSequence(t->xy, 15)) {
		if (IsNormalRoadTile(tile) && HasTileRoadType(tile, RoadTramType::Road) && GetRoadOwner(tile, RoadTramType::Road) == OWNER_TOWN) return tile;
	}
	return INVALID_TILE;
}

/**
 * How much of a highway between two towns a company has: both ways, more than half of the distance on its own roads,
 * most of them one way roads.
 * @return Percent; 100 when it is ready.
 */
static uint GetHighwayProgress(const Town *a, const Town *b, CompanyID company)
{
	const TileIndex from = GetTownRoad(a), to = GetTownRoad(b);
	if (from == INVALID_TILE || to == INVALID_TILE) return 0;
	const uint distance = std::max(1U, DistanceManhattan(from, to));
	uint percent = 100;
	for (bool there : {true, false}) {
		const RoadTrip trip = there ? FindRoadTrip(from, to, company) : FindRoadTrip(to, from, company);
		if (trip.length == 0 || trip.length > distance * 2 + 60) return 0;
		percent = std::min({percent, trip.own * 200 / distance, trip.one_way * 250 / distance});
	}
	return percent;
}

/**
 * How far passenger trains between two towns are.
 * @param company The company, or an invalid one for all of them.
 * @return Percent: 50 with a train that goes there, 100 when it earned money.
 */
static uint GetRailProgress(const Town *a, const Town *b, CompanyID company)
{
	uint percent = 0;
	for (const Train *v : Train::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->orders == nullptr || (company != CompanyID::Invalid() && v->owner != company)) continue;
		bool at_a = false, at_b = false, people = false;
		for (const Order &o : v->Orders()) {
			if (!o.IsType(OT_GOTO_STATION)) continue;
			const Station *st = Station::GetIfValid(o.GetDestination().ToStationID());
			if (st == nullptr) continue;
			at_a |= st->town == a;
			at_b |= st->town == b;
		}
		if (!at_a || !at_b) continue;
		for (const Train *u = v; u != nullptr; u = u->Next()) people |= u->cargo_cap > 0 && IsCargoInClass(u->cargo_type, CargoClass::Passengers);
		if (!people) continue;
		if (v->profit_this_year > 0 || v->profit_last_year > 0) return 100;
		percent = 50;
	}
	return percent;
}

/**
 * How much of a tender is ready.
 * @param c The tender, with a company.
 * @return Percent.
 */
uint GetTenderProgress(const Contract &c)
{
	const Town *a = Town::GetIfValid(c.town), *b = Town::GetIfValid(c.other_town);
	if (a == nullptr || b == nullptr || c.company == CompanyID::Invalid()) return 0;
	return c.kind == ContractKind::TownHighway ? GetHighwayProgress(a, b, c.company) : GetRailProgress(a, b, c.company);
}

/** Does it exist already, whoever built it? */
static bool IsBuiltAlready(ContractKind kind, const Town *a, const Town *b)
{
	if (kind == ContractKind::TownRail) return GetRailProgress(a, b, CompanyID::Invalid()) != 0;
	for (const Company *c : Company::Iterate()) {
		/* Without much road it has no highway: that is quicker to see. */
		uint pieces = 0;
		for (uint n : c->infrastructure.road) pieces += n;
		if (pieces >= DistanceManhattan(a->xy, b->xy) && GetHighwayProgress(a, b, c->index) >= 50) return true;
	}
	return false;
}

/**
 * A town opens a tender.
 * @param kind What it wants.
 * @param from The town.
 * @param to The other town.
 * @return Whether it did.
 */
bool OfferTender(ContractKind kind, TownID from, TownID to)
{
	const Town *a = Town::GetIfValid(from), *b = Town::GetIfValid(to);
	if (a == nullptr || b == nullptr || IsBuiltAlready(kind, a, b)) return false;
	Contract c;
	c.id = _next_contract_id++;
	c.kind = kind;
	c.town = from;
	c.other_town = to;
	c.goal = 100;
	c.offer_end = TimerGameEconomy::date + 85;
	/* About twice what it costs on flat land. */
	const int64_t distance = DistanceManhattan(a->xy, b->xy);
	const Money piece = RoadBuildCost(ROADTYPE_ROAD);
	c.reward = kind == ContractKind::TownHighway ? piece * (distance * 11 + 60) : piece * (distance * 24 + 700);
	c.reward = c.reward / 1000 * 1000 + 1000;
	_contracts.push_back(c);
	AddNewsItem(GetEncodedString(STR_NEWS_TENDER_OPEN, GetContractText(c), c.reward, GetShownDate(c.offer_end)), NewsType::General, NewsStyle::Normal, {}, from);
	InvalidateWindowClassesData(WindowClass::Contracts);
	return true;
}

/** Now and then a town wants something. */
static void OfferRandomTender()
{
	const auto open = std::ranges::count_if(_contracts, [](const Contract &c) { return c.IsTender() && c.company == CompanyID::Invalid(); });
	const auto active = std::ranges::count_if(_contracts, [](const Contract &c) { return c.IsTender(); });
	if (open >= TENDER_MAX_OPEN || active >= TENDER_MAX_ACTIVE || !Chance16(1, 3)) return;

	const ContractKind kind = Chance16(3, 5) ? ContractKind::TownHighway : ContractKind::TownRail;
	std::vector<const Town *> towns;
	for (const Town *t : Town::Iterate()) if (t->cache.population >= 1000) towns.push_back(t);
	if (towns.empty()) return;
	const Town *a = towns[RandomRange(static_cast<uint32_t>(towns.size()))];
	const uint near = kind == ContractKind::TownHighway ? 35 : 25, far = kind == ContractKind::TownHighway ? 130 : 75;
	towns.clear();
	for (const Town *t : Town::Iterate()) {
		if (t == a || t->cache.population < 500) continue;
		const uint distance = DistanceManhattan(a->xy, t->xy);
		if (distance < near || distance > far) continue;
		if (std::ranges::any_of(_contracts, [&](const Contract &c) { return c.IsTender() && ((c.town == a->index && c.other_town == t->index) || (c.town == t->index && c.other_town == a->index)); })) continue;
		towns.push_back(t);
	}
	if (towns.empty()) return;
	OfferTender(kind, a->index, towns[RandomRange(static_cast<uint32_t>(towns.size()))]->index);
}

/** How many tenders a company is building. */
static uint CountTendersOf(CompanyID company)
{
	return static_cast<uint>(std::ranges::count_if(_contracts, [company](const Contract &c) { return c.IsTender() && c.company == company; }));
}

/**
 * The tender closes: the cheapest bid wins. Without a bid it stays without a company.
 * @param c The tender.
 */
void ResolveTender(Contract &c)
{
	const Town *t = Town::GetIfValid(c.town);
	if (t == nullptr || !c.IsTender() || c.company != CompanyID::Invalid()) return;
	CompanyID winner = CompanyID::Invalid();
	int64_t best = 0;
	uint count = 0;
	for (const Company *company : Company::Iterate()) {
		const int64_t bid = c.bids[company->index.base()];
		if (bid <= 0 || CountTendersOf(company->index) >= TENDER_MAX_PER_COMPANY) continue;
		count++;
		/* A company the town likes a lot may ask a tenth more. */
		const int64_t value = bid * (1000 - std::clamp<int>(t->ratings[company->index], 0, 1000) / 10);
		if (winner != CompanyID::Invalid() && value >= best) continue;
		winner = company->index;
		best = value;
	}
	if (winner == CompanyID::Invalid()) return;

	c.company = winner;
	c.reward = c.bids[winner.base()];
	c.progress = 0;
	c.warned = false;
	const Town *other = Town::GetIfValid(c.other_town);
	c.deadline = TimerGameEconomy::date + 730 + (other == nullptr ? 0 : static_cast<int>(DistanceManhattan(t->xy, other->xy)) * 3);
	SubtractMoneyFromCompany(winner, CommandCost(ExpensesType::ContractRevenue, -(c.reward * TENDER_ADVANCE / 100)));
	AddNewsItem(GetEncodedString(STR_NEWS_TENDER_WON, GetString(STR_COMPANY_NAME, winner), GetContractText(c), c.reward, count, GetShownDate(c.deadline)), NewsType::General, NewsStyle::Normal, {}, c.town);
	InvalidateWindowClassesData(WindowClass::Contracts);
}

/** Once a month: look at what is being built, pay for what is ready, and open new tenders. */
void UpdateTenders()
{
	for (Contract &c : _contracts) {
		if (!c.IsTender() || !Company::IsValidID(c.company)) continue;
		c.progress = std::min(100U, GetTenderProgress(c));
		if (c.progress < 100) continue;
		SubtractMoneyFromCompany(c.company, CommandCost(ExpensesType::ContractRevenue, -(c.reward - c.reward * TENDER_ADVANCE / 100)));
		{
			AutoRestoreBackup cur_company(_current_company, c.company);
			for (TownID town : {c.town, c.other_town}) {
				if (Town *t = Town::GetIfValid(town); t != nullptr) ChangeTownRating(t, 200, RATING_MAXIMUM, DoCommandFlag::Execute);
			}
		}
		AddNewsItem(GetEncodedString(STR_NEWS_TENDER_DONE, GetString(STR_COMPANY_NAME, c.company), GetContractText(c), c.reward - c.reward * TENDER_ADVANCE / 100), NewsType::General, NewsStyle::Normal, {}, c.town);
		NoteChallengeTender(c.company);
		c.goal = 0;
	}
	std::erase_if(_contracts, [](const Contract &c) { return c.goal == 0; });
	OfferRandomTender();
	InvalidateWindowClassesData(WindowClass::Contracts);
}

/** Find a tender by its number. */
static Contract *FindTender(uint32_t id)
{
	auto it = std::ranges::find_if(_contracts, [id](const Contract &c) { return c.id == id && c.IsTender(); });
	return it == _contracts.end() ? nullptr : &*it;
}

/**
 * Offer to do a tender for a price, or change or take back the bid.
 * @param flags Operation to perform.
 * @param contract_id The number of the tender.
 * @param price What the company asks; 0 takes the bid back.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBidTender(DoCommandFlags flags, uint32_t contract_id, Money price)
{
	if (!Company::IsValidID(_current_company)) return CMD_ERROR;
	Contract *c = FindTender(contract_id);
	if (c == nullptr || c->company != CompanyID::Invalid()) return CommandCost(STR_ERROR_TENDER_CLOSED);
	if (price < 0) return CMD_ERROR;
	if (price > c->reward) return CommandCostWithParam(STR_ERROR_TENDER_TOO_EXPENSIVE, static_cast<uint64_t>(c->reward.base()));
	if (price > 0 && CountTendersOf(_current_company) >= TENDER_MAX_PER_COMPANY) return CommandCost(STR_ERROR_TENDER_TOO_MANY);

	if (flags.Test(DoCommandFlag::Execute)) {
		c->bids[_current_company.base()] = price.base();
		InvalidateWindowClassesData(WindowClass::Contracts);
	}
	return CommandCost();
}

/** Road tiles at the edge of a town where a highway to another place may start, the closest to it first. */
static std::vector<TileIndex> GetTownExits(const Town *t, TileIndex toward)
{
	static constexpr size_t MAX_TILES = 1500; ///< Road tiles looked at.
	static constexpr size_t MAX_EXITS = 4; ///< Exits wanted.
	const TileIndex centre = GetTownRoad(t);
	if (centre == INVALID_TILE) return {};
	/* Close to the town, or the highway gets too short to count. */
	const uint reach = std::min(30U, DistanceManhattan(t->xy, toward) / 6);
	std::vector<TileIndex> roads{centre};
	std::set<TileIndex> seen{centre};
	for (size_t i = 0; i < roads.size() && roads.size() < MAX_TILES; i++) {
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			const TileIndex n = GetCarExit(roads[i], d);
			if (n != INVALID_TILE && DistanceManhattan(n, t->xy) <= reach && seen.insert(n).second) roads.push_back(n);
		}
	}
	std::ranges::stable_sort(roads, {}, [toward](TileIndex tile) { return DistanceManhattan(tile, toward); });
	std::vector<TileIndex> exits;
	for (TileIndex tile : roads) {
		if (exits.size() >= MAX_EXITS) break;
		if (!IsNormalRoadTile(tile) || GetDisallowedRoadDirections(tile).Any() || GetTileSlope(tile) != SLOPE_FLAT) continue;
		bool free = false;
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			const TileIndex n = TileAddByDiagDir(tile, d);
			free |= IsValidTile(n) && (IsTileType(n, TileType::Clear) || IsTileType(n, TileType::Trees));
		}
		if (!free || std::ranges::any_of(exits, [tile](TileIndex e) { return DistanceManhattan(e, tile) < 3; })) continue;
		exits.push_back(tile);
	}
	return exits;
}

/**
 * Build a whole highway from the edge of one town to the edge of another. For computer players.
 * @param flags Operation to perform.
 * @param from One town.
 * @param to The other town.
 * @param roadtype Type of the road.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildTownHighway(DoCommandFlags flags, TownID from, TownID to, RoadType roadtype)
{
	if (!Company::IsValidID(_current_company) || !ValParamRoadType(roadtype) || !RoadTypeIsRoad(roadtype)) return CMD_ERROR;
	const Town *a = Town::GetIfValid(from), *b = Town::GetIfValid(to);
	if (a == nullptr || b == nullptr || a == b) return CMD_ERROR;

	const std::vector<TileIndex> starts = GetTownExits(a, b->xy), ends = GetTownExits(b, a->xy);
	HighwayPlan plan;
	uint tries = 0;
	/* The best exits first. */
	for (size_t sum = 0; sum + 1 < starts.size() + ends.size() && plan.pieces.empty() && tries < 6; sum++) {
		for (size_t i = 0; i <= sum && plan.pieces.empty() && tries < 6; i++) {
			if (i >= starts.size() || sum - i >= ends.size()) continue;
			tries++;
			plan = FindHighway({starts[i], ends[sum - i]}, roadtype, TENDER_FAST_SEARCH);
		}
	}
	if (plan.pieces.empty()) return CommandCost(STR_ERROR_HIGHWAY_NONE);
	if (flags.Test(DoCommandFlag::Execute)) {
		if (plan.cost > GetAvailableMoney(_current_company)) return CommandCostWithParam(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, static_cast<uint64_t>(plan.cost.base()));
		if (BuildPieces(plan.pieces, true).built == 0) return CMD_ERROR;
	}
	return CommandCost(ExpensesType::Construction, plan.cost);
}

/**
 * Build the whole highway of a tender, from the edge of one town to the edge of the other. For computer players.
 * @param flags Operation to perform.
 * @param contract_id The number of the tender.
 * @param roadtype Type of the road.
 * @return The cost of this operation or an error.
 */
CommandCost CmdBuildTenderHighway(DoCommandFlags flags, uint32_t contract_id, RoadType roadtype)
{
	if (!Company::IsValidID(_current_company) || !ValParamRoadType(roadtype) || !RoadTypeIsRoad(roadtype)) return CMD_ERROR;
	const Contract *c = FindTender(contract_id);
	if (c == nullptr || c->kind != ContractKind::TownHighway) return CommandCost(STR_ERROR_TENDER_CLOSED);
	return CmdBuildTownHighway(flags, c->town, c->other_town, roadtype);
}
