/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gameplay.h Contracts, random events, track wear, alerts and jams. */

#ifndef GAMEPLAY_H
#define GAMEPLAY_H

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
#include <map>
#include <vector>

/** What the gameplay features of a game do; changed with a command. */
struct GameplayOptions {
	bool events = true; ///< Random events: festivals, tourists, strikes and booms.
	bool track_wear = true; ///< Rail wears out with the trains passing, and trains slow down on it.
	bool alerts = true; ///< Smart alerts for the local company.
};

/** Which option #CmdSetGameplayOptions changes. */
enum class GameplayOption : uint8_t {
	Events, ///< #GameplayOptions::events.
	TrackWear, ///< #GameplayOptions::track_wear.
	Alerts, ///< #GameplayOptions::alerts.
	End, ///< End marker.
};

extern GameplayOptions _gameplay_options;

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
};

extern std::vector<Contract> _contracts;
extern uint32_t _next_contract_id;

static constexpr uint CONTRACT_MAX_OFFERS = 4; ///< Contracts offered at the same time.
static constexpr uint CONTRACT_MAX_PER_COMPANY = 3; ///< Contracts a company can have at the same time.
static constexpr int CONTRACT_DAYS = 365; ///< Days to do an accepted contract.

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

/* Alerts and jams. */

extern std::map<TileIndex, uint16_t> _jam_this_month;
extern std::map<TileIndex, uint16_t> _jam_last_month;
extern std::vector<VehicleID> _line_vehicles_to_sell;

uint GetJamDays(TileIndex tile);

/* Everything. */

void ClearGameplay();
void GameplayMonthlyLoop();
void ShowContractsWindow();

#endif /* GAMEPLAY_H */
