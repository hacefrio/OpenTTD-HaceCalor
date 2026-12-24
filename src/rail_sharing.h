/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rail_sharing.h Open tracks: trains of other companies use them and pay a fee for each tile. */

#ifndef RAIL_SHARING_H
#define RAIL_SHARING_H

#include "company_type.h"
#include "tile_type.h"
#include "economy_type.h"
#include "command_type.h"

struct Train;

static constexpr uint8_t TRACK_FEE_MAX_LEVEL = 100; ///< Highest fee: ten times the normal fee.

bool AnyOpenTracks();
bool OpenTracksOf(Owner owner);

/**
 * Whether tracks of two owners form one network: the same owner, or one of them opened its tracks.
 * Trains may drive from the tracks of one onto the tracks of the other, and signals see the trains of both.
 * @param a Owner of one track.
 * @param b Owner of the other track, or of the train.
 * @return True when they are shared.
 */
inline bool RailOwnersShare(Owner a, Owner b)
{
	if (a == b) return true;
	if (!AnyOpenTracks()) return false;
	return OpenTracksOf(a) || OpenTracksOf(b);
}

bool IsCommonPlatform(TileIndex tile);
bool RailTileOpenTo(TileIndex tile, Owner company);
bool RailTilesConnect(TileIndex a, TileIndex b);
Money GetTrackFee(uint8_t level);
void ChargeTrackFee(Train *front, TileIndex tile);
void RailSharingMonthlyLoop();

CommandCost CmdSetOpenTracks(DoCommandFlags flags, bool open, uint8_t fee_level);
DEF_CMD_TRAIT(Commands::SetOpenTracks, CmdSetOpenTracks, {}, CommandType::CompanySetting)

#endif /* RAIL_SHARING_H */
