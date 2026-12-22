/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file auto_route.cpp Find and build a whole tunnel or viaduct, with curves and ramps, along points of the surface.
 *
 * All the rail runs on one level. At both ends straight ramps join it with the surface. Between them the
 * cheapest way is searched: a state is a tile, the direction in which it is entered and the last turn, so
 * two turns to the same side, which trains may not take, never follow each other.
 */

#include "stdafx.h"
#include "auto_route.h"
#include "build_ghost.h"
#include "build_plan.h"
#include "command_func.h"
#include "company_func.h"
#include "error.h"
#include "gfx_func.h"
#include "gui.h"
#include "landscape.h"
#include "rail_cmd.h"
#include "sound_func.h"
#include "strings_func.h"
#include "tilehighlight_func.h"
#include "track_func.h"
#include "tunnelbridge_cmd.h"
#include "tunnelbridge.h"
#include "undo.h"
#include "viewport_func.h"
#include "window_gui.h"
#include "elevated.h"
#include "rock_map.h"
#include "settings_type.h"

#include <chrono>
#include <queue>
#include <set>
#include <unordered_map>

#include "table/strings.h"

#include "safeguards.h"

static constexpr int COST_STRAIGHT = 10; ///< Cost of a straight tile.
static constexpr int COST_DIAGONAL = 7; ///< Cost of a tile of diagonal rail.
static constexpr int COST_CURVE = 5; ///< Extra cost where a curve starts.
static constexpr int COST_LEVEL = 30; ///< Cost of each level at each end, more than its two tiles.
static constexpr int SEARCH_MARGIN = 24; ///< Tiles around the points where a way is searched.
static constexpr uint SEARCH_BUDGET = 150'000; ///< States looked at for one route, over all levels.

/** A state of the search: a tile, how it is entered and the last turn. */
struct RouteState {
	TileIndex tile; ///< Tile of the surface.
	DiagDirection dir; ///< Direction in which it is entered.
	uint8_t turn; ///< Last turn: 0 none, 1 left, 2 right.

	uint64_t Key() const { return static_cast<uint64_t>(this->tile.base()) * 12 + to_underlying(this->dir) * 3 + this->turn; }
	static RouteState FromKey(uint64_t key) { return {TileIndex(static_cast<uint32_t>(key / 12)), static_cast<DiagDirection>(key % 12 / 3), static_cast<uint8_t>(key % 3)}; }
};

/** What is known of a state. */
struct RouteNode {
	int cost; ///< Cheapest cost so far.
	uint64_t parent; ///< State before it, or its own key at the start of a leg.
};

using RouteLeg = std::unordered_map<uint64_t, RouteNode>;

/** The ramps of one end in one direction. */
struct RouteEnd {
	std::vector<PlacedPiece> ramps; ///< The ramps.
	std::vector<TileIndex> tiles; ///< Tiles of the surface they stand on or below.
	TileIndex joint = INVALID_TILE; ///< Start: the first tile after the ramps. End: the first tile of the ramps on the way.
};

/** The search of a route on one level. */
class RouteSearch {
public:
	RouteSearch(const std::vector<TileIndex> &points, RailType railtype, int level, bool viaduct, uint &budget, std::unordered_map<uint32_t, bool> &free_tiles) :
		points(points), railtype(railtype), level(level), viaduct(viaduct), budget(budget), free_tiles(free_tiles)
	{
		this->x0 = this->y0 = INT_MAX;
		for (TileIndex t : points) {
			this->x0 = std::min<int>(this->x0, TileX(t));
			this->y0 = std::min<int>(this->y0, TileY(t));
			this->x1 = std::max<int>(this->x1, TileX(t));
			this->y1 = std::max<int>(this->y1, TileY(t));
		}
		this->x0 = std::max(1, this->x0 - SEARCH_MARGIN);
		this->y0 = std::max(1, this->y0 - SEARCH_MARGIN);
		this->x1 = std::min<int>(Map::MaxX() - 1, this->x1 + SEARCH_MARGIN);
		this->y1 = std::min<int>(Map::MaxY() - 1, this->y1 + SEARCH_MARGIN);
	}

	/** Find the ramps of both ends. @return An error when an end has no ramp in any direction. */
	StringID FindEnds()
	{
		for (bool start : {true, false}) {
			const TileIndex tile = start ? this->points.front() : this->points.back();
			auto &ends = start ? this->starts : this->ends;
			StringID error = STR_ERROR_AUTO_ROUTE_NONE;
			bool any = false;
			/* Where rail already leads to the tile, continue it. */
			const DiagDirection joined = FindLayerTunnelDirection(tile, TransportType::Rail, RoadTramType::Road);
			for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
				ends[to_underlying(d)] = {};
				const DiagDirection away = start ? d : ReverseDiagDir(d);
				if (joined != DiagDirection::Invalid && joined != away) continue;
				const StringID e = this->FindEnd(tile, away, ends[to_underlying(d)]);
				if (e == INVALID_STRING_ID) {
					any = true;
					/* The rail joins the end of the ramps from the last tile of them. */
					if (!start) ends[to_underlying(d)].joint = ends[to_underlying(d)].tiles.back();
				} else {
					ends[to_underlying(d)] = {};
					error = e;
				}
			}
			if (!any) return error;
		}
		return INVALID_STRING_ID;
	}

	/**
	 * Find the cheapest way.
	 * @param only_start Leave the start only in this direction, or in any when invalid.
	 * @param only_end Arrive at the end only in this direction, or in any when invalid.
	 * @param[out] route Where to put the pieces.
	 * @return The cost, or INT_MAX when there is none.
	 */
	int Find(DiagDirection only_start, DiagDirection only_end, AutoRoute &route)
	{
		std::vector<std::pair<RouteState, int>> sources;
		this->blocked = {this->points.front(), this->points.back()};
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			const RouteEnd &e = this->starts[to_underlying(d)];
			if (e.joint == INVALID_TILE || (only_start != DiagDirection::Invalid && d != only_start)) continue;
			sources.push_back({{e.joint, d, 0}, 0});
			if (only_start != DiagDirection::Invalid) this->blocked.insert(e.tiles.begin(), e.tiles.end());
		}
		if (only_end != DiagDirection::Invalid) {
			const auto &tiles = this->ends[to_underlying(only_end)].tiles;
			this->blocked.insert(tiles.begin(), tiles.end());
		}
		this->only_end = only_end;

		std::vector<RouteLeg> legs;
		for (size_t i = 1; i < this->points.size(); i++) {
			legs.emplace_back();
			sources = this->SearchLeg(sources, this->points[i], i + 1 == this->points.size(), legs.back());
			if (sources.empty()) return INT_MAX;
		}

		/* Back from the end to the start. */
		auto best = std::ranges::min_element(sources, {}, &std::pair<RouteState, int>::second);
		std::vector<RouteState> way{best->first};
		for (size_t i = legs.size(); i-- > 0;) {
			for (;;) {
				const uint64_t key = way.back().Key();
				const uint64_t parent = legs[i].at(key).parent;
				if (parent == key) break;
				way.push_back(RouteState::FromKey(parent));
			}
		}
		std::ranges::reverse(way);

		const RouteEnd &start = this->starts[to_underlying(way.front().dir)];
		const RouteEnd &end = this->ends[to_underlying(way.back().dir)];
		route.pieces = start.ramps;
		route.pieces.insert(route.pieces.end(), end.ramps.begin(), end.ramps.end());
		route.curves = 0;
		route.level = this->level;

		/* No tile may be used twice, except where straight rails cross. */
		std::map<TileIndex, TrackBits> used;
		for (const RouteEnd *e : {&start, &end}) {
			for (TileIndex t : e->tiles) {
				if (used.contains(t)) return INT_MAX;
				used[t] = TRACK_BIT_ALL;
			}
		}
		const uint layer = GetLevelLayer(this->level);
		for (size_t i = 0; i + 1 < way.size(); i++) {
			const TileIndex t = way[i].tile;
			Track track = Track::Invalid;
			for (Trackdir td : DiagdirReachesTrackdirs(way[i].dir)) {
				if (TrackdirToExitdir(td) == way[i + 1].dir) track = TrackdirToTrack(td);
			}
			if (track == Track::Invalid) return INT_MAX;
			if (auto it = used.find(t); it != used.end()) {
				const bool crossing = (it->second == TrackBits{Track::X} && track == Track::Y) || (it->second == TrackBits{Track::Y} && track == Track::X);
				if (!crossing) return INT_MAX;
			}
			used[t].Set(track);
			if (way[i].dir != way[i + 1].dir) route.curves++;
			SectionPiece p;
			p.kind = SectionPieceKind::Rail;
			p.railtype = this->railtype;
			p.track = track;
			route.pieces.emplace_back(p, TileOnLayer(t, layer));
		}
		return best->second;
	}

	/** Can ramps leave the start in this direction? */
	bool HasStart(DiagDirection d) const { return this->starts[to_underlying(d)].joint != INVALID_TILE; }
	/** Can ramps arrive at the end in this direction? */
	bool HasEnd(DiagDirection d) const { return this->ends[to_underlying(d)].joint != INVALID_TILE; }

private:
	const std::vector<TileIndex> &points; ///< Tiles of the surface to pass.
	RailType railtype; ///< Type of the rail.
	int level; ///< Level of the rail.
	bool viaduct; ///< Whether it goes up and not down.
	uint &budget; ///< States that may still be looked at.
	std::unordered_map<uint32_t, bool> &free_tiles; ///< Whether rail can be built on a tile of the level, once known.
	int x0, y0, x1 = 0, y1 = 0; ///< Where a way is searched.
	std::array<RouteEnd, 4> starts; ///< Ramps at the start, by the direction in which they are left.
	std::array<RouteEnd, 4> ends; ///< Ramps at the end, by the direction in which they are entered.
	std::set<TileIndex> blocked; ///< Tiles the rail may not use.
	DiagDirection only_end = DiagDirection::Invalid; ///< The only direction to arrive, if any.

	/** Find the ramps from a tile of the surface to the level, in one direction. */
	StringID FindEnd(TileIndex tile, DiagDirection away, RouteEnd &end)
	{
		const int z = GetTileZ(tile);
		const int count = std::abs(this->level - z);
		TileIndex t = tile;
		for (int k = 0; k < count; k++) {
			const TileIndex next = TileAddByDiagDir(t, away);
			if (!IsValidTile(next) || !IsInnerTile(next) || !IsInnerTile(t)) return STR_ERROR_TUNNEL_THROUGH_MAP_BORDER;
			SectionPiece p;
			p.kind = SectionPieceKind::RailRamp;
			p.railtype = this->railtype;
			TileIndex upper;
			if (this->viaduct) {
				/* From the upper end, that points back down. */
				p.direction = ReverseDiagDir(away);
				upper = TileOnLayer(next, GetLevelLayer(z + k + 1));
			} else {
				p.direction = away;
				upper = k == 0 ? t : TileOnLayer(t, GetLevelLayer(z - k));
			}
			const CommandCost ret = Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Auto, upper, this->railtype, p.direction);
			if (ret.Failed()) return ret.GetErrorMessage() == INVALID_STRING_ID ? STR_ERROR_AUTO_ROUTE_NONE : ret.GetErrorMessage();
			end.ramps.emplace_back(p, upper);
			end.tiles.push_back(t);
			end.tiles.push_back(next);
			t = TileAddByDiagDir(next, away);
		}
		if (!IsValidTile(t) || !IsInnerTile(t)) return STR_ERROR_TUNNEL_THROUGH_MAP_BORDER;
		end.joint = t;
		return INVALID_STRING_ID;
	}

	/** Can new rail be built on a tile of the level? */
	bool IsFree(TileIndex tile)
	{
		const int x = TileX(tile), y = TileY(tile);
		if (x < this->x0 || y < this->y0 || x > this->x1 || y > this->y1 || this->blocked.contains(tile)) return false;
		auto [it, added] = this->free_tiles.try_emplace(tile.base(), false);
		if (added) {
			const TileIndex t = TileOnLayer(tile, GetLevelLayer(this->level));
			it->second = IsTileType(t, TileType::Rock) && Command<Commands::BuildRail>::Do(DoCommandFlag::Auto, t, this->railtype, Track::X, false).Succeeded();
		}
		return it->second;
	}

	/** The least it can cost from one tile to another. */
	static int Estimate(TileIndex a, TileIndex b)
	{
		const int dx = std::abs(static_cast<int>(TileX(a)) - static_cast<int>(TileX(b)));
		const int dy = std::abs(static_cast<int>(TileY(a)) - static_cast<int>(TileY(b)));
		return 2 * COST_DIAGONAL * std::min(dx, dy) + COST_STRAIGHT * std::abs(dx - dy);
	}

	/**
	 * Search from some states to the next point.
	 * @param sources The states to start from and their cost.
	 * @param target The point.
	 * @param last Whether it is the end, reached through its ramps.
	 * @param[out] leg What was found.
	 * @return The states in which the point was reached and their cost.
	 */
	std::vector<std::pair<RouteState, int>> SearchLeg(const std::vector<std::pair<RouteState, int>> &sources, TileIndex target, bool last, RouteLeg &leg)
	{
		/* The ramps of the end are entered some tiles before it. */
		const int slack = last ? COST_STRAIGHT * 2 * (std::abs(this->level - GetTileZ(target)) + 1) : 0;
		auto is_goal = [&](const RouteState &s) {
			if (!last) return s.tile == target;
			if (this->only_end != DiagDirection::Invalid && s.dir != this->only_end) return false;
			return this->ends[to_underlying(s.dir)].joint == s.tile;
		};

		using Entry = std::pair<int, uint64_t>;
		std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
		auto visit = [&](const RouteState &s, int cost, uint64_t parent) {
			if (!is_goal(s) && !this->IsFree(s.tile)) return;
			auto [it, added] = leg.try_emplace(s.Key(), RouteNode{cost, parent});
			if (!added) {
				if (it->second.cost <= cost) return;
				it->second = {cost, parent};
			}
			open.emplace(cost + std::max(0, Estimate(s.tile, target) - slack), s.Key());
		};
		for (const auto &[s, cost] : sources) visit(s, cost, s.Key());

		std::vector<std::pair<RouteState, int>> found;
		int limit = INT_MAX;
		std::unordered_map<uint64_t, bool> closed;
		while (!open.empty() && this->budget > 0) {
			const auto [estimate, key] = open.top();
			open.pop();
			if (estimate > limit) break;
			if (!closed.try_emplace(key, true).second) continue;
			this->budget--;
			const RouteState s = RouteState::FromKey(key);
			const int cost = leg.at(key).cost;
			if (is_goal(s)) {
				found.emplace_back(s, cost);
				if (last) break;
				/* The cheapest way to this point may leave it badly for the next: keep a few more. */
				limit = std::min(limit, cost + 4 * COST_STRAIGHT);
				continue;
			}
			for (uint8_t turn : {0, 1, 2}) {
				if (turn != 0 && turn == s.turn) continue;
				const DiagDirection dir = turn == 0 ? s.dir : ChangeDiagDir(s.dir, turn == 1 ? DiagDirDiff::Left90 : DiagDirDiff::Right90);
				const int step = turn == 0 ? COST_STRAIGHT + (s.turn != 0 ? COST_CURVE : 0) : COST_DIAGONAL + (s.turn == 0 ? COST_CURVE : 0);
				visit({TileAddByDiagDir(s.tile, dir), dir, turn}, cost + step, key);
			}
		}
		return found;
	}
};

/**
 * Find a tunnel or viaduct along some points of the surface.
 * @param points The points; the first and the last must be flat land.
 * @param railtype Type of the rail.
 * @param viaduct Whether to go up and not down.
 * @param further Start searching higher (one level) or deeper (two levels) than usual.
 * @return The pieces to build, or why there is no way.
 */
AutoRoute FindAutoRoute(const std::vector<TileIndex> &points, RailType railtype, bool viaduct, bool further)
{
	AutoRoute best;
	best.error = STR_ERROR_AUTO_ROUTE_NONE;
	if (points.size() < 2 || points.front() == points.back()) return best;
	for (TileIndex t : {points.front(), points.back()}) {
		if (!IsValidTile(t) || !IsInnerTile(t) || GetTileLayer(t) != MAP_LAYER_SURFACE || GetTileSlope(t) != SLOPE_FLAT) {
			best.error = STR_ERROR_AUTO_TUNNEL_NOT_FLAT;
			return best;
		}
	}

	const int start_z = GetTileZ(points.front());
	const int end_z = GetTileZ(points.back());
	std::vector<int> levels;
	if (viaduct) {
		const int lowest = std::max(start_z, end_z) + 1 + (further ? 1 : 0);
		for (int l = lowest; l < lowest + 8; l++) levels.push_back(l);
	} else {
		const int highest = std::min(start_z, end_z) - (further ? 4 : 2);
		for (int l = highest; l > highest - 4; l--) levels.push_back(l);
		if (!further) levels.push_back(highest + 1);
	}

	int best_cost = INT_MAX;
	uint budget = SEARCH_BUDGET;
	for (int level : levels) {
		if (!IsValidUndergroundLevel(level)) continue;
		const int extra = COST_LEVEL * (std::abs(level - start_z) + std::abs(level - end_z));
		if (best_cost != INT_MAX && extra >= best_cost) break;
		std::unordered_map<uint32_t, bool> free_tiles;
		RouteSearch search(points, railtype, level, viaduct, budget, free_tiles);
		if (const StringID error = search.FindEnds(); error != INVALID_STRING_ID) {
			if (best_cost == INT_MAX) best.error = error;
			continue;
		}
		AutoRoute route;
		int cost = search.Find(DiagDirection::Invalid, DiagDirection::Invalid, route);
		if (cost == INT_MAX) {
			/* The way may have run into its own ramps: try each pair of directions, keeping clear of them. */
			for (DiagDirection s = DiagDirection::Begin; s < DiagDirection::End; s++) {
				if (!search.HasStart(s)) continue;
				for (DiagDirection e = DiagDirection::Begin; e < DiagDirection::End; e++) {
					if (!search.HasEnd(e)) continue;
					AutoRoute other;
					const int c = search.Find(s, e, other);
					if (c < cost) {
						cost = c;
						route = std::move(other);
					}
				}
			}
		}
		if (cost == INT_MAX || cost + extra >= best_cost) continue;
		best_cost = cost + extra;
		best = std::move(route);
		if (!viaduct) break; // A tunnel goes no deeper than needed.
	}
	return best;
}

/** The points the player marked, and the preview. */
struct AutoRouteTool {
	std::vector<TileIndex> points; ///< The points, on the surface.
	TileIndex hover = INVALID_TILE; ///< Tile of the last preview.
	bool further = false; ///< Whether Ctrl was held for it.
	bool viaduct = false; ///< Whether it was for a viaduct.
	bool shown = false; ///< Whether there is a preview.
	std::chrono::steady_clock::time_point next{}; ///< Not before this time another preview is made.
};
static AutoRouteTool _auto_route;

/** Forget the points and the preview. */
void AutoRouteReset()
{
	if (_auto_route.shown) ClearBuildGhost();
	_auto_route = {};
}

/** The points with another one at the end, when it is not the last already. */
static std::vector<TileIndex> RoutePointsTo(TileIndex tile)
{
	std::vector<TileIndex> points = _auto_route.points;
	if (points.empty() || points.back() != tile) points.push_back(tile);
	return points;
}

/**
 * The player clicked with the tool: mark a point, or build when it is the last one again.
 * @param tile The tile.
 * @param railtype Type of the rail.
 * @param viaduct Whether to build a viaduct and not a tunnel.
 */
void AutoRouteClick(TileIndex tile, RailType railtype, bool viaduct)
{
	tile = TileOnLayer(tile, MAP_LAYER_SURFACE);
	if (_auto_route.viaduct != viaduct) AutoRouteReset();
	_auto_route.viaduct = viaduct;
	_auto_route.hover = INVALID_TILE;
	_auto_route.next = {};
	const int x = TileX(tile) * TILE_SIZE, y = TileY(tile) * TILE_SIZE;
	const StringID title = viaduct ? STR_ERROR_CAN_T_BUILD_VIADUCT_HERE : STR_ERROR_CAN_T_BUILD_TUNNEL_HERE;

	auto &points = _auto_route.points;
	if (points.empty()) {
		if (GetTileSlope(tile) != SLOPE_FLAT) {
			ShowErrorMessage(GetEncodedString(title), GetEncodedString(STR_ERROR_AUTO_TUNNEL_NOT_FLAT), WarningLevel::Info, x, y);
			return;
		}
		points.push_back(tile);
		return;
	}
	if (points.back() != tile) {
		points.push_back(tile);
		return;
	}
	if (points.size() < 2) return;

	const AutoRoute route = FindAutoRoute(points, railtype, viaduct, IsCtrlPressed());
	if (route.pieces.empty()) {
		ShowErrorMessage(GetEncodedString(title), GetEncodedString(route.error), WarningLevel::Info, x, y);
		return;
	}
	const SectionPasteResult estimate = EstimatePieces(route.pieces);
	if (IsShiftPressed()) {
		ShowErrorMessage(GetEncodedString(STR_MESSAGE_ESTIMATED_COST, estimate.cost), {}, WarningLevel::Info, x, y);
		return;
	}
	if (!_build_plan_mode && estimate.cost > GetAvailableMoney(_local_company)) {
		ShowErrorMessage(GetEncodedString(title), GetEncodedString(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, estimate.cost), WarningLevel::Info, x, y);
		return;
	}
	{
		UndoGroup undo_group;
		BuildPieces(route.pieces);
	}
	if (_settings_client.sound.confirm) SndPlayTileFx(SND_20_CONSTRUCTION_RAIL, tile);
	AutoRouteReset();
}

/**
 * Update the preview while the tool is in hand.
 * @param w The window of the tool.
 * @param railtype Type of the rail.
 * @param viaduct Whether to build a viaduct and not a tunnel.
 */
void AutoRouteHover(Window *w, RailType railtype, bool viaduct)
{
	if (_auto_route.viaduct != viaduct) AutoRouteReset();
	_auto_route.viaduct = viaduct;
	if (_auto_route.points.empty() || _thd.drawstyle == HT_NONE) return;

	const TileIndex tile = TileOnLayer(TileVirtXY(_thd.pos.x, _thd.pos.y), MAP_LAYER_SURFACE);
	const bool further = IsCtrlPressed();
	const auto now = std::chrono::steady_clock::now();
	if ((tile == _auto_route.hover && further == _auto_route.further) || now < _auto_route.next) return;
	_auto_route.hover = tile;
	_auto_route.further = further;

	const std::vector<TileIndex> points = RoutePointsTo(tile);
	BuildGhost ghost;
	const AutoRoute route = points.size() < 2 ? AutoRoute{} : FindAutoRoute(points, railtype, viaduct, further);
	const SectionPasteResult estimate = EstimatePieces(route.pieces);
	AddGhostPieces(ghost, route.pieces, std::vector<bool>(route.pieces.size(), true));
	for (TileIndex t : points) {
		GhostMark &m = ghost[TileOnLayer(t, _view_layer)];
		m.solid = true;
		if (points.size() >= 2 && route.pieces.empty()) m.ok = false;
	}
	SetBuildGhost(std::move(ghost));
	_auto_route.shown = true;

	if (points.size() < 2) {
		GuiShowTooltips(w, GetEncodedString(STR_AUTO_ROUTE_FIRST_POINT), TooltipCloseCondition::ExitViewport);
	} else if (route.pieces.empty()) {
		GuiShowTooltips(w, GetEncodedString(STR_AUTO_ROUTE_ERROR, route.error), TooltipCloseCondition::ExitViewport);
	} else {
		GuiShowTooltips(w, GetEncodedString(tile == _auto_route.points.back() ? STR_AUTO_ROUTE_READY : STR_AUTO_ROUTE_PREVIEW, route.level, estimate.cost), TooltipCloseCondition::ExitViewport);
	}
	/* A long search must not hold up the game: rest five times as long as it took. */
	_auto_route.next = std::chrono::steady_clock::now() + (std::chrono::steady_clock::now() - now) * 5;
}
