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
#include <map>

/** What is planned on one tile. */
struct PlanTile {
	CompanyID company = CompanyID::Invalid(); ///< Whose plan it is.
	TrackBits tracks{}; ///< Planned rail.
	RailType railtype = INVALID_RAILTYPE; ///< Rail type of the planned rail.
	RoadBits road{}; ///< Planned road or tram pieces.
	RoadType roadtype = INVALID_ROADTYPE; ///< Road type of the planned pieces.
};

/** What building the plan does or would do. */
struct PlanBuildResult {
	uint built = 0; ///< Pieces built (or that can be built).
	uint failed = 0; ///< Pieces that could not be built.
	Money cost = 0; ///< Cost of the pieces that can be built.
};

extern std::map<TileIndex, PlanTile> _build_plan;

const PlanTile *GetPlanTile(TileIndex tile);
uint GetBuildPlanPieces(CompanyID company);
void SetBuildPlanMode(bool on);
PlanBuildResult EstimateBuildPlan(CompanyID company);
PlanBuildResult BuildThePlan(CompanyID company, bool at_once = false);
void ForgetBuildPlan(CompanyID company);
void ClearBuildPlan();
void AddPlanRail(CompanyID company, TileIndex tile, Track track, RailType railtype);
void AddPlanRoad(CompanyID company, TileIndex tile, RoadBits bits, RoadType roadtype);

#endif /* BUILD_PLAN_H */
