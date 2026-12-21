/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file section_copy.cpp Copy a piece of rail, road, signals and ramps, and build it again somewhere else or on another level. */

#include "stdafx.h"
#include "section_copy.h"
#include "map_func.h"
#include "rail_map.h"
#include "road_map.h"
#include "tunnel_map.h"
#include "tunnelbridge_map.h"
#include "signal_func.h"
#include "track_func.h"
#include "command_func.h"
#include "rail_cmd.h"
#include "road_cmd.h"
#include "tunnelbridge_cmd.h"
#include "company_func.h"
#include "town_type.h"

#include "safeguards.h"

SectionClipboard _section_clipboard; ///< The section copied last, of this player only.

/**
 * Copy the rail, signals, depots, roads and ramps in a rectangle of one level.
 * Stations, bridges, buildings and other things are left out.
 * @param corner1 One corner, on the level to copy.
 * @param corner2 The opposite corner, on any level: only its position counts.
 * @return The copied section; empty when there was nothing to copy.
 */
SectionClipboard CopySection(TileIndex corner1, TileIndex corner2)
{
	SectionClipboard clip;
	const uint layer = GetTileLayer(corner1);
	const TileIndex s1 = TileOnLayer(corner1, MAP_LAYER_SURFACE);
	const TileIndex s2 = TileOnLayer(corner2, MAP_LAYER_SURFACE);
	const uint x0 = std::min(TileX(s1), TileX(s2));
	const uint y0 = std::min(TileY(s1), TileY(s2));
	const uint x1 = std::max(TileX(s1), TileX(s2));
	const uint y1 = std::max(TileY(s1), TileY(s2));
	clip.width = static_cast<uint16_t>(x1 - x0 + 1);
	clip.height = static_cast<uint16_t>(y1 - y0 + 1);

	/* Build order: depots and ramps first, then rail and roads, the signals last on their rail. */
	std::vector<SectionPiece> first, middle, last;
	for (uint y = y0; y <= y1; y++) {
		for (uint x = x0; x <= x1; x++) {
			const TileIndex t = TileOnLayer(TileXY(x, y), layer);
			if (layer != MAP_LAYER_SURFACE && !Map::IsStored(t)) continue;
			SectionPiece p;
			p.dx = static_cast<uint16_t>(x - x0);
			p.dy = static_cast<uint16_t>(y - y0);

			switch (GetTileType(t)) {
				case TileType::Railway:
					p.railtype = GetRailType(t);
					if (IsRailDepot(t)) {
						p.kind = SectionPieceKind::RailDepot;
						p.direction = GetRailDepotDirection(t);
						first.push_back(p);
						break;
					}
					for (Track track : GetTrackBits(t)) {
						p.kind = SectionPieceKind::Rail;
						p.track = track;
						middle.push_back(p);
						if (HasSignals(t) && HasSignalOnTrack(t, track)) {
							SectionPiece s = p;
							s.kind = SectionPieceKind::Signal;
							s.signal_type = GetSignalType(t, track);
							s.signal_variant = GetSignalVariant(t, track);
							s.signals = static_cast<uint8_t>(GetPresentSignals(t) & SignalOnTrack(track));
							last.push_back(s);
						}
					}
					break;

				case TileType::Road:
					if (IsRoadDepot(t)) {
						p.kind = SectionPieceKind::RoadDepot;
						p.direction = GetRoadDepotDirection(t);
						p.roadtype = GetRoadType(t, HasRoadTypeRoad(t) ? RoadTramType::Road : RoadTramType::Tram);
						first.push_back(p);
						break;
					}
					if (IsLevelCrossing(t)) {
						/* The rail across, then the road over it makes the crossing again. */
						SectionPiece r = p;
						r.kind = SectionPieceKind::Rail;
						r.railtype = GetRailType(t);
						r.track = GetCrossingRailTrack(t);
						middle.push_back(r);
					}
					for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
						const RoadType rt = GetRoadType(t, rtt);
						if (rt == INVALID_ROADTYPE) continue;
						p.kind = SectionPieceKind::Road;
						p.roadtype = rt;
						p.road_bits = GetRoadBits(t, rtt);
						if (p.road_bits.Any()) middle.push_back(p);
					}
					break;

				case TileType::TunnelBridge:
					/* Ramps between levels, from their upper end; the lower end comes with it. */
					if (!IsTunnel(t) || !IsLayerTunnel(t) || IsLayerTunnelLowerEnd(t)) break;
					p.direction = GetTunnelBridgeDirection(t);
					if (GetTunnelBridgeTransportType(t) == TransportType::Rail) {
						p.kind = SectionPieceKind::RailRamp;
						p.railtype = GetRailType(t);
					} else {
						p.kind = SectionPieceKind::RoadRamp;
						p.roadtype = GetRoadType(t, HasRoadTypeRoad(t) ? RoadTramType::Road : RoadTramType::Tram);
					}
					first.push_back(p);
					break;

				default: break;
			}
		}
	}
	clip.pieces = std::move(first);
	clip.pieces.insert(clip.pieces.end(), middle.begin(), middle.end());
	clip.pieces.insert(clip.pieces.end(), last.begin(), last.end());
	return clip;
}

/** A tile edge after turning the section a quarter: north-east becomes north-west, and so on. */
static DiagDirection RotateDiagDir(DiagDirection d)
{
	if (d == DiagDirection::Invalid) return d;
	return static_cast<DiagDirection>((to_underlying(d) + 3) % 4);
}

/** A track after turning the section a quarter: each end goes to the turned edge. */
static Track RotateTrack(Track track)
{
	switch (track) {
		case Track::X: return Track::Y;
		case Track::Y: return Track::X;
		case Track::Upper: return Track::Left;
		case Track::Left: return Track::Lower;
		case Track::Lower: return Track::Right;
		case Track::Right: return Track::Upper;
		default: return track;
	}
}

/** Road pieces after turning the section a quarter. */
static RoadBits RotateRoadBits(RoadBits bits)
{
	RoadBits result{};
	for (uint i = 0; i < 4; i++) {
		if (bits.Test(static_cast<RoadBit>(i))) result.Set(static_cast<RoadBit>((i + 1) % 4));
	}
	return result;
}

/**
 * Turn a copied section a quarter, so it can be pasted turned.
 * Each turn sends north-east to north-west; four turns give the section back as it was.
 * @param clip The section to turn.
 */
void RotateSection(SectionClipboard &clip)
{
	const uint16_t old_height = clip.height;
	for (SectionPiece &p : clip.pieces) {
		const uint16_t dx = p.dx;
		p.dx = static_cast<uint16_t>(old_height - 1 - p.dy);
		p.dy = dx;
		p.direction = RotateDiagDir(p.direction);
		p.road_bits = RotateRoadBits(p.road_bits);
		if (p.track == Track::Invalid) continue;
		const Track turned = RotateTrack(p.track);
		if (p.kind == SectionPieceKind::Signal) {
			/* Each signal faces one way along its track: turn that way too. */
			uint8_t signals = 0;
			for (Trackdir td : {TrackToTrackdir(p.track), ReverseTrackdir(TrackToTrackdir(p.track))}) {
				if ((p.signals & SignalAlongTrackdir(td)) == 0) continue;
				signals |= SignalAlongTrackdir(TrackExitdirToTrackdir(turned, RotateDiagDir(TrackdirToExitdir(td))));
			}
			p.signals = signals;
		}
		p.track = turned;
	}
	std::swap(clip.width, clip.height);
}

/**
 * Where a piece goes when the section is pasted with its north corner at \a north.
 * @return The tile, or INVALID_TILE when it would be outside the map.
 */
static TileIndex PieceTile(const SectionPiece &p, TileIndex north)
{
	const TileIndex surface = TileOnLayer(north, MAP_LAYER_SURFACE);
	const uint x = TileX(surface) + p.dx;
	const uint y = TileY(surface) + p.dy;
	if (x == 0 || y == 0 || x >= Map::MaxX() || y >= Map::MaxY()) return INVALID_TILE;
	return TileOnLayer(TileXY(x, y), GetTileLayer(north));
}

/** How a piece is built. */
enum class PieceMode : uint8_t {
	Test, ///< Only test it.
	Execute, ///< Build it at once, here (for tests of the game).
	Post, ///< Send it as a command of this player.
};

/**
 * Test, build or send one command for a piece.
 * @return For a test or build the cost or error; when sent whether it was sent and, without network, succeeded.
 */
template <Commands Tcmd, typename... Targs>
static CommandCost RunPiece(PieceMode mode, TileIndex tile, Targs... args)
{
	switch (mode) {
		case PieceMode::Test: return Command<Tcmd>::Do(DoCommandFlag::Auto, tile, args...);
		case PieceMode::Execute: return Command<Tcmd>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto}, tile, args...);
		case PieceMode::Post: return Command<Tcmd>::Post(tile, args...) ? CommandCost() : CMD_ERROR;
	}
	return CMD_ERROR;
}

/**
 * Test or build one piece.
 * @param p The piece.
 * @param tile Where it goes.
 * @param mode Test, build or send.
 * @return The cost or error.
 */
static CommandCost DoPiece(const SectionPiece &p, TileIndex tile, PieceMode mode)
{
	switch (p.kind) {
		case SectionPieceKind::Rail: return RunPiece<Commands::BuildRail>(mode, tile, p.railtype, p.track, false);
		case SectionPieceKind::Signal: return RunPiece<Commands::BuildSignal>(mode, tile, p.track, p.signal_type, p.signal_variant, false, false, false, p.signal_type, p.signal_type, static_cast<uint8_t>(0), p.signals);
		case SectionPieceKind::RailDepot: return RunPiece<Commands::BuildRailDepot>(mode, tile, p.railtype, p.direction);
		case SectionPieceKind::Road: return RunPiece<Commands::BuildRoad>(mode, tile, p.road_bits, p.roadtype, DisallowedRoadDirections{}, TownID::Invalid());
		case SectionPieceKind::RoadDepot: return RunPiece<Commands::BuildRoadDepot>(mode, tile, p.roadtype, p.direction);
		case SectionPieceKind::RailRamp: return RunPiece<Commands::BuildLayerTunnel>(mode, tile, p.railtype, p.direction);
		case SectionPieceKind::RoadRamp: return RunPiece<Commands::BuildLayerRoadTunnel>(mode, tile, p.roadtype, p.direction);
	}
	return CMD_ERROR;
}

/**
 * What pasting a section would cost, without building anything.
 * Signals need their rail first: they count as buildable when their rail is.
 * @param clip The section.
 * @param north Where its north corner would go, on the level to build on.
 * @return Pieces that can and cannot be built, and the cost.
 */
SectionPasteResult EstimatePasteSection(const SectionClipboard &clip, TileIndex north)
{
	SectionPasteResult result;
	std::vector<std::pair<uint16_t, uint16_t>> rail_ok; // Tiles where a rail piece can be built.
	for (const SectionPiece &p : clip.pieces) {
		const TileIndex tile = PieceTile(p, north);
		if (tile == INVALID_TILE) {
			result.failed++;
			continue;
		}
		if (p.kind == SectionPieceKind::Signal) {
			const bool has_rail = IsPlainRailTile(tile) && HasTrack(tile, p.track);
			const bool rail_planned = std::ranges::find(rail_ok, std::pair{p.dx, p.dy}) != rail_ok.end();
			if (has_rail || rail_planned) {
				result.built++;
			} else {
				result.failed++;
			}
			continue;
		}
		const CommandCost cost = DoPiece(p, tile, PieceMode::Test);
		if (cost.Succeeded()) {
			result.built++;
			result.cost += cost.GetCost();
			if (p.kind == SectionPieceKind::Rail) rail_ok.emplace_back(p.dx, p.dy);
		} else {
			result.failed++;
		}
	}
	return result;
}

/**
 * Build a copied section, piece by piece, as commands of this player.
 * Pieces that cannot be built, for example where something is in the way, are left out.
 * @param clip The section.
 * @param north Where its north corner goes, on the level to build on.
 * @param at_once Build here at once instead of sending commands; only for tests of the game.
 * @return Pieces sent and pieces outside the map or refused at once.
 */
SectionPasteResult PasteSection(const SectionClipboard &clip, TileIndex north, bool at_once)
{
	SectionPasteResult result = EstimatePasteSection(clip, north);
	result.built = 0;
	result.failed = 0;
	for (const SectionPiece &p : clip.pieces) {
		const TileIndex tile = PieceTile(p, north);
		if (tile == INVALID_TILE) {
			result.failed++;
			continue;
		}
		if (DoPiece(p, tile, at_once ? PieceMode::Execute : PieceMode::Post).Succeeded()) {
			result.built++;
		} else {
			result.failed++;
		}
	}
	return result;
}
