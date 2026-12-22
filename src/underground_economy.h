/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_economy.h Gameplay of the underground: deep stations, maintenance, leaks and towns asking for a metro. */

#ifndef UNDERGROUND_ECONOMY_H
#define UNDERGROUND_ECONOMY_H

#include "economy_type.h"
#include "station_type.h"
#include "tile_type.h"
#include "cargo_type.h"
#include "vehicle_type.h"
#include "company_type.h"
#include <set>

struct Station;

/** What a town thinks about a metro. */
enum class TownMetroState : uint8_t {
	None = 0, ///< The town has not asked for a metro.
	Requested = 1, ///< The town asked for a metro and pays a bonus to the first company that serves one.
	Opened = 2, ///< The town has its metro.
};

static constexpr uint TOWN_METRO_MIN_POPULATION = 1000; ///< Towns from this size on may ask for a metro.
static constexpr int STATION_DEPTH_PENALTY_PER_LEVEL = 4; ///< Station rating lost per level below the surface, for passengers.
static constexpr int STATION_DEPTH_PENALTY_MAX = 80; ///< Most station rating lost for depth.
static constexpr int ESCALATOR_PENALTY_DIVISOR = 4; ///< Escalators cut the depth penalty to this part.

int GetUndergroundDepth(TileIndex tile);
int GetStationDepth(const Station *st);
int GetStationDepthPenalty(const Station *st);
Money GetEscalatorCost(const Station *st);
Money GetUndergroundMaintenanceCost(TileIndex tile);
Owner GetUndergroundOwner(TileIndex tile);
void UndergroundMonthlyLoop();

static constexpr int TRANSFER_MAX_DISTANCE = 4; ///< Most tiles between two stations that a walkway can join.
const Station *FindTransferCandidate(const Station *st, bool same_level_too);
void AutoJoinTransferStation(Station *st);
uint WalkTransferCargo(Station *to, CargoType cargo, uint amount, Owner company);
void WalkwayDailyLoop();

static constexpr int VENT_RADIUS = 6; ///< Tiles around a ventilation shaft, on every level below, that get fresh air.
extern std::set<TileIndex> _vent_shafts; ///< Surface tiles with a ventilation shaft.
bool IsVentShaft(TileIndex tile);
bool IsVentilated(TileIndex tile);
bool NeedsVentilation(const Vehicle *front);
int LimitSpeedForVentilation(const Vehicle *front, TileIndex tile, int max_speed);
void InvalidateVentCoverage();
void RemoveVentShaft(TileIndex tile);
void DrawVentShaft(const struct TileInfo *ti);
Money GetVentShaftCost();

extern uint _underground_leak_count; ///< Water leaks since the game started; not saved, for the self-test.

#endif /* UNDERGROUND_ECONOMY_H */
