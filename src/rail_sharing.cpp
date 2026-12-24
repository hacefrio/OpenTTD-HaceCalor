/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rail_sharing.cpp Open tracks: trains of other companies use them and pay a fee for each tile. */

#include "stdafx.h"
#include "rail_sharing.h"
#include "company_base.h"
#include "company_func.h"
#include "command_func.h"
#include "train.h"
#include "tile_map.h"
#include "station_map.h"
#include "station_base.h"
#include "road_toll.h"
#include "concessions.h"
#include "window_func.h"
#include "timer/timer_game_economy.h"
#include "core/backup_type.hpp"
#include "pathfinder/yapf/yapf_cache.h"

#include "safeguards.h"

/**
 * Whether any company opened its tracks, for a quick answer in the common case.
 * @return True if at least one company has open tracks.
 */
bool AnyOpenTracks()
{
	for (const Company *c : Company::Iterate()) {
		if (c->open_tracks) return true;
	}
	return false;
}

/**
 * Whether a company opened its tracks.
 * @param owner The owner of a track.
 * @return True when trains of other companies may use its tracks.
 */
bool OpenTracksOf(Owner owner)
{
	const Company *c = Company::GetIfValid(owner);
	return c != nullptr && c->open_tracks;
}

/**
 * Whether a tile is a platform of a common station, where trains of every company may stop.
 * @param tile The tile.
 * @return True for rail station tiles of common stations.
 */
bool IsCommonPlatform(TileIndex tile)
{
	return IsRailStationTile(tile) && Station::GetByTile(tile)->shared;
}

/**
 * Whether trains of a company may drive onto a tile with rail.
 * @param tile The tile.
 * @param company Owner of the train.
 * @return True for tracks of its own, open tracks and platforms of common stations.
 */
bool RailTileOpenTo(TileIndex tile, Owner company)
{
	return RailOwnersShare(GetTileOwner(tile), company) || IsCommonPlatform(tile);
}

/**
 * Whether two neighbouring tiles with rail belong to one network, so signals must see the trains on both.
 * @param a One tile.
 * @param b The other tile.
 * @return True when trains may pass from one to the other.
 */
bool RailTilesConnect(TileIndex a, TileIndex b)
{
	if (!IsValidTile(a) || !IsValidTile(b)) return false;
	return IsCommonPlatform(a) || IsCommonPlatform(b) || RailOwnersShare(GetTileOwner(a), GetTileOwner(b));
}

/**
 * Fee for one tile of track.
 * @param level Fee level, in tenths of the normal fee.
 * @return The fee.
 */
Money GetTrackFee(uint8_t level)
{
	return GetTollFee(level) / 4;
}

/**
 * A train drives onto a tile: if the track belongs to another company, the train pays for it.
 * @param front The front of the train.
 * @param tile The tile it drives onto.
 */
void ChargeTrackFee(Train *front, TileIndex tile)
{
	if (!AnyOpenTracks()) return;
	if (!IsTileType(tile, TileType::Railway) && !IsTileType(tile, TileType::Station) && !IsTileType(tile, TileType::TunnelBridge) && !IsTileType(tile, TileType::Road)) return;
	const Owner owner = GetTileOwner(tile);
	if (!RailOwnersShare(owner, front->owner) || owner == front->owner) return; // A platform of a common station has its own fee.
	Company *c = Company::GetIfValid(owner);
	if (c == nullptr || !Company::IsValidID(front->owner)) return;
	const Money fee = GetTrackFee(c->track_fee_level);
	if (fee <= 0) return;
	PayInfraFee(InfraKind::Track, front, owner, fee);
	c->track_fees_this_year += fee;
}

/** Once a month: a new year of track fees starts in January. */
void RailSharingMonthlyLoop()
{
	if (TimerGameEconomy::month != 0) return;
	for (Company *c : Company::Iterate()) {
		c->track_fees_last_year = c->track_fees_this_year;
		c->track_fees_this_year = 0;
	}
}

/**
 * Open the tracks of the company to trains of other companies, or close them, and set the fee for each tile.
 * @param flags Operation to perform.
 * @param open Whether the tracks are open.
 * @param fee_level Fee for each tile, in tenths of the normal fee.
 * @return The cost of this operation or an error.
 */
CommandCost CmdSetOpenTracks(DoCommandFlags flags, bool open, uint8_t fee_level)
{
	Company *c = Company::GetIfValid(_current_company);
	if (c == nullptr || fee_level > TRACK_FEE_MAX_LEVEL) return CMD_ERROR;
	if (flags.Test(DoCommandFlag::Execute)) {
		c->open_tracks = open;
		c->track_fee_level = fee_level;
		/* Which tracks connect changed: drop the cached paths of the pathfinder. */
		YapfNotifyTrackLayoutChange(INVALID_TILE, Track::Invalid);
		InvalidateWindowData(WindowClass::CompanyInfrastructure, c->index);
	}
	return CommandCost();
}
