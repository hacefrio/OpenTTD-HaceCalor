/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gameplay.h Contracts, random events, track wear, alerts and jams. */

#ifndef GAMEPLAY_H
#define GAMEPLAY_H

#include "line_kind_type.h"
#include "strings_type.h"
#include "tile_type.h"
#include "town_type.h"
#include "industry_type.h"
#include "cargo_type.h"
#include "company_type.h"
#include "station_type.h"
#include "vehicle_type.h"
#include "order_type.h"
#include "economy_type.h"
#include "timer/timer_game_economy.h"
#include <array>
#include <map>
#include <string>
#include <vector>

/** Who may join another road to the middle of a road of a company, which makes a junction. */
enum class RoadJoining : uint8_t {
	Nobody, ///< Only the company itself.
	Companies, ///< Companies, but no towns.
	Everybody, ///< Companies and towns.
	End, ///< End marker.
};

/** What the gameplay features of a game do; changed with a command. */
struct GameplayOptions {
	bool events = true; ///< Random events: festivals, tourists, strikes and booms.
	bool track_wear = true; ///< Rail wears out with the trains passing, and trains slow down on it.
	bool alerts = true; ///< Smart alerts for the local company.
	bool town_stops = true; ///< Towns build common stops, that every company may use.
	uint16_t rival_road_vehicles = 0; ///< Buses and lorries every computer player may have at most; 0 for only the limit of the game.
	RoadJoining road_joining = RoadJoining::Companies; ///< Who may make junctions on the roads of companies.
	bool town_growth = true; ///< Towns grow with the quality of their transport, and have ranks and tall buildings.
};

/** Which option #CmdSetGameplayOptions changes. */
enum class GameplayOption : uint8_t {
	Events, ///< #GameplayOptions::events.
	TrackWear, ///< #GameplayOptions::track_wear.
	Alerts, ///< #GameplayOptions::alerts.
	TownStops, ///< #GameplayOptions::town_stops.
	RivalRoadVehicles, ///< #GameplayOptions::rival_road_vehicles.
	RoadJoining, ///< #GameplayOptions::road_joining.
	YearLength, ///< Minutes of a calendar year, 0 stops the calendar; the accounts keep their pace.
	TownGrowth, ///< #GameplayOptions::town_growth.
	End, ///< End marker.
};

extern GameplayOptions _gameplay_options;

TimerGameEconomy::Date GetShownDate(TimerGameEconomy::Date date);

/* Random events. */

/** Kinds of random events. */
enum class GameEventKind : uint8_t {
	Festival, ///< A town makes twice the passengers and mail.
	Tourists, ///< Tourists come to a town: half more passengers.
	Strike, ///< An industry produces nothing.
	Boom, ///< An industry produces twice as much.
	End, ///< End marker.
};

/** A random event going on. */
struct GameEvent {
	GameEventKind kind = GameEventKind::Festival; ///< What happens.
	TownID town = TownID::Invalid(); ///< The town of a festival or tourists.
	IndustryID industry = IndustryID::Invalid(); ///< The industry of a strike or boom.
	TimerGameEconomy::Date start{}; ///< When it started.
	TimerGameEconomy::Date end{}; ///< When it ends.
};

extern std::vector<GameEvent> _game_events;

uint GetTownEventPercent(TownID town);
uint GetIndustryEventPercent(IndustryID industry);

/* Contracts. */

/** Kinds of contracts. */
enum class ContractKind : uint8_t {
	TownDelivery, ///< Deliver an amount of a cargo at the stations of a town.
	IndustrySupply, ///< Deliver an amount of a cargo to an industry.
	TownHighway, ///< Tender: build a highway from one town to another.
	TownRail, ///< Tender: run passenger trains between two towns.
	End, ///< End marker.
};

/** A contract offered by a town or industry, or accepted by a company. */
struct Contract {
	uint32_t id = 0; ///< Number of the contract.
	ContractKind kind = ContractKind::TownDelivery; ///< What has to be done.
	TownID town = TownID::Invalid(); ///< The town that offers it; for an industry the town of the industry.
	IndustryID industry = IndustryID::Invalid(); ///< The industry to supply.
	CargoType cargo = INVALID_CARGO; ///< The cargo to deliver.
	uint32_t goal = 0; ///< Amount to deliver.
	uint32_t progress = 0; ///< Amount delivered since it was accepted.
	Money reward = 0; ///< Money paid when it is done.
	CompanyID company = CompanyID::Invalid(); ///< Who accepted it; invalid while it is offered.
	TimerGameEconomy::Date offer_end{}; ///< When the offer ends, if nobody accepted it.
	TimerGameEconomy::Date deadline{}; ///< When it has to be done, once accepted.
	bool warned = false; ///< The company was warned that time runs out.
	TownID other_town = TownID::Invalid(); ///< The second town of a tender.
	std::array<int64_t, MAX_COMPANIES> bids{}; ///< What each company asks for a tender; 0 for no bid. Only the company knows its own.

	/** Is it given to the cheapest bid, and not to the first company that accepts it? Then the reward is the most that is paid, until a company won it. */
	bool IsTender() const { return this->kind == ContractKind::TownHighway || this->kind == ContractKind::TownRail; }
};

extern std::vector<Contract> _contracts;
extern uint32_t _next_contract_id;

static constexpr uint CONTRACT_MAX_OFFERS = 4; ///< Contracts offered at the same time.
static constexpr uint CONTRACT_MAX_PER_COMPANY = 3; ///< Contracts a company can have at the same time.
static constexpr int CONTRACT_DAYS = 365; ///< Days to do an accepted contract.

static constexpr uint TENDER_MAX_OPEN = 2; ///< Tenders open at the same time.
static constexpr uint TENDER_MAX_ACTIVE = 6; ///< Tenders open or being built at the same time.
static constexpr uint TENDER_MAX_PER_COMPANY = 2; ///< Tenders a company can build at the same time.
static constexpr int TENDER_ADVANCE = 25; ///< Percent of its price a company gets when it wins.
static constexpr int TENDER_FINE = 10; ///< Percent of its price a company pays, besides giving back the advance, when it is not ready in time.

void UpdateTenders();
bool OfferTender(ContractKind kind, TownID from, TownID to);
void ResolveTender(Contract &c);
uint GetTenderProgress(const Contract &c);

void NoteContractTownDelivery(CompanyID company, CargoType cargo, StationID station, uint amount);
void NoteContractIndustryDelivery(CompanyID company, IndustryID industry, CargoType cargo, uint amount);
std::string GetContractText(const Contract &c);

/* Track wear. */

static constexpr uint16_t TRACK_WEAR_WORN = 2500; ///< Trains passed when the rail is worn: trains go 3/4 of their speed.
static constexpr uint16_t TRACK_WEAR_VERY_WORN = 5000; ///< Trains passed when the rail is very worn: trains go half their speed.

extern std::map<TileIndex, uint16_t> _track_wear;

void NoteTrackPass(TileIndex tile);
uint GetTrackWearSpeedPercent(TileIndex tile);
uint GetTrackWearPercent(TileIndex tile);
uint CountWornTracks(CompanyID company, TileIndex *worst = nullptr);

/** Automatic renewal of the worn rail of a company. */
struct TrackRenewal {
	bool enabled = false; ///< Whether rail is renewed by itself each month.
	uint8_t percent = 45; ///< Renew rail this worn; see #GetTrackWearPercent. Trains slow down from 50.
	Money budget = 50000; ///< Most money spent in a month.
	Money spent_last_month = 0; ///< Money spent the last time.
	uint32_t renewed_last_month = 0; ///< Tiles renewed the last time.
};

/** The wear of all rail of a company. */
struct TrackWearSummary {
	uint tiles = 0; ///< Tiles with any wear.
	uint due = 0; ///< Tiles worn enough to be renewed.
	uint worn = 0; ///< Tiles where trains slow down.
	uint very_worn = 0; ///< Tiles where trains go at half speed.
	Money due_cost = 0; ///< Cost to renew the tiles that are due.
	TileIndex worst = INVALID_TILE; ///< The most worn tile.
};

static constexpr uint8_t TRACK_RENEWAL_MIN_PERCENT = 10; ///< Rail less worn than this is not renewed by itself.
static constexpr uint8_t TRACK_RENEWAL_MAX_PERCENT = 100; ///< Rail this worn is always renewed.

extern std::map<CompanyID, TrackRenewal> _track_renewal;

TrackRenewal GetTrackRenewal(CompanyID company);
TrackWearSummary GetTrackWearSummary(CompanyID company, uint8_t percent);

/* Alerts and jams. */

extern std::map<TileIndex, uint16_t> _jam_this_month;
extern std::map<TileIndex, uint16_t> _jam_last_month;
extern std::vector<VehicleID> _line_vehicles_to_sell;

uint GetJamDays(TileIndex tile);

/** Kinds of problems in the list of alerts, the worst first. */
enum class ProblemKind : uint8_t {
	Crashed, ///< A crashed vehicle on the map.
	Stopped, ///< A vehicle that has not moved for a while.
	Lost, ///< A vehicle that does not find its way.
	Contract, ///< A contract running out of time.
	StationFull, ///< A station where cargo piles up.
	LineLosing, ///< A line losing money.
	TrackWorn, ///< Worn rail where trains go slower.
	NoOrders, ///< A vehicle without useful orders.
	OldVehicles, ///< Vehicles past their age.
	End, ///< End marker.
};

/** One current problem of a company. */
struct Problem {
	ProblemKind kind = ProblemKind::End; ///< What is wrong.
	uint32_t subject = 0; ///< The vehicle, station, line or contract, to recognise it later.
	VehicleID vehicle = VehicleID::Invalid(); ///< Vehicle to show, if any.
	StationID station = StationID::Invalid(); ///< Station to show, if any.
	TileIndex tile = INVALID_TILE; ///< Where it is.
	std::string text; ///< What to tell the player.
};

std::vector<Problem> CollectProblems(CompanyID company);
void ClearIgnoredProblems();
void ShowAlertsWindow();
void ShowTrackMaintenanceWindow();

/* Everything. */

void ClearGameplay();
void GameplayMonthlyLoop();
void ShowContractsWindow();
void ShowModOptionsWindow();
void ShowRivalsWindow();
void ShowConnectionsWindow(CompanyID company);
StringID StartRival(uint character, uint difficulty);
std::pair<uint, std::string_view> FindRivalName(std::string_view name);
std::string_view GetRivalScriptName(uint character);


#endif /* GAMEPLAY_H */
