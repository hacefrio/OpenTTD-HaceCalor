/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file undo.cpp Undo the last things the player built.
 *
 * Before a command that builds runs, the tiles it can touch are looked at; after it ran, they are looked
 * at again. What is new on them (and of the player) is what undoing removes: rail that was already there,
 * or that someone else built, stays.
 */

#include "stdafx.h"
#include "undo.h"
#include "gameplay_cmd.h"
#include "construction_hooks.h"
#include "command_func.h"
#include "company_func.h"
#include "map_func.h"
#include "rail_map.h"
#include "road_map.h"
#include "station_map.h"
#include "tunnelbridge_map.h"
#include "tunnel_map.h"
#include "bridge_map.h"
#include "rail_cmd.h"
#include "road_cmd.h"
#include "station_cmd.h"
#include "tunnelbridge_cmd.h"
#include "landscape_cmd.h"
#include "network/network.h"
#include "core/backup_type.hpp"
#include "error.h"
#include "landscape.h"
#include "strings_func.h"
#include "window_func.h"
#include "underground_tutorial.h"
#include "misc/endian_buffer.hpp"
#include "texteff.hpp"

#include "table/strings.h"

#include "company_base.h"

#include "safeguards.h"

/** What a tile had, as far as undoing cares. */
struct UndoTileState {
	TileIndex tile = INVALID_TILE; ///< The tile.
	bool stored = false; ///< Whether the tile exists; underground tiles exist only once something is there.
	TileType type = TileType::Clear; ///< Type of the tile.
	TrackBits tracks{}; ///< Plain rail, or the rail of a level crossing.
	TrackBits signal_tracks{}; ///< Tracks with signals.
	std::array<RoadBits, 2> road{}; ///< Road and tram pieces.
	bool depot = false; ///< A rail or road depot.
	bool rail_station = false; ///< A rail station tile.
	bool road_stop = false; ///< A bus or lorry stop.
	RoadStopType stop_type = RoadStopType::Bus; ///< Type of the stop.
	bool head = false; ///< An end of a tunnel, bridge or ramp.
	Owner owner = INVALID_OWNER; ///< Owner of what is built.
};

/** Look at a tile. */
static UndoTileState CaptureTile(TileIndex t)
{
	UndoTileState s;
	s.tile = t;
	s.stored = Map::IsStored(t);
	if (!s.stored) return s;
	s.type = GetTileType(t);
	switch (s.type) {
		case TileType::Railway:
			s.owner = GetTileOwner(t);
			if (IsRailDepot(t)) {
				s.depot = true;
				break;
			}
			s.tracks = GetTrackBits(t);
			if (HasSignals(t)) {
				for (Track track : s.tracks) {
					if (HasSignalOnTrack(t, track)) s.signal_tracks.Set(track);
				}
			}
			break;

		case TileType::Road:
			if (IsRoadDepot(t)) {
				s.depot = true;
				s.owner = GetTileOwner(t);
				break;
			}
			if (IsLevelCrossing(t)) {
				s.tracks = TrackBits{GetCrossingRailTrack(t)};
				s.owner = GetTileOwner(t);
			}
			for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
				if (!HasTileRoadType(t, rtt)) continue;
				s.road[to_underlying(rtt)] = GetAnyRoadBits(t, rtt); // Also on a level crossing.
				if (s.owner == INVALID_OWNER) s.owner = GetRoadOwner(t, rtt);
			}
			break;

		case TileType::Station:
			s.owner = GetTileOwner(t);
			s.rail_station = IsRailStation(t);
			s.road_stop = IsStationRoadStop(t);
			if (s.road_stop) s.stop_type = GetRoadStopType(t);
			break;

		case TileType::TunnelBridge:
			s.owner = GetTileOwner(t);
			s.head = true;
			break;

		default: break;
	}
	return s;
}

/** One step of undoing. */
enum class UndoKind : uint8_t {
	RemoveSignal, ///< Remove the signals of a track.
	RemoveRailStation, ///< Remove a rail station tile.
	RemoveRoadStop, ///< Remove a bus or lorry stop.
	ClearTile, ///< Demolish a depot, bridge, tunnel or ramp.
	RemoveRail, ///< Remove a track.
	RemoveRoad, ///< Remove road pieces.
};

/** One thing to remove. */
struct UndoAction {
	UndoKind kind; ///< What to do.
	TileIndex tile; ///< Where.
	Track track = Track::Invalid; ///< The track of rail and signals.
	RoadBits bits{}; ///< The road pieces.
	RoadTramType rtt = RoadTramType::Road; ///< Road or tram.
	RoadStopType stop_type = RoadStopType::Bus; ///< Type of a stop.
	bool flag = false; ///< Rail station: keep the rail; road stop: remove the road too.
};

/** Something the player built, that can be undone. */
struct UndoEntry {
	CompanyID company; ///< Who built it.
	Money cost = 0; ///< What it cost.
	std::vector<UndoAction> actions; ///< How to remove it.
	std::vector<std::pair<Commands, CommandDataBuffer>> commands{}; ///< How to build it again.
};

static constexpr size_t UNDO_MAX_ENTRIES = 30; ///< Things that can be undone, the oldest is forgotten.
static constexpr uint UNDO_MAX_TILES = 250'000; ///< A command touching more tiles is not remembered.

static std::vector<UndoEntry> _undo_stack; ///< What can be undone, the last at the back.
static std::vector<UndoEntry> _redo_stack; ///< What was undone and can be built again, the last at the back.
static bool _redoing = false; ///< Whether something undone is being built again now.
static CommandDataBuffer _undo_before_args; ///< The arguments of the running command.
static std::vector<UndoTileState> _undo_before; ///< The tiles before the running command.
static uint _undo_group_depth = 0; ///< Above zero while one action of the player sends many commands.
static bool _undo_group_started = false; ///< Whether the open group already has its entry on the stack.

/**
 * Add the tiles of a rectangle, on the level of its corners.
 * @param tiles Where to add them.
 * @param a One corner.
 * @param b The opposite corner, on the same level.
 * @param extra Tiles to add to the far side, in both directions.
 */
static void AddRect(std::vector<TileIndex> &tiles, TileIndex a, TileIndex b, uint extra = 0)
{
	if (a >= Map::TotalSize() || b >= Map::TotalSize()) return;
	const uint layer = GetTileLayer(a);
	const TileIndex sa = TileOnLayer(a, MAP_LAYER_SURFACE);
	const TileIndex sb = TileOnLayer(b, MAP_LAYER_SURFACE);
	const uint x0 = std::min(TileX(sa), TileX(sb));
	const uint y0 = std::min(TileY(sa), TileY(sb));
	const uint x1 = std::min(std::max(TileX(sa), TileX(sb)) + extra, Map::MaxX());
	const uint y1 = std::min(std::max(TileY(sa), TileY(sb)) + extra, Map::MaxY());
	if (static_cast<uint64_t>(x1 - x0 + 1) * (y1 - y0 + 1) > UNDO_MAX_TILES) return;
	for (uint y = y0; y <= y1; y++) {
		for (uint x = x0; x <= x1; x++) tiles.push_back(TileOnLayer(TileXY(x, y), layer));
	}
}

/**
 * The tiles a command can build on.
 * @param cmd The command.
 * @param data Its arguments.
 * @return The tiles; empty when they are too many.
 */
static std::vector<TileIndex> GetCommandTiles(Commands cmd, const CommandDataBuffer &data)
{
	std::vector<TileIndex> tiles;
	switch (cmd) {
		case Commands::BuildRailLong: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRailLong>::Args>(data);
			AddRect(tiles, std::get<1>(args), std::get<0>(args));
			break;
		}
		case Commands::BuildSignalLong: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildSignalLong>::Args>(data);
			AddRect(tiles, std::get<0>(args), std::get<1>(args));
			break;
		}
		case Commands::BuildRoadLong: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRoadLong>::Args>(data);
			AddRect(tiles, std::get<1>(args), std::get<0>(args));
			break;
		}
		case Commands::BuildBridge: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildBridge>::Args>(data);
			AddRect(tiles, std::get<1>(args), std::get<0>(args));
			break;
		}
		case Commands::BuildRailStation: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRailStation>::Args>(data);
			const uint size = std::max<uint>(std::get<3>(args), std::get<4>(args));
			const TileIndex t = std::get<0>(args);
			AddRect(tiles, t, t, size == 0 ? 0 : size - 1);
			break;
		}
		case Commands::BuildRoadStop: {
			auto args = EndianBufferReader::ToValue<CommandTraits<Commands::BuildRoadStop>::Args>(data);
			const uint size = std::max<uint>(std::get<1>(args), std::get<2>(args));
			const TileIndex t = std::get<0>(args);
			AddRect(tiles, t, t, size == 0 ? 0 : size - 1);
			break;
		}
		case Commands::BuildAutoTunnel:
		case Commands::BuildAutoViaduct: {
			/* On the line between both ends, on any level that such a tunnel or viaduct can use. */
			auto [start, end] = EndianBufferReader::ToValue<std::tuple<TileIndex, TileIndex>>(data);
			AddRect(tiles, start, end);
			if (tiles.empty() || start >= Map::Size() || end >= Map::Size()) break;
			if (start > end) std::ranges::reverse(tiles);
			const std::vector<TileIndex> line = tiles;
			int low = INT_MAX, high = INT_MIN;
			for (TileIndex t : line) {
				low = std::min(low, GetTileZ(t));
				high = std::max(high, GetTileMaxZ(t));
			}
			const bool viaduct = cmd == Commands::BuildAutoViaduct;
			for (int level = viaduct ? low : low - 8; level <= (viaduct ? high + 6 : high); level++) {
				if (!IsValidUndergroundLevel(level)) continue;
				for (TileIndex t : line) tiles.push_back(TileOnLayer(t, GetLevelLayer(level)));
			}
			break;
		}
		default: {
			/* The other commands build on the tile they get first. */
			auto [tile] = EndianBufferReader::ToValue<std::tuple<TileIndex>>(data);
			if (tile < Map::TotalSize()) tiles.push_back(tile);
			break;
		}
	}
	return tiles;
}

/**
 * Before a command of the player that builds: look at the tiles it can touch.
 * @param cmd The command.
 * @param args Its arguments.
 */
void UndoBeforeCommand(Commands cmd, const CommandDataBuffer &args)
{
	_undo_before.clear();
	_undo_before_args = args;
	if (_networking || !Company::IsValidID(_local_company)) return;
	for (TileIndex t : GetCommandTiles(cmd, args)) _undo_before.push_back(CaptureTile(t));
}

/**
 * The player built something, or sent it to the server: tell the tutorial.
 * @param cmd The command.
 * @param args Its arguments.
 */
void NotePlayerBuild(Commands cmd, const CommandDataBuffer &args)
{
	if (!Company::IsValidID(_local_company)) return;
	const std::vector<TileIndex> tiles = GetCommandTiles(cmd, args);
	if (!tiles.empty()) NoteTutorialBuild(cmd, tiles.front());
}

/**
 * Find what is new on a tile, of the company, and how to remove it.
 * @param b The tile before.
 * @param a The tile after.
 * @param company The company that built.
 * @param[out] actions Where to add the steps.
 */
static void DiffTile(const UndoTileState &b, const UndoTileState &a, CompanyID company, std::vector<UndoAction> &actions)
{
	if (!a.stored || a.owner != company) return;
	const TileIndex t = a.tile;

	if (a.head && !b.head) {
		actions.push_back({UndoKind::ClearTile, t});
		return;
	}
	if (a.rail_station && !b.rail_station) {
		actions.push_back({UndoKind::RemoveRailStation, t, Track::Invalid, {}, RoadTramType::Road, RoadStopType::Bus, b.tracks.Any()});
		return;
	}
	if (a.road_stop && !b.road_stop) {
		const bool had_road = b.road[0].Any() || b.road[1].Any();
		actions.push_back({UndoKind::RemoveRoadStop, t, Track::Invalid, {}, RoadTramType::Road, a.stop_type, !had_road});
		return;
	}
	if (a.depot && !b.depot) {
		actions.push_back({UndoKind::ClearTile, t});
		return;
	}

	for (Track track : a.tracks) {
		if (!b.tracks.Test(track)) {
			actions.push_back({UndoKind::RemoveRail, t, track});
		} else if (a.signal_tracks.Test(track) && !b.signal_tracks.Test(track)) {
			actions.push_back({UndoKind::RemoveSignal, t, track});
		}
	}
	for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
		RoadBits added = a.road[to_underlying(rtt)];
		added.Reset(b.road[to_underlying(rtt)]);
		if (added.Any() && a.type == TileType::Road) actions.push_back({UndoKind::RemoveRoad, t, Track::Invalid, added, rtt});
	}
}

/**
 * After a command of the player that builds: remember what it built.
 * @param cmd The command.
 * @param result The result of the command.
 */
void UndoAfterCommand(Commands cmd, const CommandCost &result)
{
	std::vector<UndoTileState> before = std::move(_undo_before);
	_undo_before.clear();
	if (before.empty() || result.Failed()) return;

	std::vector<UndoAction> actions;
	for (const UndoTileState &b : before) DiffTile(b, CaptureTile(b.tile), _local_company, actions);
	if (actions.empty()) return;
	/* After building something else, what was undone before cannot come back. */
	if (!_redoing) _redo_stack.clear();

	if (_undo_group_depth > 0 && _undo_group_started && !_undo_stack.empty() && _undo_stack.back().company == _local_company) {
		UndoEntry &e = _undo_stack.back();
		e.actions.insert(e.actions.end(), actions.begin(), actions.end());
		e.cost += result.GetCost();
		e.commands.emplace_back(cmd, std::move(_undo_before_args));
	} else {
		_undo_stack.push_back({_local_company, result.GetCost(), std::move(actions), {{cmd, std::move(_undo_before_args)}}});
		if (_undo_stack.size() > UNDO_MAX_ENTRIES) _undo_stack.erase(_undo_stack.begin());
		if (_undo_group_depth > 0) _undo_group_started = true;
	}
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
}

/** Start one action of the player that sends many commands: they are undone together. */
void UndoBeginGroup()
{
	if (_undo_group_depth++ == 0) _undo_group_started = false;
}

/** End the action started with #UndoBeginGroup. */
void UndoEndGroup()
{
	if (_undo_group_depth > 0) _undo_group_depth--;
}

/** Forget everything, for a new or loaded game. */
void ClearUndo()
{
	_undo_stack.clear();
	_redo_stack.clear();
	_undo_before.clear();
	_undo_group_depth = 0;
	_undo_group_started = false;
}

/**
 * How many things of the local company can be undone.
 * @return The count.
 */
uint GetUndoCount()
{
	uint count = 0;
	for (const UndoEntry &e : _undo_stack) {
		if (e.company == _local_company) count++;
	}
	return count;
}

/**
 * How many undone things the local company can build again.
 * @return The count.
 */
uint GetRedoCount()
{
	return static_cast<uint>(std::ranges::count(_redo_stack, _local_company, &UndoEntry::company));
}

/** Send one remembered command again. */
template <Commands Tcmd>
static bool RepeatCommandArgs(const CommandDataBuffer &data)
{
	return std::apply([](auto... args) { return Command<Tcmd>::Post(args...); }, EndianBufferReader::ToValue<typename CommandTraits<Tcmd>::Args>(data));
}

/**
 * Send one remembered command again.
 * @param cmd The command.
 * @param data Its arguments.
 * @return Whether it built something.
 */
static bool RepeatCommand(Commands cmd, const CommandDataBuffer &data)
{
	switch (cmd) {
		case Commands::BuildRailLong: return RepeatCommandArgs<Commands::BuildRailLong>(data);
		case Commands::BuildRail: return RepeatCommandArgs<Commands::BuildRail>(data);
		case Commands::BuildRailDepot: return RepeatCommandArgs<Commands::BuildRailDepot>(data);
		case Commands::BuildSignal: return RepeatCommandArgs<Commands::BuildSignal>(data);
		case Commands::BuildSignalLong: return RepeatCommandArgs<Commands::BuildSignalLong>(data);
		case Commands::BuildRoadLong: return RepeatCommandArgs<Commands::BuildRoadLong>(data);
		case Commands::BuildRoad: return RepeatCommandArgs<Commands::BuildRoad>(data);
		case Commands::BuildRoadDepot: return RepeatCommandArgs<Commands::BuildRoadDepot>(data);
		case Commands::BuildRailStation: return RepeatCommandArgs<Commands::BuildRailStation>(data);
		case Commands::BuildRoadStop: return RepeatCommandArgs<Commands::BuildRoadStop>(data);
		case Commands::BuildBridge: return RepeatCommandArgs<Commands::BuildBridge>(data);
		case Commands::BuildTunnel: return RepeatCommandArgs<Commands::BuildTunnel>(data);
		case Commands::BuildLayerTunnel: return RepeatCommandArgs<Commands::BuildLayerTunnel>(data);
		case Commands::BuildLayerRoadTunnel: return RepeatCommandArgs<Commands::BuildLayerRoadTunnel>(data);
		case Commands::BuildAutoTunnel: return RepeatCommandArgs<Commands::BuildAutoTunnel>(data);
		case Commands::BuildAutoViaduct: return RepeatCommandArgs<Commands::BuildAutoViaduct>(data);
		default: return false;
	}
}

/**
 * Build again the last thing that was undone, at its full price. It can be undone again.
 * Only without network, like undoing.
 * @return Whether something was built; otherwise the player is told why not.
 */
bool RedoBuild()
{
	auto fail = [](StringID why) {
		ShowErrorMessage(GetEncodedString(STR_ERROR_REDO_FAILED), GetEncodedString(why), WarningLevel::Info);
		return false;
	};
	if (_networking) return fail(STR_ERROR_UNDO_NOT_IN_NETWORK);
	auto it = std::find_if(_redo_stack.rbegin(), _redo_stack.rend(), [](const UndoEntry &e) { return e.company == _local_company; });
	if (it == _redo_stack.rend()) return fail(STR_ERROR_REDO_NOTHING);

	const UndoEntry entry = *it;
	bool built = false;
	{
		/* It was built, not planned: build it also while the plan is being drawn. */
		AutoRestoreBackup redoing(_redoing, true);
		AutoRestoreBackup plan(_build_plan_mode, false);
		UndoGroup group;
		CostAnimationSum sum;
		for (const auto &[cmd, args] : entry.commands) built |= RepeatCommand(cmd, args);
	}
	if (!built) return fail(STR_ERROR_REDO_BLOCKED);
	_redo_stack.erase(std::next(it).base());
	InvalidateWindowClassesData(WindowClass::UndergroundLayers);
	return true;
}

/**
 * Undo the last thing the company built: remove it and get back most of what it cost.
 * Only without network: what can be undone is known by this player only.
 * @param flags Operation to perform.
 * @param count Things to undo; only 1 is supported.
 * @return The cost (usually money back) or an error.
 */
CommandCost CmdUndoBuild(DoCommandFlags flags, uint8_t count)
{
	if (count != 1) return CMD_ERROR;
	if (_networking) return CommandCost(STR_ERROR_UNDO_NOT_IN_NETWORK);
	auto it = std::find_if(_undo_stack.rbegin(), _undo_stack.rend(), [](const UndoEntry &e) { return e.company == _current_company; });
	if (it == _undo_stack.rend()) return CommandCost(STR_ERROR_UNDO_NOTHING);

	CommandCost total(ExpensesType::Construction);
	uint done = 0;
	std::vector<UndoAction> actions = it->actions;
	std::stable_sort(actions.begin(), actions.end(), [](const UndoAction &x, const UndoAction &y) { return x.kind < y.kind; });
	std::vector<TileIndex> cleared;
	for (const UndoAction &a : actions) {
		if (!IsValidTile(a.tile) && !Map::IsStored(a.tile)) continue;
		CommandCost ret;
		switch (a.kind) {
			case UndoKind::RemoveSignal: ret = Command<Commands::RemoveSignal>::Do(flags, a.tile, a.track); break;
			case UndoKind::RemoveRailStation: ret = Command<Commands::RemoveFromRailStation>::Do(flags, a.tile, a.tile, a.flag); break;
			case UndoKind::RemoveRoadStop: ret = Command<Commands::RemoveRoadStop>::Do(flags, a.tile, 1, 1, a.stop_type, a.flag); break;
			case UndoKind::ClearTile:
				/* Both ends of a bridge or tunnel go with one. */
				if (std::ranges::find(cleared, a.tile) != cleared.end()) continue;
				if (Map::IsStored(a.tile) && IsTileType(a.tile, TileType::TunnelBridge)) {
					cleared.push_back(IsTunnel(a.tile) ? GetOtherTunnelEnd(a.tile) : GetOtherBridgeEnd(a.tile));
				}
				ret = Command<Commands::LandscapeClear>::Do(flags, a.tile);
				break;
			case UndoKind::RemoveRail: ret = Command<Commands::RemoveRail>::Do(flags, a.tile, a.track); break;
			case UndoKind::RemoveRoad: ret = Command<Commands::RemoveRoadPieces>::Do(flags, a.tile, a.bits, a.rtt); break;
		}
		if (ret.Succeeded()) {
			total.AddCost(ret.GetCost());
			done++;
		}
	}
	if (done == 0) return CommandCost(STR_ERROR_UNDO_BLOCKED);

	/* Three quarters of what it cost come back, for the part that could be undone. */
	const Money refund = it->cost * 3 / 4 * static_cast<int64_t>(done) / static_cast<int64_t>(std::max<size_t>(1, it->actions.size()));
	total.AddCost(-refund);

	if (flags.Test(DoCommandFlag::Execute)) {
		_redo_stack.push_back(std::move(*it));
		_undo_stack.erase(std::next(it).base());
		InvalidateWindowClassesData(WindowClass::UndergroundLayers);
	}
	return total;
}
