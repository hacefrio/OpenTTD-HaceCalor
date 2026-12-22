/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file build_ghost.cpp Preview, on the map, of what the tool in hand would build. */

#include "stdafx.h"
#include "build_ghost.h"
#include "map_func.h"
#include "tilearea_type.h"
#include "track_func.h"
#include "road_func.h"
#include "viewport_func.h"

#include "safeguards.h"

static BuildGhost _build_ghost; ///< The preview, by tile of the shown level.

/**
 * Add pieces to a preview, on the level that is shown: what goes on other levels is seen from above.
 * @param ghost The preview.
 * @param pieces The pieces.
 * @param ok For each piece whether it can be built.
 */
void AddGhostPieces(BuildGhost &ghost, const std::vector<PlacedPiece> &pieces, const std::vector<bool> &ok)
{
	auto add = [&](TileIndex tile, TrackBits tracks, bool solid, bool good) {
		if (tile == INVALID_TILE) return;
		GhostMark &m = ghost[TileOnLayer(tile, _view_layer)];
		m.tracks.Set(tracks);
		m.solid |= solid;
		m.ok &= good;
	};
	for (size_t i = 0; i < pieces.size(); i++) {
		const auto &[p, tile] = pieces[i];
		switch (p.kind) {
			case SectionPieceKind::Rail:
				add(tile, TrackBits{p.track}, false, ok[i]);
				break;
			case SectionPieceKind::Signal:
				add(tile, {}, false, ok[i]);
				break;
			case SectionPieceKind::Road: {
				TrackBits tracks{};
				if (p.road_bits.Any(ROAD_X)) tracks.Set(Track::X);
				if (p.road_bits.Any(ROAD_Y)) tracks.Set(Track::Y);
				add(tile, tracks, false, ok[i]);
				break;
			}
			case SectionPieceKind::Bridge: {
				const TrackBits tracks{DiagDirToDiagTrack(p.direction)};
				TileIndex t = TileOnLayer(tile, MAP_LAYER_SURFACE);
				for (uint n = 0; n <= p.length && IsValidTile(t); n++) {
					add(t, tracks, n == 0 || n == p.length, ok[i]);
					t = TileAddByDiagDir(t, p.direction);
				}
				break;
			}
			case SectionPieceKind::RailRamp:
			case SectionPieceKind::RoadRamp: {
				/* The other end is on the next tile, one level down. */
				const TrackBits tracks{DiagDirToDiagTrack(p.direction)};
				add(tile, tracks, true, ok[i]);
				add(TileAddByDiagDir(TileOnLayer(tile, MAP_LAYER_SURFACE), p.direction), tracks, true, ok[i]);
				break;
			}
			default:
				add(tile, p.direction == DiagDirection::Invalid ? TrackBits{} : TrackBits{DiagDirToDiagTrack(p.direction)}, true, ok[i]);
				break;
		}
	}
}

/** Repaint the tiles of the preview. */
static void MarkGhostDirty()
{
	for (const auto &[tile, mark] : _build_ghost) {
		if (tile < Map::TotalSize()) MarkTileDirtyByTile(tile);
	}
}

/**
 * Show another preview.
 * @param ghost The new preview.
 */
void SetBuildGhost(BuildGhost &&ghost)
{
	MarkGhostDirty();
	_build_ghost = std::move(ghost);
	MarkGhostDirty();
}

/** Show no preview. */
void ClearBuildGhost()
{
	if (_build_ghost.empty()) return;
	MarkGhostDirty();
	_build_ghost.clear();
}

/**
 * What the preview shows on a tile.
 * @param tile The tile, on the shown level.
 * @return The mark or nullptr.
 */
const GhostMark *GetBuildGhost(TileIndex tile)
{
	auto it = _build_ghost.find(tile);
	return it == _build_ghost.end() ? nullptr : &it->second;
}

/** Is there a preview? @return True when there is. */
bool HasBuildGhost()
{
	return !_build_ghost.empty();
}
