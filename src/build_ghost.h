/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file build_ghost.h Preview, on the map, of what the tool in hand would build. */

#ifndef BUILD_GHOST_H
#define BUILD_GHOST_H

#include "tile_type.h"
#include "track_type.h"
#include "section_copy.h"
#include <map>

/** What the preview shows on one tile. */
struct GhostMark {
	TrackBits tracks{}; ///< Rail or road that runs over it; roads are shown with the straight shapes.
	bool solid = false; ///< Something that takes the whole tile.
	bool ok = true; ///< Whether it can be built.
};

using BuildGhost = std::map<TileIndex, GhostMark>;

void AddGhostPieces(BuildGhost &ghost, const std::vector<PlacedPiece> &pieces, const std::vector<bool> &ok);
void SetBuildGhost(BuildGhost &&ghost);
void ClearBuildGhost();
const GhostMark *GetBuildGhost(TileIndex tile);
bool HasBuildGhost();

#endif /* BUILD_GHOST_H */
