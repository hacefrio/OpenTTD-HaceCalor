/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file build_plan.cpp The plan: rail and roads drawn as ghosts, for free, and built all at once later.
 *
 * While the plan mode is on, the rail and road the player builds with the usual tools goes into the plan
 * instead of being built. The plan is drawn as a ghost on the map and built with one button.
 */

#include "stdafx.h"
#include "build_plan.h"
#include "construction_hooks.h"
#include "undo.h"
#include "command_func.h"
#include "company_func.h"
#include "map_func.h"
#include "rail_cmd.h"
#include "road_cmd.h"
#include "road_func.h"
#include "viewport_func.h"
#include "window_func.h"
#include "misc/endian_buffer.hpp"

#include "company_base.h"

#include "safeguards.h"

std::map<TileIndex, PlanTile> _build_plan; ///< The planned rail and roads of every company.
bool _build_plan_mode = false; ///< Whether rail and roads of the player go into the plan.

std::vector<std::pair<TileIndex, Track>> GetRailDragPieces(TileIndex tile, TileIndex end_tile, Track track);

/**
 * The plan on a tile.
 * @param tile The tile.
 * @return The plan, or nullptr when nothing is planned there.
 */
const PlanTile *GetPlanTile(TileIndex tile)
{
	auto it = _build_plan.find(tile);
	return it == _build_plan.end() ? nullptr : &it->second;
}

/**
 * How many pieces a company has planned.
 * @param company The company.
 * @return Tracks and road tiles.
 */
uint GetBuildPlanPieces(CompanyID company)
{
	uint count = 0;
	for (const auto &[tile, p] : _build_plan) {
		if (p.company != company) continue;
		count += p.tracks.Count() + (p.road.Any() ? 1 : 0);
	}
	return count;
}

/** Turn the plan mode on or off. */
void SetBuildPlanMode(bool on)
{
	_build_plan_mode = on;
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
}

/** Plan a track. */
void AddPlanRail(CompanyID company, TileIndex tile, Track track, RailType railtype)
{
	if (tile >= Map::TotalSize()) return;
	PlanTile &p = _build_plan[tile];
	if (p.company != company) p = PlanTile{company};
	p.tracks.Set(track);
	p.railtype = railtype;
	MarkTileDirtyByTile(tile);
}

/** Plan road pieces. */
void AddPlanRoad(CompanyID company, TileIndex tile, RoadBits bits, RoadType roadtype)
{
	if (tile >= Map::TotalSize() || bits.None()) return;
	PlanTile &p = _build_plan[tile];
	if (p.company != company) p = PlanTile{company};
	p.road.Set(bits);
	p.roadtype = roadtype;
	MarkTileDirtyByTile(tile);
}

/**
 * In the plan mode: put the rail or road of a command of the player into the plan instead of building it.
 * @param cmd The command.
 * @param data Its arguments.
 * @return True when the command went into the plan and must not be built.
 */
bool PlanTakeCommand(Commands cmd, const CommandDataBuffer &data)
{
	const CompanyID company = _local_company;
	if (!Company::IsValidID(company)) return false;
	switch (cmd) {
		case Commands::BuildRailLong: {
			auto [end_tile, start_tile, railtype, track, auto_remove_signals, fail_on_obstacle] = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRailLong>::Args>(data);
			for (const auto &[tile, t] : GetRailDragPieces(start_tile, end_tile, track)) AddPlanRail(company, tile, t, railtype);
			break;
		}
		case Commands::BuildRail: {
			auto [tile, railtype, track, auto_remove_signals] = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRail>::Args>(data);
			AddPlanRail(company, tile, track, railtype);
			break;
		}
		case Commands::BuildRoadLong: {
			auto [end_tile, start_tile, rt, axis, drd, start_half, end_half, is_ai] = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRoadLong>::Args>(data);
			if (start_tile >= Map::TotalSize() || end_tile >= Map::TotalSize()) return true;
			const TileIndexDiff step = TileOffsByAxis(axis);
			TileIndex tile = std::min(start_tile, end_tile);
			const TileIndex last = std::max(start_tile, end_tile);
			for (uint i = 0; i < Map::Size() && tile <= last; i++, tile += step) {
				AddPlanRoad(company, tile, AxisToRoadBits(axis), rt);
			}
			break;
		}
		case Commands::BuildRoad: {
			auto [tile, pieces, rt, drd, town] = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRoad>::Args>(data);
			AddPlanRoad(company, tile, pieces, rt);
			break;
		}
		default: return false;
	}
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
	return true;
}

/** How a plan piece is built. */
enum class PlanMode : uint8_t {
	Test, ///< Only test it.
	Execute, ///< Build it at once, here (for tests of the game).
	Post, ///< Send it as a command of this player.
};

/** Test, build or send one command of the plan. */
template <Commands Tcmd, typename... Targs>
static CommandCost RunPlan(PlanMode mode, TileIndex tile, Targs... args)
{
	switch (mode) {
		case PlanMode::Test: return Command<Tcmd>::Do(DoCommandFlag::Auto, tile, args...);
		case PlanMode::Execute: return Command<Tcmd>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto}, tile, args...);
		case PlanMode::Post: return Command<Tcmd>::Post(tile, args...) ? CommandCost() : CMD_ERROR;
	}
	return CMD_ERROR;
}

/**
 * Go through the plan of a company and test or build it.
 * @param company The company.
 * @param mode Test, build or send.
 * @return What was built, or can be.
 */
static PlanBuildResult RunBuildPlan(CompanyID company, PlanMode mode)
{
	PlanBuildResult result;
	std::vector<TileIndex> tiles;
	for (const auto &[tile, p] : _build_plan) {
		if (p.company == company) tiles.push_back(tile);
	}

	/* Building sends commands of the player: they must not go into the plan again. */
	const bool plan_mode = _build_plan_mode;
	_build_plan_mode = false;
	UndoGroup undo_group;
	for (TileIndex tile : tiles) {
		auto it = _build_plan.find(tile);
		if (it == _build_plan.end()) continue;
		PlanTile &p = it->second;
		for (Track track : p.tracks) {
			const CommandCost ret = RunPlan<Commands::BuildRail>(mode, tile, p.railtype, track, false);
			if (ret.Succeeded()) {
				result.built++;
				result.cost += ret.GetCost();
				if (mode != PlanMode::Test) p.tracks.Reset(track);
			} else {
				result.failed++;
			}
		}
		if (p.road.Any()) {
			const CommandCost ret = RunPlan<Commands::BuildRoad>(mode, tile, p.road, p.roadtype, DisallowedRoadDirections{}, TownID::Invalid());
			if (ret.Succeeded()) {
				result.built++;
				result.cost += ret.GetCost();
				if (mode != PlanMode::Test) p.road = {};
			} else {
				result.failed++;
			}
		}
		if (p.tracks.None() && p.road.None()) _build_plan.erase(it);
		MarkTileDirtyByTile(tile);
	}
	_build_plan_mode = plan_mode;
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
	return result;
}

/**
 * What building the plan of a company would cost.
 * @param company The company.
 * @return The pieces that can and cannot be built, and the cost.
 */
PlanBuildResult EstimateBuildPlan(CompanyID company)
{
	return RunBuildPlan(company, PlanMode::Test);
}

/**
 * Build the plan of a company: what is built leaves the plan, what cannot be built stays in it.
 * @param company The company; for sending commands this must be the local company.
 * @param at_once Build here at once instead of sending commands; only for tests of the game.
 * @return What was built.
 */
PlanBuildResult BuildThePlan(CompanyID company, bool at_once)
{
	return RunBuildPlan(company, at_once ? PlanMode::Execute : PlanMode::Post);
}

/**
 * Throw away the plan of a company.
 * @param company The company.
 */
void ForgetBuildPlan(CompanyID company)
{
	for (auto it = _build_plan.begin(); it != _build_plan.end();) {
		if (it->second.company == company) {
			MarkTileDirtyByTile(it->first);
			it = _build_plan.erase(it);
		} else {
			++it;
		}
	}
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
}

/** Throw away every plan, for a new or loaded game. */
void ClearBuildPlan()
{
	_build_plan.clear();
	_build_plan_mode = false;
}
