/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file build_plan.h The plan: rail and roads drawn as ghosts, for free, and built all at once later. */

#ifndef BUILD_PLAN_H
#define BUILD_PLAN_H

#include "tile_type.h"
#include "rail_type.h"
#include "road_type.h"
#include "track_type.h"
#include "company_type.h"
#include "economy_type.h"
#include "direction_type.h"
#include "command_type.h"
#include <map>
#include <vector>

/** What is planned on one tile. */
struct PlanTile {
	CompanyID company = CompanyID::Invalid(); ///< Whose plan it is.
	TrackBits tracks{}; ///< Planned rail.
	RailType railtype = INVALID_RAILTYPE; ///< Rail type of the planned rail.
	RoadBits road{}; ///< Planned road or tram pieces.
	RoadType roadtype = INVALID_ROADTYPE; ///< Road type of the planned pieces.
};

/**
 * Kinds of planned constructions other than rail and roads.
 * They are built in this order, after the rail and roads; the numbers are in savegames.
 */
enum class PlanObjectKind : uint8_t {
	Bridge = 0, ///< A rail or road bridge.
	Tunnel = 1, ///< A normal tunnel through a hill.
	RailRamp = 2, ///< A rail ramp to another level.
	RoadRamp = 3, ///< A road or tram ramp to another level.
	AutoTunnel = 4, ///< An automatic tunnel.
	AutoViaduct = 5, ///< An automatic viaduct.
	RailStation = 6, ///< A rail station.
	RoadStop = 7, ///< Bus or lorry stops.
	RailDepot = 8, ///< A rail depot.
	RoadDepot = 9, ///< A road depot.
	Signal = 10, ///< A signal on one tile.
	SignalLong = 11, ///< Signals along a dragged line.
	End, ///< End marker.
};

/** A planned construction: the command that builds it. */
struct PlanObject {
	CompanyID company = CompanyID::Invalid(); ///< Whose plan it is.
	PlanObjectKind kind = PlanObjectKind::End; ///< What it is.
	CommandDataBuffer args; ///< Arguments of the command that builds it.

	bool operator==(const PlanObject &) const = default;
};

/** How a planned construction shows on one tile. */
struct PlanMark {
	CompanyID company = CompanyID::Invalid(); ///< Whose plan it is.
	PlanObjectKind kind = PlanObjectKind::End; ///< What it is.
	TrackBits tracks{}; ///< Which way it runs.
	bool solid = false; ///< It stands on this tile; not so for the middle of a bridge or tunnel.
	bool road = false; ///< For roads and not for rail.
	bool lorry = false; ///< A lorry stop and not a bus stop.
};

/** What building the plan does or would do. */
struct PlanBuildResult {
	uint built = 0; ///< Pieces built (or that can be built).
	uint failed = 0; ///< Pieces that could not be built.
	Money cost = 0; ///< Cost of the pieces that can be built.
};

extern std::map<TileIndex, PlanTile> _build_plan;
extern std::vector<PlanObject> _build_plan_objects;

const PlanTile *GetPlanTile(TileIndex tile);
uint GetBuildPlanPieces(CompanyID company);
void SetBuildPlanMode(bool on);
PlanBuildResult EstimateBuildPlan(CompanyID company);
/**
 * In a network game the server drops a player who sends many commands at once (#NetworkErrorCode::TooManyCommands),
 * and a signal cannot be sent before the server built its rail. So the plan and pasted sections go a few pieces at a
 * time, and what cannot be built yet is tried again.
 */
static constexpr uint PACED_BUILD_PIECES = 5; ///< Commands sent each time.
static constexpr uint PACED_BUILD_INTERVAL = 200; ///< Milliseconds between two times.
static constexpr uint PACED_BUILD_TRIES = 25; ///< Times without anything to send before giving up.

bool IsPlanBeingSent();
PlanBuildResult BuildThePlan(CompanyID company, bool at_once = false);
void ForgetBuildPlan(CompanyID company);
void ClearBuildPlan();
void AddPlanRail(CompanyID company, TileIndex tile, Track track, RailType railtype);
void AddPlanRoad(CompanyID company, TileIndex tile, RoadBits bits, RoadType roadtype);
const std::vector<PlanMark> *GetPlanMarks(TileIndex tile);
bool HasBuildPlan();
TrackBits GetPlannedTracks(CompanyID company, TileIndex tile);
DiagDirection FindPlannedRampDirection(CompanyID company, TileIndex tile, bool road, RoadType *roadtype = nullptr);
uint ErasePlanArea(CompanyID company, TileIndex a, TileIndex b);
void PlanObjectsChanged();

#endif /* BUILD_PLAN_H */
