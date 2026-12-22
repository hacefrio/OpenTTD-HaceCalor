/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file build_plan.cpp The plan: constructions drawn as ghosts, for free, and built all at once later.
 *
 * While the plan mode is on, what the player builds with the usual tools goes into the plan instead of
 * being built. The plan is drawn as a ghost on the map and built with one button. Rail and roads are kept
 * per tile; everything else is kept as the command that builds it.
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
#include "station_cmd.h"
#include "tunnelbridge_cmd.h"
#include "landscape_cmd.h"
#include "landscape.h"
#include "slope_func.h"
#include "track_func.h"
#include "economy_func.h"
#include "viewport_func.h"
#include "window_func.h"
#include "misc/endian_buffer.hpp"
#include "network/network.h"
#include "error.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "table/strings.h"

#include "company_base.h"

#include "safeguards.h"

void CcRailDepot(Commands, const CommandCost &result, TileIndex tile, RailType rt, DiagDirection dir);
void CcRoadDepot(Commands, const CommandCost &result, TileIndex tile, RoadType rt, DiagDirection dir);

std::map<TileIndex, PlanTile> _build_plan; ///< The planned rail and roads of every company.
std::vector<PlanObject> _build_plan_objects; ///< The other planned constructions of every company.
static std::map<TileIndex, std::vector<PlanMark>> _plan_marks; ///< How #_build_plan_objects shows on the map.
static bool _plan_marks_valid = false; ///< Whether #_plan_marks is up to date.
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
	for (const PlanObject &o : _build_plan_objects) {
		if (o.company == company) count++;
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

/** Read the arguments of a command. */
template <Commands Tcmd>
static auto PlanArgs(const CommandDataBuffer &data)
{
	return EndianBufferReader::ToValue<typename CommandTraits<Tcmd>::Args>(data);
}

/** The tiles of a planned construction and how it shows on them. */
using PlanMarkList = std::vector<std::pair<TileIndex, PlanMark>>;

/** Add marks for all tiles of a rectangle. */
static void MarkRect(PlanMarkList &list, TileIndex tile, uint w, uint h, const PlanMark &mark)
{
	if (tile >= Map::TotalSize()) return;
	for (uint y = 0; y < h; y++) {
		for (uint x = 0; x < w; x++) {
			const TileIndex t = TileAddWrap(tile, x, y);
			if (t != INVALID_TILE) list.emplace_back(t, mark);
		}
	}
}

/** Add marks for a straight line of tiles; only its ends are solid. */
static void MarkLine(PlanMarkList &list, TileIndex a, TileIndex b, PlanMark mark)
{
	if (a >= Map::TotalSize() || b >= Map::TotalSize() || GetTileLayer(a) != GetTileLayer(b)) return;
	const TileIndex sa = TileOnLayer(a, MAP_LAYER_SURFACE);
	const TileIndex sb = TileOnLayer(b, MAP_LAYER_SURFACE);
	if (TileX(sa) != TileX(sb) && TileY(sa) != TileY(sb)) return;
	const Axis axis = TileY(sa) == TileY(sb) ? Axis::X : Axis::Y;
	mark.tracks = AxisToTrack(axis);
	const TileIndex last = std::max(a, b);
	for (TileIndex t = std::min(a, b); t <= last; t += TileOffsByAxis(axis)) {
		mark.solid = t == a || t == b;
		list.emplace_back(t, mark);
	}
}

/**
 * Where a ramp between levels comes out; the same rules as the command that builds it.
 * @param start Its upper end.
 * @param[in,out] direction Its direction; found here for a tunnel into a hillside.
 * @return The other end, or INVALID_TILE.
 */
static TileIndex PlannedRampEnd(TileIndex start, DiagDirection &direction)
{
	int level;
	const uint layer = GetTileLayer(start);
	if (layer == MAP_LAYER_SURFACE) {
		auto [tileh, z] = GetTileSlopeZ(start);
		if (tileh != SLOPE_FLAT) direction = GetInclinedSlopeDirection(tileh);
		level = tileh == SLOPE_FLAT ? z - 1 : z;
	} else {
		level = GetLayerLevel(layer) - 1;
	}
	if (!IsValidDiagDirection(direction) || !IsValidUndergroundLevel(level)) return INVALID_TILE;
	const TileIndex ground = TileOnLayer(TileAddByDiagDir(start, direction), MAP_LAYER_SURFACE);
	if (!IsValidTile(ground)) return INVALID_TILE;
	if (layer != MAP_LAYER_SURFACE && GetTileZ(ground) == level) return ground; // Down from a viaduct to the ground.
	return TileOnLayer(ground, GetLevelLayer(level));
}

/** The marks of a planned construction. */
static PlanMarkList GetObjectMarks(const PlanObject &o)
{
	PlanMarkList list;
	PlanMark mark{o.company, o.kind};
	mark.solid = true;

	auto ramp = [&](TileIndex start, DiagDirection direction) {
		if (start >= Map::TotalSize()) return;
		const TileIndex end = PlannedRampEnd(start, direction);
		if (IsValidDiagDirection(direction)) mark.tracks = DiagDirToDiagTrack(direction);
		list.emplace_back(start, mark);
		if (end != INVALID_TILE) list.emplace_back(end, mark);
	};

	switch (o.kind) {
		case PlanObjectKind::Bridge: {
			auto [end, start, transport, type, railtype, roadtype] = PlanArgs<Commands::BuildBridge>(o.args);
			mark.road = transport == TransportType::Road;
			MarkLine(list, start, end, mark);
			break;
		}
		case PlanObjectKind::Tunnel: {
			auto [start, transport, railtype, roadtype] = PlanArgs<Commands::BuildTunnel>(o.args);
			if (start >= Map::TotalSize()) break;
			mark.road = transport == TransportType::Road;
			const DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(start));
			if (IsValidDiagDirection(dir)) mark.tracks = DiagDirToDiagTrack(dir);
			list.emplace_back(start, mark);
			break;
		}
		case PlanObjectKind::RailRamp: {
			auto [start, railtype, direction] = PlanArgs<Commands::BuildLayerTunnel>(o.args);
			ramp(start, direction);
			break;
		}
		case PlanObjectKind::RoadRamp: {
			auto [start, roadtype, direction] = PlanArgs<Commands::BuildLayerRoadTunnel>(o.args);
			mark.road = true;
			ramp(start, direction);
			break;
		}
		case PlanObjectKind::AutoTunnel: {
			auto [start, end, railtype, depth] = PlanArgs<Commands::BuildAutoTunnel>(o.args);
			MarkLine(list, start, end, mark);
			break;
		}
		case PlanObjectKind::AutoViaduct: {
			auto [start, end, railtype, extra] = PlanArgs<Commands::BuildAutoViaduct>(o.args);
			MarkLine(list, start, end, mark);
			break;
		}
		case PlanObjectKind::RailStation: {
			auto [tile, rt, axis, numtracks, plat_len, spec_class, spec_index, to_join, adjacent] = PlanArgs<Commands::BuildRailStation>(o.args);
			if (!IsValidAxis(axis)) break;
			mark.tracks = AxisToTrack(axis);
			MarkRect(list, tile, axis == Axis::X ? plat_len : numtracks, axis == Axis::X ? numtracks : plat_len, mark);
			break;
		}
		case PlanObjectKind::RoadStop: {
			auto [tile, width, length, type, drive_through, ddir, rt, spec_class, spec_index, to_join, adjacent] = PlanArgs<Commands::BuildRoadStop>(o.args);
			mark.road = true;
			mark.lorry = type == RoadStopType::Truck;
			if (IsValidDiagDirection(ddir)) mark.tracks = DiagDirToDiagTrack(ddir);
			MarkRect(list, tile, width, length, mark);
			break;
		}
		case PlanObjectKind::RailDepot: {
			auto [tile, rt, dir] = PlanArgs<Commands::BuildRailDepot>(o.args);
			if (IsValidDiagDirection(dir)) mark.tracks = DiagDirToDiagTrack(dir);
			MarkRect(list, tile, 1, 1, mark);
			break;
		}
		case PlanObjectKind::RoadDepot: {
			auto [tile, rt, dir] = PlanArgs<Commands::BuildRoadDepot>(o.args);
			mark.road = true;
			if (IsValidDiagDirection(dir)) mark.tracks = DiagDirToDiagTrack(dir);
			MarkRect(list, tile, 1, 1, mark);
			break;
		}
		case PlanObjectKind::Signal: {
			auto args = PlanArgs<Commands::BuildSignal>(o.args);
			if (!IsValidTrack(std::get<1>(args))) break;
			mark.tracks = std::get<1>(args);
			MarkRect(list, std::get<0>(args), 1, 1, mark);
			break;
		}
		case PlanObjectKind::SignalLong: {
			auto [tile, end_tile, track, sigtype, sigvar, mode, autofill, minimise_gaps, density] = PlanArgs<Commands::BuildSignalLong>(o.args);
			uint i = 0;
			for (const auto &[t, tr] : GetRailDragPieces(tile, end_tile, track)) {
				if (i++ % std::max<uint>(1, density) != 0) continue;
				mark.tracks = tr;
				list.emplace_back(t, mark);
			}
			break;
		}
		default: break;
	}
	return list;
}

/** The planned constructions changed: find their marks again when needed. */
void PlanObjectsChanged()
{
	_plan_marks_valid = false;
}

/** Redraw the tiles of a planned construction. */
static void MarkObjectDirty(const PlanObject &o)
{
	for (const auto &[tile, mark] : GetObjectMarks(o)) MarkTileDirtyByTile(tile);
}

/**
 * The planned constructions on a tile, other than rail and roads.
 * @param tile The tile.
 * @return How they show, or nullptr when there are none.
 */
const std::vector<PlanMark> *GetPlanMarks(TileIndex tile)
{
	if (!_plan_marks_valid) {
		_plan_marks.clear();
		for (const PlanObject &o : _build_plan_objects) {
			for (const auto &[t, mark] : GetObjectMarks(o)) _plan_marks[t].push_back(mark);
		}
		_plan_marks_valid = true;
	}
	auto it = _plan_marks.find(tile);
	return it == _plan_marks.end() ? nullptr : &it->second;
}

/** Is anything planned, by any company? */
bool HasBuildPlan()
{
	return !_build_plan.empty() || !_build_plan_objects.empty();
}

/**
 * The rail a company planned on a tile.
 * @param company The company.
 * @param tile The tile.
 * @return The tracks.
 */
TrackBits GetPlannedTracks(CompanyID company, TileIndex tile)
{
	const PlanTile *p = GetPlanTile(tile);
	return p != nullptr && p->company == company ? p->tracks : TrackBits{};
}

/**
 * Find which way a ramp goes that continues planned rail or road.
 * @param company Whose plan.
 * @param tile Where the ramp starts.
 * @param road Look for road and not for rail.
 * @param[out] roadtype Type of the planned road found.
 * @return The direction, or DiagDirection::Invalid when there is no single way that leads there.
 */
DiagDirection FindPlannedRampDirection(CompanyID company, TileIndex tile, bool road, RoadType *roadtype)
{
	DiagDirection found = DiagDirection::Invalid;
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		const TileIndex neighbour = TileAddByDiagDir(tile, d);
		if (!IsValidTile(neighbour)) continue;
		const PlanTile *p = GetPlanTile(neighbour);
		if (p == nullptr || p->company != company) continue;
		if (road ? !p->road.Any(DiagDirToRoadBits(ReverseDiagDir(d))) : !p->tracks.Any(DiagdirReachesTracks(d))) continue;
		if (found != DiagDirection::Invalid) return DiagDirection::Invalid;
		found = ReverseDiagDir(d);
		if (roadtype != nullptr) *roadtype = p->roadtype;
	}
	return found;
}

/** Are signals this kind of construction? */
static bool IsSignalKind(PlanObjectKind kind)
{
	return kind == PlanObjectKind::Signal || kind == PlanObjectKind::SignalLong;
}

/** Do two planned constructions stand on the same tile? */
static bool PlanObjectsOverlap(const PlanObject &a, const PlanObject &b)
{
	if (a.company != b.company || IsSignalKind(a.kind) != IsSignalKind(b.kind)) return false;
	const PlanMarkList marks_b = GetObjectMarks(b);
	for (const auto &[ta, ma] : GetObjectMarks(a)) {
		if (!ma.solid) continue;
		for (const auto &[tb, mb] : marks_b) {
			if (ta != tb || !mb.solid) continue;
			if (!IsSignalKind(a.kind) || ma.tracks == mb.tracks) return true;
		}
	}
	return false;
}

/**
 * Plan a construction. Planning the same again takes it away, or turns a signal;
 * planning something else on the same tiles replaces it.
 * @param o The construction.
 */
static void AddPlanObject(PlanObject o)
{
	if (o.kind == PlanObjectKind::Signal) {
		/* Clicking a planned signal again: its other side, and then no signal. */
		auto args = PlanArgs<Commands::BuildSignal>(o.args);
		for (auto it = _build_plan_objects.begin(); it != _build_plan_objects.end(); ++it) {
			if (it->company != o.company || it->kind != o.kind) continue;
			auto old = PlanArgs<Commands::BuildSignal>(it->args);
			const uint8_t turns = std::get<10>(old);
			std::get<10>(old) = std::get<10>(args);
			if (old != args) continue;
			MarkObjectDirty(*it);
			PlanObjectsChanged();
			const uint8_t sides = IsPbsSignal(std::get<2>(args)) ? 2 : 3;
			if (turns + 1 >= sides) {
				_build_plan_objects.erase(it);
			} else {
				std::get<10>(old) = turns + 1;
				it->args = EndianBufferWriter<CommandDataBuffer>::FromValue(old);
			}
			return;
		}
	}

	bool same = false;
	std::erase_if(_build_plan_objects, [&](const PlanObject &p) {
		if (!PlanObjectsOverlap(p, o)) return false;
		if (p == o) same = true;
		MarkObjectDirty(p);
		return true;
	});
	PlanObjectsChanged();
	if (same) return;
	MarkObjectDirty(o);
	_build_plan_objects.push_back(std::move(o));
}

/**
 * Take the plan of a company out of an area.
 * @param company The company.
 * @param a One corner of the area.
 * @param b The other corner, on the same level.
 * @return How many tiles and constructions left the plan.
 */
uint ErasePlanArea(CompanyID company, TileIndex a, TileIndex b)
{
	if (a >= Map::TotalSize() || b >= Map::TotalSize() || GetTileLayer(a) != GetTileLayer(b)) return 0;
	const uint layer = GetTileLayer(a);
	const TileIndex sa = TileOnLayer(a, MAP_LAYER_SURFACE);
	const TileIndex sb = TileOnLayer(b, MAP_LAYER_SURFACE);
	auto inside = [&](TileIndex t) {
		if (GetTileLayer(t) != layer) return false;
		const TileIndex s = TileOnLayer(t, MAP_LAYER_SURFACE);
		return IsInsideMM(TileX(s), std::min(TileX(sa), TileX(sb)), std::max(TileX(sa), TileX(sb)) + 1)
				&& IsInsideMM(TileY(s), std::min(TileY(sa), TileY(sb)), std::max(TileY(sa), TileY(sb)) + 1);
	};
	uint count = 0;
	for (auto it = _build_plan.begin(); it != _build_plan.end();) {
		if (it->second.company == company && inside(it->first)) {
			MarkTileDirtyByTile(it->first);
			it = _build_plan.erase(it);
			count++;
		} else {
			++it;
		}
	}
	count += static_cast<uint>(std::erase_if(_build_plan_objects, [&](const PlanObject &o) {
		if (o.company != company) return false;
		const PlanMarkList marks = GetObjectMarks(o);
		if (std::ranges::none_of(marks, [&](const auto &m) { return m.second.solid && inside(m.first); })) return false;
		MarkObjectDirty(o);
		return true;
	}));
	if (count > 0) {
		PlanObjectsChanged();
		InvalidateWindowClassesData(WindowClass::UndergroundLayers);
	}
	return count;
}

/** The kind of construction a command builds, or PlanObjectKind::End for the others. */
static PlanObjectKind GetPlanObjectKind(Commands cmd)
{
	switch (cmd) {
		case Commands::BuildBridge: return PlanObjectKind::Bridge;
		case Commands::BuildTunnel: return PlanObjectKind::Tunnel;
		case Commands::BuildLayerTunnel: return PlanObjectKind::RailRamp;
		case Commands::BuildLayerRoadTunnel: return PlanObjectKind::RoadRamp;
		case Commands::BuildAutoTunnel: return PlanObjectKind::AutoTunnel;
		case Commands::BuildAutoViaduct: return PlanObjectKind::AutoViaduct;
		case Commands::BuildRailStation: return PlanObjectKind::RailStation;
		case Commands::BuildRoadStop: return PlanObjectKind::RoadStop;
		case Commands::BuildRailDepot: return PlanObjectKind::RailDepot;
		case Commands::BuildRoadDepot: return PlanObjectKind::RoadDepot;
		case Commands::BuildSignal: return PlanObjectKind::Signal;
		case Commands::BuildSignalLong: return PlanObjectKind::SignalLong;
		default: return PlanObjectKind::End;
	}
}

/**
 * Give a ramp the direction of the rail or road leading to it, built or planned, so it is known before that is built.
 * @param company Whose plan.
 * @param o The ramp.
 * @return False when nothing leads to it: then the normal command tells the player what is missing.
 */
static bool ResolveRampDirection(CompanyID company, PlanObject &o)
{
	auto resolve = [&](auto args, bool road) {
		const TileIndex start = std::get<0>(args);
		DiagDirection &direction = std::get<2>(args);
		if (start >= Map::TotalSize()) return false;
		if (direction != DiagDirection::Invalid) return true;
		if (GetTileLayer(start) == MAP_LAYER_SURFACE && GetTileSlope(start) != SLOPE_FLAT) return IsValidDiagDirection(GetInclinedSlopeDirection(GetTileSlope(start)));
		RoadTramType rtt = RoadTramType::Road;
		if constexpr (std::is_same_v<std::tuple_element_t<1, decltype(args)>, RoadType>) rtt = GetRoadTramType(std::get<1>(args));
		direction = FindLayerTunnelDirection(start, road ? TransportType::Road : TransportType::Rail, rtt);
		if (!IsValidDiagDirection(direction)) direction = FindPlannedRampDirection(company, start, road);
		if (!IsValidDiagDirection(direction)) return false;
		o.args = EndianBufferWriter<CommandDataBuffer>::FromValue(args);
		return true;
	};
	if (o.kind == PlanObjectKind::RailRamp) return resolve(PlanArgs<Commands::BuildLayerTunnel>(o.args), false);
	if (o.kind == PlanObjectKind::RoadRamp) return resolve(PlanArgs<Commands::BuildLayerRoadTunnel>(o.args), true);
	return true;
}

/**
 * In the plan mode: put what a command of the player builds into the plan instead of building it.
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
		case Commands::ClearArea: {
			/* The demolish tool takes pieces out of the plan; where nothing is planned it demolishes as always. */
			auto [tile, start_tile, diagonal] = PlanArgs<Commands::ClearArea>(data);
			return ErasePlanArea(company, tile, start_tile) > 0;
		}
		default: {
			PlanObject o{company, GetPlanObjectKind(cmd), data};
			if (o.kind == PlanObjectKind::End || !ResolveRampDirection(company, o)) return false;
			if (o.kind == PlanObjectKind::Signal && std::get<5>(PlanArgs<Commands::BuildSignal>(data))) return false; // Converting signals.
			if (GetObjectMarks(o).empty()) return false;
			AddPlanObject(std::move(o));
			break;
		}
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

/** Test, build or send the command of a planned construction. */
template <Commands Tcmd>
static CommandCost RunPlanArgs(PlanMode mode, const CommandDataBuffer &data)
{
	const DoCommandFlags flags = CommandFlagsToDCFlags(GetCommandFlags<Tcmd>());
	return std::apply([&](auto... args) -> CommandCost {
		switch (mode) {
			case PlanMode::Test: return Command<Tcmd>::Do(flags, args...);
			case PlanMode::Execute: return Command<Tcmd>::Do(DoCommandFlags{flags}.Set(DoCommandFlag::Execute), args...);
			case PlanMode::Post:
				/* The depots connect themselves to the rail or road in front of them. */
				if constexpr (Tcmd == Commands::BuildRailDepot) {
					return Command<Tcmd>::Post(CcRailDepot, args...) ? CommandCost() : CMD_ERROR;
				} else if constexpr (Tcmd == Commands::BuildRoadDepot) {
					return Command<Tcmd>::Post(CcRoadDepot, args...) ? CommandCost() : CMD_ERROR;
				} else {
					return Command<Tcmd>::Post(args...) ? CommandCost() : CMD_ERROR;
				}
		}
		return CMD_ERROR;
	}, PlanArgs<Tcmd>(data));
}

/** Test, build or send a planned construction. */
static CommandCost RunPlanObject(PlanMode mode, const PlanObject &o)
{
	switch (o.kind) {
		case PlanObjectKind::Bridge: return RunPlanArgs<Commands::BuildBridge>(mode, o.args);
		case PlanObjectKind::Tunnel: return RunPlanArgs<Commands::BuildTunnel>(mode, o.args);
		case PlanObjectKind::RailRamp: return RunPlanArgs<Commands::BuildLayerTunnel>(mode, o.args);
		case PlanObjectKind::RoadRamp: return RunPlanArgs<Commands::BuildLayerRoadTunnel>(mode, o.args);
		case PlanObjectKind::AutoTunnel: return RunPlanArgs<Commands::BuildAutoTunnel>(mode, o.args);
		case PlanObjectKind::AutoViaduct: return RunPlanArgs<Commands::BuildAutoViaduct>(mode, o.args);
		case PlanObjectKind::RailStation: return RunPlanArgs<Commands::BuildRailStation>(mode, o.args);
		case PlanObjectKind::RoadStop: return RunPlanArgs<Commands::BuildRoadStop>(mode, o.args);
		case PlanObjectKind::RailDepot: return RunPlanArgs<Commands::BuildRailDepot>(mode, o.args);
		case PlanObjectKind::RoadDepot: return RunPlanArgs<Commands::BuildRoadDepot>(mode, o.args);
		case PlanObjectKind::Signal: return RunPlanArgs<Commands::BuildSignal>(mode, o.args);
		case PlanObjectKind::SignalLong: return RunPlanArgs<Commands::BuildSignalLong>(mode, o.args);
		default: return CMD_ERROR;
	}
}

/**
 * Signals cannot be tested before their planned rail is built: tell what they will cost when the rail is in the plan.
 * @param o The planned signals.
 * @param[out] cost Their cost.
 * @return True when all the rail for them is planned.
 */
static bool EstimatePlannedSignals(const PlanObject &o, Money &cost)
{
	if (!IsSignalKind(o.kind)) return false;
	cost = 0;
	for (const auto &[tile, mark] : GetObjectMarks(o)) {
		if ((GetPlannedTracks(o.company, tile) & mark.tracks) != mark.tracks) return false;
		cost += _price[Price::BuildSignals];
	}
	return cost > 0;
}

/**
 * Go through the plan of a company and test or build it.
 * @param company The company.
 * @param mode Test, build or send.
 * @param limit Stop after this many pieces.
 * @return What was built, or can be.
 */
static PlanBuildResult RunBuildPlan(CompanyID company, PlanMode mode, uint limit = UINT_MAX)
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
		if (result.built >= limit) break;
		auto it = _build_plan.find(tile);
		if (it == _build_plan.end()) continue;
		PlanTile &p = it->second;
		for (Track track : p.tracks) {
			if (result.built >= limit) break;
			const CommandCost ret = RunPlan<Commands::BuildRail>(mode, tile, p.railtype, track, false);
			if (ret.Succeeded()) {
				result.built++;
				result.cost += ret.GetCost();
				if (mode != PlanMode::Test) p.tracks.Reset(track);
			} else {
				result.failed++;
			}
		}
		if (p.road.Any() && result.built < limit) {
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

	/* Everything else after the rail and roads it needs, in the order of the kinds. */
	std::vector<PlanObject> objects;
	for (const PlanObject &o : _build_plan_objects) {
		if (o.company == company) objects.push_back(o);
	}
	std::ranges::stable_sort(objects, {}, &PlanObject::kind);
	for (const PlanObject &o : objects) {
		if (result.built >= limit) break;
		const CommandCost ret = RunPlanObject(mode, o);
		Money signal_cost = 0;
		if (ret.Succeeded()) {
			result.built++;
			result.cost += ret.GetCost();
			if (mode != PlanMode::Test) {
				MarkObjectDirty(o);
				std::erase(_build_plan_objects, o);
			}
		} else if (mode == PlanMode::Test && EstimatePlannedSignals(o, signal_cost)) {
			result.built++;
			result.cost += signal_cost;
		} else {
			result.failed++;
		}
	}
	PlanObjectsChanged();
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

/** The plan on its way to the server. */
struct PlanSending {
	CompanyID company; ///< Whose plan.
	uint built = 0; ///< Pieces sent.
	uint idle = 0; ///< Times without anything that could be sent.
};
static std::optional<PlanSending> _plan_sending; ///< The plan being sent, in a network game.

/** Is the plan on its way to the server? */
bool IsPlanBeingSent()
{
	return _plan_sending.has_value();
}

/** Send the next pieces of the plan. */
static const IntervalTimer<TimerWindow> _plan_sending_interval = {std::chrono::milliseconds(PACED_BUILD_INTERVAL), [](auto) {
	if (!_plan_sending.has_value()) return;
	PlanSending &s = *_plan_sending;
	if (!_networking || s.company != _local_company || !Company::IsValidID(s.company)) {
		_plan_sending.reset();
		return;
	}
	if (_pause_mode.Any() && !IsCommandAllowedWhilePaused(Commands::BuildRail)) return;
	const PlanBuildResult r = RunBuildPlan(s.company, PlanMode::Post, PACED_BUILD_PIECES);
	s.built += r.built;
	s.idle = r.built > 0 ? 0 : s.idle + 1;
	if (r.built > 0 || (r.failed > 0 && s.idle < PACED_BUILD_TRIES)) return;
	ShowErrorMessage(GetEncodedString(STR_UL_PLAN_BUILT, s.built, r.failed), {}, WarningLevel::Info);
	_plan_sending.reset();
}};

/**
 * Build the plan of a company: what is built leaves the plan, what cannot be built stays in it.
 * @param company The company; for sending commands this must be the local company.
 * @param at_once Build here at once instead of sending commands; only for tests of the game.
 * @return What was built; nothing yet in a network game, see #IsPlanBeingSent.
 */
PlanBuildResult BuildThePlan(CompanyID company, bool at_once)
{
	if (_networking && !at_once) {
		if (!_plan_sending.has_value()) _plan_sending = PlanSending{company};
		return {};
	}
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
	std::erase_if(_build_plan_objects, [&](const PlanObject &o) {
		if (o.company != company) return false;
		MarkObjectDirty(o);
		return true;
	});
	PlanObjectsChanged();
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
}

/** Throw away every plan, for a new or loaded game. */
void ClearBuildPlan()
{
	_build_plan.clear();
	_build_plan_objects.clear();
	PlanObjectsChanged();
	_build_plan_mode = false;
	_plan_sending.reset();
}
