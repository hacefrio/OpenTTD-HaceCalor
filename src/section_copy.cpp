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
#include "station_map.h"
#include "station_cmd.h"
#include "bridge_map.h"
#include "newgrf_station.h"
#include "newgrf_roadstop.h"
#include "road_func.h"
#include "rail.h"
#include "road.h"
#include "fileio_func.h"
#include "core/string_consumer.hpp"
#include <filesystem>
#include <set>

#include "build_plan.h"
#include "command_func.h"
#include "company_func.h"
#include "company_base.h"
#include "error.h"
#include "strings_func.h"
#include "network/network.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "texteff.hpp"

#include "table/strings.h"

#include "safeguards.h"

SectionClipboard _section_clipboard; ///< The section copied last, of this player only.

/**
 * Copy the rail, signals, depots, roads, ramps, stations and bridges in a rectangle of one level.
 * Waypoints, buildings and other things are left out; a bridge only when both ends are inside.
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
						p.road_bits = GetAnyRoadBits(t, rtt); // Also on a level crossing.
						if (p.road_bits.Any()) middle.push_back(p);
					}
					break;

				case TileType::Station:
					if (IsRailStation(t)) {
						p.kind = SectionPieceKind::RailStation;
						p.railtype = GetRailType(t);
						p.direction = AxisToDiagDir(GetRailStationAxis(t));
						middle.push_back(p);
					} else if (IsStationRoadStop(t)) {
						p.kind = SectionPieceKind::RoadStop;
						p.stop_type = GetRoadStopType(t);
						p.drive_through = IsDriveThroughStopTile(t);
						p.direction = p.drive_through ? AxisToDiagDir(GetDriveThroughStopAxis(t)) : GetBayRoadStopDir(t);
						p.roadtype = GetRoadTypeRoad(t) != INVALID_ROADTYPE ? GetRoadTypeRoad(t) : GetRoadTypeTram(t);
						middle.push_back(p);
					}
					break;

				case TileType::TunnelBridge:
					if (IsBridge(t)) {
						/* From one end only, and only when the other end is copied too. */
						const TileIndex other = GetOtherBridgeEnd(t);
						if (other < t) break;
						const TileIndex other_surface = TileOnLayer(other, MAP_LAYER_SURFACE);
						if (TileX(other_surface) < x0 || TileX(other_surface) > x1 || TileY(other_surface) < y0 || TileY(other_surface) > y1) break;
						p.kind = SectionPieceKind::Bridge;
						p.direction = GetTunnelBridgeDirection(t);
						p.length = static_cast<uint16_t>(DistanceManhattan(TileOnLayer(t, MAP_LAYER_SURFACE), other_surface));
						p.bridge_type = GetBridgeType(t);
						p.transport = GetTunnelBridgeTransportType(t);
						if (p.transport == TransportType::Rail) {
							p.railtype = GetRailType(t);
						} else if (p.transport == TransportType::Road) {
							p.roadtype = GetRoadTypeRoad(t) != INVALID_ROADTYPE ? GetRoadTypeRoad(t) : GetRoadTypeTram(t);
						}
						first.push_back(p);
						break;
					}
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

/** The edges a track joins. */
static std::pair<DiagDirection, DiagDirection> TrackEdges(Track track)
{
	const Trackdir td = TrackToTrackdir(track);
	return {TrackdirToExitdir(td), TrackdirToExitdir(ReverseTrackdir(td))};
}

/**
 * Move every piece of a section to another place and turn its edges.
 * @param clip The section.
 * @param edge_map Where each tile edge goes, indexed by DiagDirection.
 * @param place Gives the new position of a piece from its old one.
 * @param swap_size Whether width and height swap.
 */
template <typename Tplace>
static void TransformSection(SectionClipboard &clip, const std::array<DiagDirection, 4> &edge_map, Tplace place, bool swap_size)
{
	auto map_dir = [&](DiagDirection d) { return d == DiagDirection::Invalid ? d : edge_map[to_underlying(d)]; };
	auto map_track = [&](Track track) {
		const auto [a, b] = TrackEdges(track);
		const DiagDirection na = map_dir(a), nb = map_dir(b);
		for (uint i = 0; i < to_underlying(Track::End); i++) {
			const Track t = static_cast<Track>(i);
			const auto [ta, tb] = TrackEdges(t);
			if ((ta == na && tb == nb) || (ta == nb && tb == na)) return t;
		}
		return track;
	};

	for (SectionPiece &p : clip.pieces) {
		place(p);
		p.direction = map_dir(p.direction);
		RoadBits bits{};
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			if (p.road_bits.Any(DiagDirToRoadBits(d))) bits.Set(DiagDirToRoadBits(map_dir(d)));
		}
		p.road_bits = bits;
		if (p.track == Track::Invalid) continue;
		const Track moved = map_track(p.track);
		if (p.kind == SectionPieceKind::Signal) {
			/* Each signal faces one way along its track: move that way too. */
			uint8_t signals = 0;
			for (Trackdir td : {TrackToTrackdir(p.track), ReverseTrackdir(TrackToTrackdir(p.track))}) {
				if ((p.signals & SignalAlongTrackdir(td)) == 0) continue;
				signals |= SignalAlongTrackdir(TrackExitdirToTrackdir(moved, map_dir(TrackdirToExitdir(td))));
			}
			p.signals = signals;
		}
		p.track = moved;
	}
	if (swap_size) std::swap(clip.width, clip.height);
}

/**
 * Turn a copied section a quarter, so it can be pasted turned.
 * Each turn sends north-east to north-west; four turns give the section back as it was.
 * @param clip The section to turn.
 */
void RotateSection(SectionClipboard &clip)
{
	const uint16_t old_height = clip.height;
	/* NE -> NW, SE -> NE, SW -> SE, NW -> SW. */
	const std::array<DiagDirection, 4> edges = {DiagDirection::NW, DiagDirection::NE, DiagDirection::SE, DiagDirection::SW};
	TransformSection(clip, edges, [old_height](SectionPiece &p) {
		const uint16_t dx = p.dx;
		p.dx = static_cast<uint16_t>(old_height - 1 - p.dy);
		p.dy = dx;
	}, true);
}

/**
 * Mirror a copied section from north-east to south-west, so a curve to the left becomes a curve to the right.
 * Twice gives the section back as it was.
 * @param clip The section to mirror.
 */
void MirrorSection(SectionClipboard &clip)
{
	const uint16_t width = clip.width;
	/* NE <-> SW; SE and NW stay. */
	const std::array<DiagDirection, 4> edges = {DiagDirection::SW, DiagDirection::SE, DiagDirection::NE, DiagDirection::NW};
	TransformSection(clip, edges, [width](SectionPiece &p) {
		p.dx = static_cast<uint16_t>(width - 1 - p.dx);
	}, false);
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

/**
 * The other end of a bridge piece.
 * @param p The bridge.
 * @param tile Where its first end goes.
 * @return The tile of the other end, or INVALID_TILE when it would be outside the map.
 */
static TileIndex BridgeEndTile(const SectionPiece &p, TileIndex tile)
{
	const TileIndex surface = TileOnLayer(tile, MAP_LAYER_SURFACE);
	const TileIndexDiffC d = TileIndexDiffCByDiagDir(p.direction);
	const int x = static_cast<int>(TileX(surface)) + d.x * p.length;
	const int y = static_cast<int>(TileY(surface)) + d.y * p.length;
	if (x <= 0 || y <= 0 || x >= static_cast<int>(Map::MaxX()) || y >= static_cast<int>(Map::MaxY())) return INVALID_TILE;
	return TileOnLayer(TileXY(x, y), GetTileLayer(tile));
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
		case SectionPieceKind::Road: return RunPiece<Commands::BuildRoad>(mode, tile, p.road_bits, p.roadtype, p.one_way, TownID::Invalid());
		case SectionPieceKind::RoadDepot: return RunPiece<Commands::BuildRoadDepot>(mode, tile, p.roadtype, p.direction);
		case SectionPieceKind::RailRamp: return RunPiece<Commands::BuildLayerTunnel>(mode, tile, p.railtype, p.direction);
		case SectionPieceKind::RoadRamp: return RunPiece<Commands::BuildLayerRoadTunnel>(mode, tile, p.roadtype, p.direction);
		case SectionPieceKind::RailStation:
			return RunPiece<Commands::BuildRailStation>(mode, tile, p.railtype, DiagDirToAxis(p.direction), static_cast<uint8_t>(1), static_cast<uint8_t>(1), STAT_CLASS_DFLT, static_cast<uint16_t>(0), StationID::Invalid(), false);
		case SectionPieceKind::RoadStop:
			return RunPiece<Commands::BuildRoadStop>(mode, tile, static_cast<uint8_t>(1), static_cast<uint8_t>(1), p.stop_type, p.drive_through, p.direction, p.roadtype, ROADSTOP_CLASS_DFLT, static_cast<uint16_t>(0), StationID::Invalid(), false);
		case SectionPieceKind::Bridge: {
			const TileIndex end = BridgeEndTile(p, tile);
			if (end == INVALID_TILE) return CMD_ERROR;
			/* The command takes the end first and the start, where the bridge is placed from, second. */
			return RunPiece<Commands::BuildBridge>(mode, end, tile, p.transport, p.bridge_type,
					p.transport == TransportType::Rail ? p.railtype : INVALID_RAILTYPE, p.transport == TransportType::Road ? p.roadtype : INVALID_ROADTYPE);
		}
	}
	return CMD_ERROR;
}

/**
 * Give each piece of a section its tile.
 * @param clip The section.
 * @param north Where its north corner goes, on the level to build on.
 * @param[out] outside When not nullptr, how many pieces would be outside the map; they are left out.
 * @return The pieces and their tiles, in the order to build them.
 */
std::vector<PlacedPiece> PlaceSection(const SectionClipboard &clip, TileIndex north, uint *outside)
{
	std::vector<PlacedPiece> pieces;
	pieces.reserve(clip.pieces.size());
	for (const SectionPiece &p : clip.pieces) {
		const TileIndex tile = PieceTile(p, north);
		if (tile != INVALID_TILE) pieces.emplace_back(p, tile);
	}
	if (outside != nullptr) *outside = static_cast<uint>(clip.pieces.size() - pieces.size());
	return pieces;
}

/**
 * What building some pieces would cost, without building anything.
 * Signals need their rail first: they count as buildable when their rail is.
 * @param pieces The pieces and their tiles.
 * @param[out] buildable When not nullptr, for each piece whether it can be built.
 * @return Pieces that can and cannot be built, and the cost.
 */
SectionPasteResult EstimatePieces(const std::vector<PlacedPiece> &pieces, std::vector<bool> *buildable)
{
	SectionPasteResult result;
	std::set<std::pair<TileIndex, Track>> rail_ok; // Rail that can be built.
	if (buildable != nullptr) buildable->clear();
	for (const auto &[p, tile] : pieces) {
		bool ok;
		if (p.kind == SectionPieceKind::Signal) {
			ok = (IsPlainRailTile(tile) && HasTrack(tile, p.track)) || rail_ok.contains({tile, p.track});
		} else {
			const CommandCost cost = DoPiece(p, tile, PieceMode::Test);
			ok = cost.Succeeded();
			if (ok) {
				result.cost += cost.GetCost();
				if (p.kind == SectionPieceKind::Rail) rail_ok.insert({tile, p.track});
			}
		}
		(ok ? result.built : result.failed)++;
		if (buildable != nullptr) buildable->push_back(ok);
	}
	return result;
}

/**
 * What pasting a section would cost, without building anything.
 * @param clip The section.
 * @param north Where its north corner would go, on the level to build on.
 * @return Pieces that can and cannot be built, and the cost.
 */
SectionPasteResult EstimatePasteSection(const SectionClipboard &clip, TileIndex north)
{
	uint outside;
	SectionPasteResult result = EstimatePieces(PlaceSection(clip, north, &outside));
	result.failed += outside;
	return result;
}

/** Pasted pieces on their way to the server. */
struct PasteSending {
	CompanyID company = CompanyID::Invalid(); ///< Who pasted them.
	std::vector<std::pair<SectionPiece, TileIndex>> pieces; ///< The pieces still to send, in order.
	uint built = 0; ///< Pieces sent.
	uint failed = 0; ///< Pieces outside the map.
	uint idle = 0; ///< Times without anything that could be sent.
	bool single = false; ///< Pieces of a game without network, that something was in the way of.
};
static PasteSending _paste_sending; ///< What is being sent, in a network game.

/** Send the next pasted pieces; see #PACED_BUILD_PIECES. */
static const IntervalTimer<TimerWindow> _paste_sending_interval = {std::chrono::milliseconds(PACED_BUILD_INTERVAL), [](auto) {
	PasteSending &s = _paste_sending;
	if (s.pieces.empty()) return;
	if ((!_networking && !s.single) || _game_mode != GameMode::Normal || s.company != _local_company || !Company::IsValidID(s.company)) {
		s = {};
		return;
	}
	if (IsPlanBeingSent() || (_pause_mode.Any() && !IsCommandAllowedWhilePaused(Commands::BuildRail))) return;
	uint sent = 0;
	for (auto it = s.pieces.begin(); it != s.pieces.end() && sent < PACED_BUILD_PIECES;) {
		if (DoPiece(it->first, it->second, PieceMode::Post).Succeeded()) {
			it = s.pieces.erase(it);
			sent++;
		} else {
			++it;
		}
	}
	s.built += sent;
	s.idle = sent > 0 ? 0 : s.idle + 1;
	if (!s.pieces.empty() && s.idle < PACED_BUILD_TRIES) return;
	s.failed += static_cast<uint>(s.pieces.size());
	if (s.failed > 0) ShowErrorMessage(GetEncodedString(STR_UL_PASTE_DONE, s.built, s.failed), {}, WarningLevel::Info);
	s = {};
}};

/**
 * Build pieces one by one, as commands of this player.
 * Pieces that cannot be built, for example where something is in the way, are left out.
 * @param pieces The pieces and their tiles, in the order to build them.
 * @param at_once Build here at once instead of sending commands; only for tests of the game.
 * @return Pieces built and refused; in a network game nothing is known yet, they are sent little by little.
 */
SectionPasteResult BuildPieces(const std::vector<PlacedPiece> &pieces, bool at_once)
{
	SectionPasteResult result;
	if (_networking && !at_once) {
		if (_paste_sending.company != _local_company) _paste_sending = {_local_company};
		_paste_sending.pieces.insert(_paste_sending.pieces.end(), pieces.begin(), pieces.end());
		_paste_sending.idle = 0;
		return result;
	}
	CostAnimationSum sum;
	for (const auto &[p, tile] : pieces) {
		if (DoPiece(p, tile, at_once ? PieceMode::Execute : PieceMode::Post).Succeeded()) {
			result.built++;
		} else {
			result.failed++;
		}
	}
	return result;
}

/**
 * Build pieces that all belong together, on roads that may be in use: what a vehicle is in the way of now is tried again
 * a little later.
 * @param pieces The pieces and their tiles, in the order to build them.
 */
void BuildPiecesPatiently(const std::vector<PlacedPiece> &pieces)
{
	if (_networking) {
		BuildPieces(pieces);
		return;
	}
	std::vector<PlacedPiece> later;
	CostAnimationSum sum;
	for (const auto &[p, tile] : pieces) {
		if (DoPiece(p, tile, PieceMode::Post).Succeeded()) continue;
		if (DoPiece(p, tile, PieceMode::Test).GetErrorMessage() != STR_ERROR_ALREADY_BUILT) later.emplace_back(p, tile);
	}
	if (later.empty()) return;
	if (_paste_sending.company != _local_company || !_paste_sending.single) _paste_sending = {_local_company};
	_paste_sending.single = true;
	_paste_sending.idle = 0;
	_paste_sending.pieces.insert(_paste_sending.pieces.end(), later.begin(), later.end());
}

/**
 * Build a copied section, piece by piece, as commands of this player; see BuildPieces.
 * @param clip The section.
 * @param north Where its north corner goes, on the level to build on.
 * @param at_once Build here at once instead of sending commands; only for tests of the game.
 * @return Pieces sent and pieces outside the map or refused at once, and the cost expected.
 */
SectionPasteResult PasteSection(const SectionClipboard &clip, TileIndex north, bool at_once)
{
	const SectionPasteResult estimate = EstimatePasteSection(clip, north);
	uint outside;
	SectionPasteResult result = BuildPieces(PlaceSection(clip, north, &outside), at_once);
	if (_networking && !at_once) {
		_paste_sending.failed += outside;
		return estimate;
	}
	result.failed += outside;
	result.cost = estimate.cost;
	return result;
}

/** A label as a number, to write it in a file. */
static uint32_t LabelToNumber(const BaseLabel &label)
{
	return (label[0] << 24) | (label[1] << 16) | (label[2] << 8) | label[3];
}

/** A label from a number of a file. */
template <typename Tlabel>
static Tlabel NumberToLabel(uint32_t value)
{
	const uint8_t bytes[4] = {static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)};
	return Tlabel(bytes);
}

/** First line of a template file. It stays in Spanish, so older templates can still be read. */
static const std::string_view TEMPLATE_HEADER = "OTTD-PLANTILLA";

/**
 * The folder with the saved templates, with a separator at the end.
 * @return The folder in the personal folder of the game.
 */
std::string GetSectionTemplateDir()
{
	std::string dir = _personal_dir + "templates" PATHSEP;
	/* This folder had a Spanish name before: move the templates the player already has. */
	static bool checked = false;
	if (!checked) {
		checked = true;
		const std::string old_dir = _personal_dir + "plantillas";
		std::error_code error_code;
		if (std::filesystem::exists(OTTD2FS(old_dir), error_code) && !std::filesystem::exists(OTTD2FS(dir), error_code)) {
			std::filesystem::rename(OTTD2FS(old_dir), OTTD2FS(_personal_dir + "templates"), error_code);
		}
	}
	return dir;
}

/**
 * A template name that is safe as a file name.
 * @param name The name the player typed.
 * @return Letters, digits, spaces, '-' and '_'; the rest becomes '_'.
 */
static std::string SafeTemplateName(const std::string &name)
{
	std::string safe;
	for (char c : name) {
		const unsigned char u = static_cast<unsigned char>(c);
		safe += (std::isalnum(u) || c == ' ' || c == '-' || c == '_' || u >= 0x80) ? c : '_';
	}
	while (!safe.empty() && safe.back() == ' ') safe.pop_back();
	return safe;
}

/**
 * Save a copied section in a file, to use it in any game.
 * Rail and road types are saved by their label, so they are found again with other NewGRFs.
 * @param clip The section.
 * @param name The name of the template.
 * @return Whether it was saved.
 */
bool SaveSectionTemplate(const SectionClipboard &clip, const std::string &name)
{
	const std::string safe = SafeTemplateName(name);
	if (safe.empty() || clip.Empty()) return false;
	const std::string dir = GetSectionTemplateDir();
	FioCreateDirectory(dir);
	auto f = FileHandle::Open(dir + safe + ".txt", "wb");
	if (!f.has_value()) return false;

	fmt::print(*f, "{} 1 {} {}\n", TEMPLATE_HEADER, clip.width, clip.height);
	for (const SectionPiece &p : clip.pieces) {
		const uint32_t rail_label = p.railtype == INVALID_RAILTYPE ? 0 : LabelToNumber(GetRailTypeInfo(p.railtype)->label);
		const uint32_t road_label = p.roadtype == INVALID_ROADTYPE ? 0 : LabelToNumber(GetRoadTypeInfo(p.roadtype)->label);
		fmt::print(*f, "{} {} {} {} {} {} {} {} {} {} {} {} {} {} {} {}\n",
				to_underlying(p.kind), p.dx, p.dy, rail_label, road_label,
				to_underlying(p.track), p.road_bits.base(), to_underlying(p.direction),
				to_underlying(p.signal_type), to_underlying(p.signal_variant), p.signals,
				to_underlying(p.stop_type), p.drive_through ? 1 : 0, p.bridge_type, p.length, to_underlying(p.transport));
	}
	return true;
}

/**
 * Load a saved template as the copied section.
 * @param name The name of the template.
 * @param[out] clip The section that was loaded.
 * @return Whether the file was found and could be read.
 */
bool LoadSectionTemplate(const std::string &name, SectionClipboard &clip)
{
	size_t len = 0;
	std::unique_ptr<char[]> data = ReadFileToMem(GetSectionTemplateDir() + SafeTemplateName(name) + ".txt", len, 4 << 20);
	if (data == nullptr) return false;

	StringConsumer file(std::string_view(data.get(), len));
	auto read_line = [&file]() {
		std::vector<int64_t> values;
		StringConsumer line(file.ReadUntilChar('\n', StringConsumer::SKIP_ONE_SEPARATOR));
		while (line.AnyBytesLeft()) {
			std::string_view word = line.ReadUntilChar(' ', StringConsumer::SKIP_ALL_SEPARATORS);
			while (!word.empty() && (word.back() == '\r')) word.remove_suffix(1);
			if (word.empty()) continue;
			if (word == TEMPLATE_HEADER) {
				values.push_back(-1);
				continue;
			}
			values.push_back(ParseInteger<int64_t>(word).value_or(0));
		}
		return values;
	};

	const std::vector<int64_t> header = read_line();
	if (header.size() < 4 || header[0] != -1 || header[2] <= 0 || header[3] <= 0) return false;
	SectionClipboard result;
	result.width = static_cast<uint16_t>(header[2]);
	result.height = static_cast<uint16_t>(header[3]);

	while (file.AnyBytesLeft()) {
		const std::vector<int64_t> v = read_line();
		if (v.size() < 16) continue;
		if (v[0] < 0 || v[0] > to_underlying(SectionPieceKind::Bridge)) continue;
		SectionPiece p;
		p.kind = static_cast<SectionPieceKind>(v[0]);
		p.dx = static_cast<uint16_t>(v[1]);
		p.dy = static_cast<uint16_t>(v[2]);
		if (p.dx >= result.width || p.dy >= result.height) continue;
		if (v[3] != 0) {
			p.railtype = GetRailTypeByLabel(NumberToLabel<RailTypeLabel>(static_cast<uint32_t>(v[3])));
			if (p.railtype == INVALID_RAILTYPE) p.railtype = RAILTYPE_RAIL;
		}
		if (v[4] != 0) {
			p.roadtype = GetRoadTypeByLabel(NumberToLabel<RoadTypeLabel>(static_cast<uint32_t>(v[4])));
			if (p.roadtype == INVALID_ROADTYPE) p.roadtype = ROADTYPE_ROAD;
		}
		p.track = v[5] < to_underlying(Track::End) ? static_cast<Track>(v[5]) : Track::Invalid;
		p.road_bits = RoadBits{static_cast<uint8_t>(v[6] & 0x0F)};
		p.direction = v[7] < to_underlying(DiagDirection::End) ? static_cast<DiagDirection>(v[7]) : DiagDirection::Invalid;
		p.signal_type = static_cast<SignalType>(v[8]);
		p.signal_variant = static_cast<SignalVariant>(v[9]);
		p.signals = static_cast<uint8_t>(v[10]);
		p.stop_type = v[11] == 1 ? RoadStopType::Truck : RoadStopType::Bus;
		p.drive_through = v[12] != 0;
		p.bridge_type = static_cast<BridgeType>(v[13]);
		p.length = static_cast<uint16_t>(v[14]);
		p.transport = v[15] == to_underlying(TransportType::Road) ? TransportType::Road : TransportType::Rail;
		result.pieces.push_back(p);
	}
	if (result.Empty()) return false;
	clip = std::move(result);
	return true;
}

/**
 * The names of the saved templates.
 * @return The names, sorted.
 */
std::vector<std::string> ListSectionTemplates()
{
	std::vector<std::string> names;
	std::error_code error_code;
	for (const auto &entry : std::filesystem::directory_iterator(OTTD2FS(GetSectionTemplateDir()), error_code)) {
		if (!entry.is_regular_file()) continue;
		std::string name = FS2OTTD(entry.path().filename().native());
		if (name.size() <= 4 || name.substr(name.size() - 4) != ".txt") continue;
		name.resize(name.size() - 4);
		names.push_back(std::move(name));
	}
	std::sort(names.begin(), names.end());
	return names;
}
