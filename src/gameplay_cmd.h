/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gameplay_cmd.h Commands of undo, track wear, contracts, the gameplay options and the frequency of lines. */

#ifndef GAMEPLAY_CMD_H
#define GAMEPLAY_CMD_H

#include "command_type.h"
#include "order_type.h"
#include "gameplay.h"
#include "challenges.h"
#include "road_type.h"
#include "town_type.h"

CommandCost CmdUndoBuild(DoCommandFlags flags, uint8_t count);
CommandCost CmdRenewTrack(DoCommandFlags flags, TileIndex tile, TileIndex start_tile);
CommandCost CmdAcceptContract(DoCommandFlags flags, uint32_t contract_id);
CommandCost CmdBidTender(DoCommandFlags flags, uint32_t contract_id, Money price);
CommandCost CmdBuildTenderHighway(DoCommandFlags flags, uint32_t contract_id, RoadType roadtype);
CommandCost CmdBuildTownHighway(DoCommandFlags flags, TownID from, TownID to, RoadType roadtype);
CommandCost CmdStartChallenge(DoCommandFlags flags, ChallengeKind kind);
CommandCost CmdSetGameplayOptions(DoCommandFlags flags, GameplayOption option, uint16_t value);
CommandCost CmdRenewAllTrack(DoCommandFlags flags, uint8_t percent);
CommandCost CmdSetTrackRenewal(DoCommandFlags flags, bool enabled, uint8_t percent, Money budget);
CommandCost CmdAnnounceLine(DoCommandFlags flags, LineKind kind, uint16_t from, uint16_t to);
CommandCost CmdSetLineTargetInterval(DoCommandFlags flags, VehicleID veh, uint16_t days);
CommandCost CmdSetFare(DoCommandFlags flags, uint8_t target, uint16_t percent);
CommandCost CmdSetLineFare(DoCommandFlags flags, VehicleID veh, uint16_t percent);
CommandCost CmdSetStationFee(DoCommandFlags flags, StationID station_id, uint8_t level);
CommandCost CmdSetRoadStopReserved(DoCommandFlags flags, StationID station_id, TileIndex tile, uint8_t width, uint8_t height, bool reserved);
CommandCost CmdSetDepartures(DoCommandFlags flags, VehicleID veh, VehicleOrderID order_number, uint16_t interval, uint16_t offset);

DEF_CMD_TRAIT(Commands::UndoBuild, CmdUndoBuild, CommandFlag::NoTest, CommandType::LandscapeConstruction)
DEF_CMD_TRAIT(Commands::RenewTrack, CmdRenewTrack, {}, CommandType::LandscapeConstruction)
DEF_CMD_TRAIT(Commands::AcceptContract, CmdAcceptContract, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::BidTender, CmdBidTender, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::BuildTenderHighway, CmdBuildTenderHighway, CommandFlag::NoTest, CommandType::LandscapeConstruction)
DEF_CMD_TRAIT(Commands::BuildTownHighway, CmdBuildTownHighway, CommandFlag::NoTest, CommandType::LandscapeConstruction)
DEF_CMD_TRAIT(Commands::StartChallenge, CmdStartChallenge, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::SetGameplayOptions, CmdSetGameplayOptions, CommandFlag::Server, CommandType::ServerSetting)
DEF_CMD_TRAIT(Commands::SetLineTargetInterval, CmdSetLineTargetInterval, {}, CommandType::RouteManagement)
DEF_CMD_TRAIT(Commands::RenewAllTrack, CmdRenewAllTrack, {}, CommandType::LandscapeConstruction)
DEF_CMD_TRAIT(Commands::SetTrackRenewal, CmdSetTrackRenewal, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::AnnounceLine, CmdAnnounceLine, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::SetFare, CmdSetFare, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::SetLineFare, CmdSetLineFare, {}, CommandType::RouteManagement)
DEF_CMD_TRAIT(Commands::SetStationFee, CmdSetStationFee, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::SetRoadStopReserved, CmdSetRoadStopReserved, {}, CommandType::OtherManagement)
DEF_CMD_TRAIT(Commands::SetDepartures, CmdSetDepartures, {}, CommandType::RouteManagement)

#endif /* GAMEPLAY_CMD_H */
