/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file construction_hooks.h What the player builds goes past here: to undo it later, or to draw it in the plan instead. */

#ifndef CONSTRUCTION_HOOKS_H
#define CONSTRUCTION_HOOKS_H

#include "command_type.h"

/**
 * Can the building done by this command be undone?
 * @param cmd The command.
 * @return True for the commands that build rail, roads, signals, depots, stations, bridges and ramps.
 */
constexpr bool IsUndoableCommand(Commands cmd)
{
	switch (cmd) {
		case Commands::BuildRailLong:
		case Commands::BuildRail:
		case Commands::BuildRailDepot:
		case Commands::BuildSignal:
		case Commands::BuildSignalLong:
		case Commands::BuildRoadLong:
		case Commands::BuildRoad:
		case Commands::BuildRoadDepot:
		case Commands::BuildRailStation:
		case Commands::BuildRoadStop:
		case Commands::BuildBridge:
		case Commands::BuildTunnel:
		case Commands::BuildLayerTunnel:
		case Commands::BuildLayerRoadTunnel:
		case Commands::BuildAutoTunnel:
		case Commands::BuildAutoViaduct:
			return true;
		default:
			return false;
	}
}

/**
 * Can this command be drawn in the plan instead of being built?
 * @param cmd The command.
 * @return True for building rail, roads, stations, stops, depots, signals, bridges, tunnels and ramps.
 *         Demolishing an area is there too: it takes pieces out of the plan.
 */
constexpr bool IsPlannableCommand(Commands cmd)
{
	switch (cmd) {
		case Commands::BuildRailLong:
		case Commands::BuildRail:
		case Commands::BuildRoadLong:
		case Commands::BuildRoad:
		case Commands::BuildRailStation:
		case Commands::BuildRoadStop:
		case Commands::BuildRailDepot:
		case Commands::BuildRoadDepot:
		case Commands::BuildSignal:
		case Commands::BuildSignalLong:
		case Commands::BuildBridge:
		case Commands::BuildTunnel:
		case Commands::BuildLayerTunnel:
		case Commands::BuildLayerRoadTunnel:
		case Commands::BuildAutoTunnel:
		case Commands::BuildAutoViaduct:
		case Commands::ClearArea:
			return true;
		default:
			return false;
	}
}

extern bool _build_plan_mode;

void UndoBeforeCommand(Commands cmd, const CommandDataBuffer &args);
void UndoAfterCommand(Commands cmd, const CommandCost &result);
void NotePlayerBuild(Commands cmd, const CommandDataBuffer &args);
bool PlanTakeCommand(Commands cmd, const CommandDataBuffer &args);

#endif /* CONSTRUCTION_HOOKS_H */
