/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_tunnel.cpp Implementation of ScriptTunnel. */

#include "../../stdafx.h"
#include "script_tunnel.hpp"
#include "script_rail.hpp"
#include "../script_instance.hpp"
#include "../../tunnel_map.h"
#include "../../landscape_cmd.h"
#include "../../road_cmd.h"
#include "../../tunnelbridge_cmd.h"
#include "../../rock_map.h"
#include "../../underground_economy.h"
#include "../../map_func.h"
#include "../../tile_map.h"
#include "../../road.h"
#include "script_road.hpp"

#include "../../safeguards.h"

/* static */ bool ScriptTunnel::IsTunnelTile(TileIndex tile)
{
	if (!::IsValidTile(tile)) return false;
	return ::IsTunnelTile(tile);
}

/* static */ TileIndex ScriptTunnel::GetOtherTunnelEnd(TileIndex tile)
{
	if (!::IsValidTile(tile)) return INVALID_TILE;

	/* If it's a tunnel already, take the easy way out! */
	if (IsTunnelTile(tile)) return ::GetOtherTunnelEnd(tile);

	auto [start_tileh, start_z] = ::GetTileSlopeZ(tile);
	DiagDirection direction = ::GetInclinedSlopeDirection(start_tileh);
	if (direction == DiagDirection::Invalid) return INVALID_TILE;

	TileIndexDiff delta = ::TileOffsByDiagDir(direction);
	int end_z;
	do {
		tile += delta;
		if (!::IsValidTile(tile)) return INVALID_TILE;

		std::tie(std::ignore, end_z) = ::GetTileSlopeZ(tile);
	} while (start_z != end_z);

	return tile;
}

/**
 * Helper function to connect a just built tunnel to nearby roads.
 * @param instance The script instance we have to built the road for.
 */
static void _DoCommandReturnBuildTunnel2(class ScriptInstance &instance)
{
	if (!ScriptTunnel::_BuildTunnelRoad2()) {
		ScriptInstance::DoCommandReturn(instance);
		return;
	}

	/* This can never happen, as in test-mode this callback is never executed,
	 *  and in execute-mode, the other callback is called. */
	NOT_REACHED();
}

/**
 * Helper function to connect a just built tunnel to nearby roads.
 * @param instance The script instance we have to built the road for.
 */
static void _DoCommandReturnBuildTunnel1(class ScriptInstance &instance)
{
	if (!ScriptTunnel::_BuildTunnelRoad1()) {
		ScriptInstance::DoCommandReturn(instance);
		return;
	}

	/* This can never happen, as in test-mode this callback is never executed,
	 *  and in execute-mode, the other callback is called. */
	NOT_REACHED();
}

/* static */ bool ScriptTunnel::BuildTunnel(ScriptVehicle::VehicleType vehicle_type, TileIndex start)
{
	EnforceDeityOrCompanyModeValid(false);
	EnforcePrecondition(false, ::IsValidTile(start));
	EnforcePrecondition(false, vehicle_type == ScriptVehicle::VT_RAIL || vehicle_type == ScriptVehicle::VT_ROAD);
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_RAIL || ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType()));
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_ROAD || ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType()));
	EnforcePrecondition(false, ScriptCompanyMode::IsValid() || vehicle_type == ScriptVehicle::VT_ROAD);

	if (vehicle_type == ScriptVehicle::VT_RAIL) {
		/* For rail we do nothing special */
		return ScriptObject::Command<Commands::BuildTunnel>::Do(start, TransportType::Rail, static_cast<::RailType>(ScriptRail::GetCurrentRailType()), INVALID_ROADTYPE);
	} else {
		ScriptObject::SetCallbackVariable(0, start.base());
		return ScriptObject::Command<Commands::BuildTunnel>::Do(&::_DoCommandReturnBuildTunnel1, start, TransportType::Road, INVALID_RAILTYPE, static_cast<::RoadType>(ScriptRoad::GetCurrentRoadType()));
	}
}

/* static */ bool ScriptTunnel::_BuildTunnelRoad1()
{
	EnforceDeityOrCompanyModeValid(false);

	/* Build the piece of road on the 'start' side of the tunnel */
	TileIndex end(ScriptObject::GetCallbackVariable(0));
	TileIndex start{ScriptTunnel::GetOtherTunnelEnd(end)};

	DiagDirection dir_1 = ::DiagdirBetweenTiles(end, start);
	DiagDirection dir_2 = ::ReverseDiagDir(dir_1);

	return ScriptObject::Command<Commands::BuildRoad>::Do(&::_DoCommandReturnBuildTunnel2, start + ::TileOffsByDiagDir(dir_1), ::DiagDirToRoadBits(dir_2), ScriptRoad::GetRoadType(), {}, TownID::Invalid());
}

/* static */ bool ScriptTunnel::_BuildTunnelRoad2()
{
	EnforceDeityOrCompanyModeValid(false);

	/* Build the piece of road on the 'end' side of the tunnel */
	TileIndex end(ScriptObject::GetCallbackVariable(0));
	TileIndex start{ScriptTunnel::GetOtherTunnelEnd(end)};

	DiagDirection dir_1 = ::DiagdirBetweenTiles(end, start);
	DiagDirection dir_2 = ::ReverseDiagDir(dir_1);

	return ScriptObject::Command<Commands::BuildRoad>::Do(end + ::TileOffsByDiagDir(dir_2), ::DiagDirToRoadBits(dir_1), ScriptRoad::GetRoadType(), {}, TownID::Invalid());
}

/* static */ bool ScriptTunnel::IsUndergroundTile(TileIndex tile)
{
	return ::IsValidTile(tile) && ::IsUndergroundTile(tile);
}

/* static */ SQInteger ScriptTunnel::GetHighestUndergroundLevel()
{
	return ::Map::TopLevel();
}

/* static */ SQInteger ScriptTunnel::GetLowestUndergroundLevel()
{
	return ::Map::BottomLevel();
}

/* static */ TileIndex ScriptTunnel::GetUndergroundTile(TileIndex tile, SQInteger level)
{
	if (!::IsValidTile(tile)) return INVALID_TILE;
	if (level > ::Map::TopLevel() || level < ::Map::BottomLevel()) return INVALID_TILE;
	return ::TileOnLayer(tile, ::GetLevelLayer(static_cast<int>(level)));
}

/* static */ TileIndex ScriptTunnel::GetSurfaceTile(TileIndex tile)
{
	if (!::IsValidTile(tile)) return INVALID_TILE;
	return ::TileOnLayer(tile, MAP_LAYER_SURFACE);
}

/* static */ SQInteger ScriptTunnel::GetTileLevel(TileIndex tile)
{
	if (!::IsValidTile(tile)) return 0;
	if (::IsUndergroundTile(tile)) return ::GetLayerLevel(::GetTileLayer(tile));
	return ::GetTileZ(tile);
}

/* static */ bool ScriptTunnel::CanBuildUnderground(TileIndex tile)
{
	if (!IsUndergroundTile(tile)) return false;
	if (::IsTileType(tile, TileType::Void)) return false;
	return ::CheckUndergroundSpace(tile).Succeeded();
}

/* static */ Money ScriptTunnel::GetExcavationCost(TileIndex tile)
{
	if (!IsUndergroundTile(tile)) return -1;
	return ::GetExcavationCost(tile);
}

/* static */ Money ScriptTunnel::GetMonthlyMaintenanceCost(TileIndex tile)
{
	if (!IsUndergroundTile(tile)) return 0;
	return ::GetUndergroundMaintenanceCost(tile);
}

/* static */ bool ScriptTunnel::BuildUndergroundRamp(ScriptVehicle::VehicleType vehicle_type, TileIndex start)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, ::IsValidTile(start));
	EnforcePrecondition(false, vehicle_type == ScriptVehicle::VT_RAIL || vehicle_type == ScriptVehicle::VT_ROAD);
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_RAIL || ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType()));
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_ROAD || ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType()));

	if (vehicle_type == ScriptVehicle::VT_RAIL) {
		return ScriptObject::Command<Commands::BuildLayerTunnel>::Do(start, static_cast<::RailType>(ScriptRail::GetCurrentRailType()), DiagDirection::Invalid);
	}
	return ScriptObject::Command<Commands::BuildLayerRoadTunnel>::Do(start, static_cast<::RoadType>(ScriptRoad::GetCurrentRoadType()), DiagDirection::Invalid);
}

/* static */ bool ScriptTunnel::BuildUndergroundRampUp(ScriptVehicle::VehicleType vehicle_type, TileIndex lower_tile)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsUndergroundTile(lower_tile));
	EnforcePrecondition(false, vehicle_type == ScriptVehicle::VT_RAIL || vehicle_type == ScriptVehicle::VT_ROAD);
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_RAIL || ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType()));
	EnforcePrecondition(false, vehicle_type != ScriptVehicle::VT_ROAD || ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType()));

	const bool rail = vehicle_type == ScriptVehicle::VT_RAIL;
	const ::RoadType road_type = static_cast<::RoadType>(ScriptRoad::GetCurrentRoadType());
	const RoadTramType rtt = (!rail && RoadTypeIsTram(road_type)) ? RoadTramType::Tram : RoadTramType::Road;
	TileIndex start;
	DiagDirection direction;
	CommandCost found = ::FindLayerRampUp(lower_tile, start, direction, rail ? TransportType::Rail : TransportType::Road, rtt);
	EnforcePreconditionCustomError(false, found.Succeeded(), ScriptError::ERR_SITE_UNSUITABLE);

	if (rail) return ScriptObject::Command<Commands::BuildLayerTunnel>::Do(start, static_cast<::RailType>(ScriptRail::GetCurrentRailType()), direction);
	return ScriptObject::Command<Commands::BuildLayerRoadTunnel>::Do(start, road_type, direction);
}

/* static */ bool ScriptTunnel::DigUnderground(TileIndex tile, TileIndex other_tile)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsUndergroundTile(tile) && IsUndergroundTile(other_tile));
	EnforcePrecondition(false, ::GetTileLayer(tile) == ::GetTileLayer(other_tile));

	return ScriptObject::Command<Commands::DigUnderground>::Do(tile, other_tile, false);
}

/* static */ bool ScriptTunnel::RemoveTunnel(TileIndex tile)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsTunnelTile(tile));

	return ScriptObject::Command<Commands::LandscapeClear>::Do(tile);
}
