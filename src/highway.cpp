/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file highway.cpp Build whole highways: two one way roads side by side, with curves, bridges and interchanges.
 *
 * The search moves a pair of tiles, one for each carriageway, over the surface: straight on, around a corner,
 * which takes two by two tiles, or over what is in the way with two bridges next to each other.
 * Both ends of a highway have a piece of road between the carriageways, so vehicles can get on and off and turn around.
 */

#include "stdafx.h"
#include "highway.h"
#include "bridge.h"
#include "bridge_map.h"
#include "build_ghost.h"
#include "build_plan.h"
#include "command_func.h"
#include "company_func.h"
#include "error.h"
#include "gfx_func.h"
#include "gui.h"
#include "landscape.h"
#include "map_func.h"
#include "road_cmd.h"
#include "road_func.h"
#include "road_map.h"
#include "settings_type.h"
#include "sound_func.h"
#include "strings_func.h"
#include "tilehighlight_func.h"
#include "tunnelbridge_cmd.h"
#include "undo.h"
#include "viewport_func.h"
#include "window_gui.h"

#include <chrono>
#include <queue>
#include <set>
#include <unordered_map>

#include "table/strings.h"

#include "safeguards.h"

static constexpr int COST_TILE = 10; ///< Cost of a tile of highway.
static constexpr int COST_TURN = 45; ///< Extra cost of a curve.
static constexpr int COST_SLOPE = 6; ///< Extra cost of a tile on a slope.
static constexpr int COST_BRIDGE = 80; ///< Extra cost of a pair of bridges.
static constexpr int COST_BRIDGE_TILE = 12; ///< Extra cost of each tile of them.
static constexpr int MAX_BRIDGE = 20; ///< Longest bridge: tiles from one end to the other.
static constexpr int HIGHWAY_MARGIN = 24; ///< Tiles around the points where a way is searched.

/** The next tile in a direction, or #INVALID_TILE at the edge of the map. */
static TileIndex Step(TileIndex tile, DiagDirection d, int count = 1)
{
	const TileIndexDiffC diff = TileIndexDiffCByDiagDir(d);
	const int x = static_cast<int>(TileX(tile)) + diff.x * count, y = static_cast<int>(TileY(tile)) + diff.y * count;
	if (x < 1 || y < 1 || x >= static_cast<int>(Map::MaxX()) || y >= static_cast<int>(Map::MaxY())) return INVALID_TILE;
	return TileXY(x, y);
}

static DiagDirection LeftOf(DiagDirection d) { return ChangeDiagDir(d, DiagDirDiff::Left90); }
static DiagDirection RightOf(DiagDirection d) { return ChangeDiagDir(d, DiagDirDiff::Right90); }

/** The road pieces that join two sides of a tile. */
static RoadBits BitsBetween(DiagDirection a, DiagDirection b) { return DiagDirToRoadBits(a) | DiagDirToRoadBits(b); }

/**
 * What to close on a road, so that vehicles only drive in one direction.
 * @param dir The direction in which they may drive.
 * @return The closed direction.
 */
DisallowedRoadDirections GetOneWayFor(DiagDirection dir)
{
	return (dir == DiagDirection::NE || dir == DiagDirection::SE) ? DisallowedRoadDirection::Northbound : DisallowedRoadDirection::Southbound;
}

/** Whether the carriageway on the right is the one that goes forward. */
static bool ForwardIsRight()
{
	return _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
}

/** Whether a new road may use the land of a tile, as far as its type goes; the command knows the rest. */
static bool IsFreeLand(TileIndex tile)
{
	return tile != INVALID_TILE && (IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Trees) || IsTileType(tile, TileType::Object));
}

/** Test a piece of road. */
static CommandCost TestRoad(TileIndex tile, RoadBits bits, RoadType roadtype)
{
	return Command<Commands::BuildRoad>::Do({DoCommandFlag::Auto, DoCommandFlag::NoWater}, tile, bits, roadtype, {}, TownID::Invalid());
}

/** Whether something can be joined to a side of an existing road, or is joined already. */
static bool CanJoinRoad(TileIndex tile, DiagDirection side, RoadType roadtype)
{
	if (tile == INVALID_TILE || !IsNormalRoadTile(tile) || !HasTileRoadType(tile, RoadTramType::Road)) return false;
	if (GetRoadBits(tile, RoadTramType::Road).Any(DiagDirToRoadBits(side))) return true;
	/* A vehicle on it now is no reason: it will be gone. */
	const CommandCost ret = TestRoad(tile, DiagDirToRoadBits(side), roadtype);
	return ret.Succeeded() || ret.GetErrorMessage() == STR_ERROR_ROAD_VEHICLE_IN_THE_WAY;
}

/** Add a piece of road. */
static void AddRoad(std::vector<PlacedPiece> &pieces, TileIndex tile, RoadBits bits, RoadType roadtype, DisallowedRoadDirections one_way = {})
{
	SectionPiece p;
	p.kind = SectionPieceKind::Road;
	p.roadtype = roadtype;
	p.road_bits = bits;
	p.one_way = one_way;
	pieces.emplace_back(p, tile);
}

/** Add a bridge. */
static void AddBridge(std::vector<PlacedPiece> &pieces, TileIndex tile, DiagDirection dir, uint length, BridgeType type, RoadType roadtype)
{
	SectionPiece p;
	p.kind = SectionPieceKind::Bridge;
	p.roadtype = roadtype;
	p.direction = dir;
	p.length = length;
	p.bridge_type = type;
	p.transport = TransportType::Road;
	pieces.emplace_back(p, tile);
}

/** Add the piece that joins an existing road, when it is not there yet. */
static void AddJoin(std::vector<PlacedPiece> &pieces, TileIndex tile, DiagDirection side, RoadType roadtype)
{
	if (!GetRoadBits(tile, RoadTramType::Road).Any(DiagDirToRoadBits(side))) AddRoad(pieces, tile, DiagDirToRoadBits(side), roadtype);
}

/**
 * The fastest bridge that can be built between two tiles.
 * @param from One end.
 * @param dir Direction to the other end.
 * @param length Tiles to the other end.
 * @param roadtype Type of the road.
 * @param[out] cost What it costs.
 * @return The type, or no value when none can be built.
 */
static std::optional<BridgeType> FindBridge(TileIndex from, DiagDirection dir, int length, RoadType roadtype, Money &cost)
{
	const TileIndex to = Step(from, dir, length);
	if (to == INVALID_TILE || !IsFreeLand(from) || !IsFreeLand(to)) return std::nullopt;
	std::optional<BridgeType> best;
	for (uint i = 0; i < MAX_BRIDGES; i++) {
		const BridgeType type = static_cast<BridgeType>(i);
		if (CheckBridgeAvailability(type, length - 1).Failed()) continue;
		if (!best.has_value() || GetBridgeSpec(type)->speed > GetBridgeSpec(*best)->speed) best = type;
	}
	if (!best.has_value()) return std::nullopt;
	const CommandCost ret = Command<Commands::BuildBridge>::Do(DoCommandFlag::Auto, to, from, TransportType::Road, *best, INVALID_RAILTYPE, roadtype);
	if (ret.Failed()) return std::nullopt;
	cost = ret.GetCost();
	return best;
}

/** The two carriageways before their next step. */
struct HighwayState {
	TileIndex left; ///< The next tile of the left one, seen in the direction of the way.
	DiagDirection dir; ///< Direction of the way.

	TileIndex Right() const { return Step(this->left, RightOf(this->dir)); }
	uint64_t Key() const { return static_cast<uint64_t>(this->left.base()) * 4 + to_underlying(this->dir); }
	static HighwayState FromKey(uint64_t key) { return {TileIndex(static_cast<uint32_t>(key / 4)), static_cast<DiagDirection>(key % 4)}; }
};

/** What is known of a state. */
struct HighwayNode {
	int cost; ///< Cheapest cost so far.
	uint64_t parent; ///< State before it, or its own key at the start of a leg.
};

using HighwayLeg = std::unordered_map<uint64_t, HighwayNode>;

/** The search of a highway. */
class HighwaySearch {
public:
	HighwaySearch(const std::vector<TileIndex> &points, RoadType roadtype, uint budget) : points(points), roadtype(roadtype), budget(budget)
	{
		this->x0 = this->y0 = INT_MAX;
		for (TileIndex t : points) {
			this->x0 = std::min<int>(this->x0, TileX(t));
			this->y0 = std::min<int>(this->y0, TileY(t));
			this->x1 = std::max<int>(this->x1, TileX(t));
			this->y1 = std::max<int>(this->y1, TileY(t));
		}
		this->x0 -= HIGHWAY_MARGIN;
		this->y0 -= HIGHWAY_MARGIN;
		this->x1 += HIGHWAY_MARGIN;
		this->y1 += HIGHWAY_MARGIN;
	}

	HighwayPlan Find();

private:
	const std::vector<TileIndex> &points; ///< Tiles to pass.
	RoadType roadtype; ///< Type of the road.
	int x0, y0, x1 = 0, y1 = 0; ///< Where a way is searched.
	uint budget; ///< States that may still be looked at.
	std::unordered_map<uint64_t, bool> fits; ///< Whether a piece of road can be built on a tile, once known.

	/** Can new road be built on a tile? */
	bool Fits(TileIndex tile, RoadBits bits)
	{
		if (tile == INVALID_TILE) return false;
		const int x = TileX(tile), y = TileY(tile);
		if (x < this->x0 || y < this->y0 || x > this->x1 || y > this->y1 || !IsFreeLand(tile)) return false;
		auto [it, added] = this->fits.try_emplace(static_cast<uint64_t>(tile.base()) * 16 + bits.base(), false);
		if (added) it->second = TestRoad(tile, bits, this->roadtype).Succeeded();
		return it->second;
	}

	/** Can both carriageways be built straight here? */
	bool FitsStraight(const HighwayState &s)
	{
		const RoadBits bits = AxisToRoadBits(DiagDirToAxis(s.dir));
		return this->Fits(s.left, bits) && this->Fits(s.Right(), bits);
	}

	/** Extra cost of the slope of a tile. */
	static int SlopeCost(TileIndex tile) { return GetTileSlope(tile) == SLOPE_FLAT ? 0 : COST_SLOPE; }

	/** Can the end of the highway be here, with the road between the carriageways? @param away Direction from the end into the highway. */
	bool FitsEnd(const HighwayState &s, DiagDirection away)
	{
		return this->Fits(s.left, BitsBetween(away, RightOf(s.dir))) && this->Fits(s.Right(), BitsBetween(away, LeftOf(s.dir)));
	}

	/**
	 * Is this the place to end at a point, with a road there or not?
	 * @param s The place.
	 * @param point The point.
	 * @param out Direction out of the highway.
	 */
	bool IsAtEnd(const HighwayState &s, TileIndex point, DiagDirection out)
	{
		const TileIndex right = s.Right();
		if (right == INVALID_TILE) return false;
		if (!IsNormalRoadTile(point)) return (s.left == point || right == point) && this->FitsEnd(s, ReverseDiagDir(out));
		if (Step(s.left, out) != point && Step(right, out) != point) return false;
		return this->FitsEnd(s, ReverseDiagDir(out)) && CanJoinRoad(point, ReverseDiagDir(out), this->roadtype);
	}

	/** The pieces of an end. */
	void AddEnd(std::vector<PlacedPiece> &pieces, const HighwayState &s, TileIndex point, DiagDirection out)
	{
		RoadBits left = BitsBetween(ReverseDiagDir(out), RightOf(s.dir)), right = BitsBetween(ReverseDiagDir(out), LeftOf(s.dir));
		const bool join = IsNormalRoadTile(point);
		if (join) (Step(s.left, out) == point ? left : right).Set(DiagDirToRoadBits(out));
		AddRoad(pieces, s.left, left, this->roadtype);
		AddRoad(pieces, s.Right(), right, this->roadtype);
		if (join) AddJoin(pieces, point, ReverseDiagDir(out), this->roadtype);
	}

	/** The least it can cost from a place to a point. */
	static int Estimate(TileIndex a, TileIndex b)
	{
		return std::max(0, static_cast<int>(DistanceManhattan(a, b)) - 2) * COST_TILE;
	}

	std::vector<std::pair<HighwayState, int>> SearchLeg(const std::vector<std::pair<HighwayState, int>> &sources, TileIndex target, bool last, HighwayLeg &leg);
};

/**
 * Search from some places to the next point.
 * @param sources The places to start from and their cost.
 * @param target The point.
 * @param last Whether it is the end.
 * @param[out] leg What was found.
 * @return The places where the point was reached and their cost.
 */
std::vector<std::pair<HighwayState, int>> HighwaySearch::SearchLeg(const std::vector<std::pair<HighwayState, int>> &sources, TileIndex target, bool last, HighwayLeg &leg)
{
	struct Entry {
		int total; ///< Cost and the least that is still to come.
		int rest; ///< The least that is still to come; the closest one goes first.
		uint64_t key; ///< The place.
		auto operator<=>(const Entry &) const = default;
	};
	std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
	auto visit = [&](const HighwayState &s, int cost, uint64_t parent) {
		if (s.left == INVALID_TILE || s.Right() == INVALID_TILE) return;
		auto [it, added] = leg.try_emplace(s.Key(), HighwayNode{cost, parent});
		if (!added) {
			if (it->second.cost <= cost) return;
			it->second = {cost, parent};
		}
		const int rest = Estimate(s.left, target);
		open.push({cost + rest, rest, s.Key()});
	};
	for (const auto &[s, cost] : sources) visit(s, cost, s.Key());

	std::vector<std::pair<HighwayState, int>> found;
	int limit = INT_MAX;
	std::set<uint64_t> closed;
	while (!open.empty() && this->budget > 0) {
		const Entry e = open.top();
		open.pop();
		if (e.total > limit) break;
		if (!closed.insert(e.key).second) continue;
		this->budget--;
		const HighwayState s = HighwayState::FromKey(e.key);
		const int cost = leg.at(e.key).cost;
		if (last ? this->IsAtEnd(s, target, s.dir) : (s.left == target || s.Right() == target)) {
			found.emplace_back(s, cost);
			if (last) break;
			limit = std::min(limit, cost + 4 * COST_TILE);
			continue;
		}

		const DiagDirection d = s.dir, l = LeftOf(d), r = RightOf(d);
		const TileIndex left = s.left, right = s.Right();
		const TileIndex left2 = Step(left, d), right2 = Step(right, d);
		const HighwayState ahead{left2, d};
		if (left2 == INVALID_TILE || right2 == INVALID_TILE) continue;
		if (this->FitsStraight(s)) visit(ahead, cost + COST_TILE + SlopeCost(left) + SlopeCost(right), e.key);

		/* Around the corner, on two by two tiles: the inner carriageway turns at once, the outer one a tile later. */
		const RoadBits along = AxisToRoadBits(DiagDirToAxis(d)), across = AxisToRoadBits(DiagDirToAxis(l));
		const DiagDirection back = ReverseDiagDir(d);
		if (this->Fits(left, BitsBetween(back, l)) && this->Fits(right, along) && this->Fits(left2, across) && this->Fits(right2, BitsBetween(back, l))) {
			visit({Step(left, l), l}, cost + COST_TILE + COST_TURN, e.key);
		}
		if (this->Fits(right, BitsBetween(back, r)) && this->Fits(left, along) && this->Fits(right2, across) && this->Fits(left2, BitsBetween(back, r))) {
			visit({Step(right2, r), r}, cost + 3 * COST_TILE + COST_TURN, e.key);
		}

		/* Over what is in the way. */
		if (this->FitsStraight(ahead)) continue;
		if (!IsFreeLand(left) || !IsFreeLand(right)) continue;
		for (int k = 2, good = 0; k <= MAX_BRIDGE && good < 2; k++) {
			Money c1, c2;
			if (!FindBridge(left, d, k, this->roadtype, c1).has_value() || !FindBridge(right, d, k, this->roadtype, c2).has_value()) continue;
			good++;
			visit({Step(left, d, k + 1), d}, cost + (k + 1) * COST_TILE + COST_BRIDGE + k * COST_BRIDGE_TILE, e.key);
		}
	}
	return found;
}

/** Find the cheapest highway along the points. */
HighwayPlan HighwaySearch::Find()
{
	HighwayPlan plan;
	plan.error = STR_ERROR_HIGHWAY_NONE;
	const TileIndex start = this->points.front(), end = this->points.back();

	/* The places next to the start, in each direction and with each of the carriageways. */
	std::vector<std::pair<HighwayState, int>> sources;
	std::map<uint64_t, HighwayState> starts;
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		const TileIndex beside = IsNormalRoadTile(start) ? Step(start, d) : start;
		if (beside == INVALID_TILE) continue;
		for (TileIndex left : {beside, Step(beside, LeftOf(d))}) {
			if (left == INVALID_TILE) continue;
			const HighwayState s{left, d};
			if (!this->IsAtEnd(s, start, ReverseDiagDir(d))) continue;
			const HighwayState first{Step(left, d), d};
			if (first.left == INVALID_TILE) continue;
			sources.emplace_back(first, COST_TILE);
			starts.emplace(first.Key(), s);
		}
	}
	if (sources.empty()) {
		plan.error = STR_ERROR_HIGHWAY_START;
		return plan;
	}

	std::vector<HighwayLeg> legs;
	for (size_t i = 1; i < this->points.size(); i++) {
		legs.emplace_back();
		sources = this->SearchLeg(sources, this->points[i], i + 1 == this->points.size(), legs.back());
		if (sources.empty()) return plan;
	}

	/* Back from the end to the start. */
	std::vector<HighwayState> way{std::ranges::min_element(sources, {}, &std::pair<HighwayState, int>::second)->first};
	for (size_t i = legs.size(); i-- > 0;) {
		for (;;) {
			const uint64_t key = way.back().Key(), parent = legs[i].at(key).parent;
			if (parent == key) break;
			way.push_back(HighwayState::FromKey(parent));
		}
	}
	std::ranges::reverse(way);

	const bool right_forward = ForwardIsRight();
	std::vector<PlacedPiece> pieces;
	auto straight = [&](TileIndex tile, DiagDirection dir, bool is_right) {
		AddRoad(pieces, tile, AxisToRoadBits(DiagDirToAxis(dir)), this->roadtype, GetOneWayFor(is_right == right_forward ? dir : ReverseDiagDir(dir)));
	};
	plan.length = 2;
	this->AddEnd(pieces, starts.at(way.front().Key()), start, ReverseDiagDir(way.front().dir));
	for (size_t i = 0; i + 1 < way.size(); i++) {
		const HighwayState &s = way[i], &n = way[i + 1];
		const TileIndex left = s.left, right = s.Right();
		const DiagDirection d = s.dir, back = ReverseDiagDir(d);
		if (n.dir == d) {
			const uint dist = DistanceManhattan(left, n.left);
			plan.length += dist;
			if (dist == 1) {
				straight(left, d, false);
				straight(right, d, true);
				continue;
			}
			plan.bridges++;
			for (TileIndex t : {left, right}) {
				Money cost;
				const auto type = FindBridge(t, d, dist - 1, this->roadtype, cost);
				if (!type.has_value()) return plan;
				AddBridge(pieces, t, d, dist - 1, *type, this->roadtype);
			}
			continue;
		}
		plan.length += 2;
		const bool to_left = n.dir == LeftOf(d);
		const TileIndex inner = to_left ? left : right, outer = to_left ? right : left;
		AddRoad(pieces, inner, BitsBetween(back, n.dir), this->roadtype);
		straight(outer, d, to_left);
		AddRoad(pieces, Step(outer, d), BitsBetween(back, n.dir), this->roadtype);
		straight(Step(inner, d), n.dir, to_left);
	}
	this->AddEnd(pieces, way.back(), end, way.back().dir);

	/* The way may not meet itself. */
	std::set<TileIndex> used;
	for (const auto &[p, tile] : pieces) {
		if (!used.insert(tile).second) return plan;
		if (p.kind == SectionPieceKind::Bridge && !used.insert(Step(tile, p.direction, p.length)).second) return plan;
	}
	for (const auto &[p, tile] : pieces) {
		if (p.kind == SectionPieceKind::Bridge) {
			Money cost;
			if (FindBridge(tile, p.direction, p.length, this->roadtype, cost).has_value()) plan.cost += cost;
		} else {
			plan.cost += TestRoad(tile, p.road_bits, this->roadtype).GetCost();
		}
	}
	plan.pieces = std::move(pieces);
	return plan;
}

/**
 * Find a highway along some points of the surface.
 * @param points The points; the first and the last may be roads to join, or free land.
 * @param roadtype Type of the road.
 * @param budget How many places are looked at, before giving up.
 * @return What to build, or why it is not possible.
 */
HighwayPlan FindHighway(const std::vector<TileIndex> &points, RoadType roadtype, uint budget)
{
	HighwayPlan plan;
	plan.error = STR_ERROR_HIGHWAY_NONE;
	if (points.size() < 2 || DistanceManhattan(points.front(), points.back()) < 4) return plan;
	for (TileIndex t : points) {
		if (!IsValidTile(t) || !IsInnerTile(t) || GetTileLayer(t) != MAP_LAYER_SURFACE) return plan;
	}
	return HighwaySearch(points, roadtype, budget).Find();
}

/** Is this a straight piece of road of the company, without anything joined to it? */
static bool IsStraightOwnRoad(TileIndex tile, Axis axis)
{
	return tile != INVALID_TILE && IsNormalRoadTile(tile) && HasTileRoadType(tile, RoadTramType::Road) &&
			IsRoadOwner(tile, RoadTramType::Road, _local_company) && GetRoadBits(tile, RoadTramType::Road) == AxisToRoadBits(axis);
}

/**
 * Plan an interchange on a highway: a road over it, with a way on and off for both carriageways.
 * Seen from above, for the carriageway that goes up; the other side is the same, turned around:
 * @code
 *   | ^--+     on
 *   | |  |
 *  ===|==+--   the road over the highway, and where to join it
 *   | |  |
 *   | ^--+     off
 * @endcode
 * @param tile A tile of one of its carriageways, or of the other.
 * @param roadtype Type of the road.
 * @return What to build, or why it is not possible.
 */
HighwayPlan PlanInterchange(TileIndex tile, RoadType roadtype)
{
	HighwayPlan plan;
	plan.error = STR_ERROR_INTERCHANGE_NO_HIGHWAY;
	if (!IsValidTile(tile) || !IsInnerTile(tile) || GetTileLayer(tile) != MAP_LAYER_SURFACE || !IsNormalRoadTile(tile)) return plan;

	/* Which way does each carriageway go, and where is the other one? */
	Axis axis = Axis::X;
	if (!IsStraightOwnRoad(tile, axis)) axis = Axis::Y;
	if (!IsStraightOwnRoad(tile, axis)) return plan;
	DiagDirection dir = DiagDirection::Invalid, out = DiagDirection::Invalid;
	TileIndex other = INVALID_TILE;
	for (DiagDirection d : {AxisToDiagDir(axis), ReverseDiagDir(AxisToDiagDir(axis))}) {
		const DiagDirection o = ForwardIsRight() ? RightOf(d) : LeftOf(d);
		const TileIndex t = Step(tile, ReverseDiagDir(o));
		if (!IsStraightOwnRoad(t, axis)) continue;
		if (GetDisallowedRoadDirections(tile) != GetOneWayFor(d) || GetDisallowedRoadDirections(t) != GetOneWayFor(ReverseDiagDir(d))) continue;
		dir = d;
		out = o;
		other = t;
	}
	if (other == INVALID_TILE) return plan;

	std::vector<PlacedPiece> open, joins, ramps;
	Money cost = 0;
	plan.error = STR_ERROR_INTERCHANGE_NO_ROOM;
	auto add = [&](TileIndex t, RoadBits bits, DisallowedRoadDirections one_way = {}) {
		if (!IsFreeLand(t)) return false;
		const CommandCost ret = TestRoad(t, bits, roadtype);
		if (ret.Failed()) return false;
		cost += ret.GetCost();
		AddRoad(ramps, t, bits, roadtype, one_way);
		return true;
	};
	for (bool first : {true, false}) {
		const TileIndex lane = first ? tile : other;
		const DiagDirection d = first ? dir : ReverseDiagDir(dir), o = first ? out : ReverseDiagDir(out), in = ReverseDiagDir(o), back = ReverseDiagDir(d);
		const TileIndex off = Step(lane, back), on = Step(lane, d);
		for (TileIndex t : {off, on}) {
			if (!IsStraightOwnRoad(t, axis) || GetDisallowedRoadDirections(t) != GetOneWayFor(d)) {
				plan.error = STR_ERROR_INTERCHANGE_NO_HIGHWAY;
				return plan;
			}
			/* A one way road can have no junction: open it first. */
			AddRoad(open, t, AxisToRoadBits(axis), roadtype, GetOneWayFor(d));
			AddRoad(joins, t, DiagDirToRoadBits(o), roadtype);
			cost += RoadBuildCost(roadtype);
		}
		const TileIndex road = Step(lane, o, 2);
		if (road == INVALID_TILE) return plan;
		RoadBits bits = BitsBetween(d, back) | DiagDirToRoadBits(in);
		const TileIndex beyond = Step(road, o);
		const bool join = CanJoinRoad(beyond, in, roadtype);
		if (join) bits.Set(DiagDirToRoadBits(o));
		if (!add(Step(off, o), AxisToRoadBits(DiagDirToAxis(o)), GetOneWayFor(o)) || !add(Step(off, o, 2), BitsBetween(in, d)) || !add(road, bits) ||
				!add(Step(on, o, 2), BitsBetween(in, back)) || !add(Step(on, o), AxisToRoadBits(DiagDirToAxis(o)), GetOneWayFor(in))) return plan;
		if (join) AddJoin(ramps, beyond, in, roadtype);
	}
	Money bridge_cost;
	const auto type = FindBridge(Step(tile, out), ReverseDiagDir(out), 3, roadtype, bridge_cost);
	if (!type.has_value()) return plan;
	AddBridge(ramps, Step(tile, out), ReverseDiagDir(out), 3, *type, roadtype);

	plan.bridges = 1;
	plan.cost = cost + bridge_cost;
	plan.pieces = std::move(ramps);
	plan.pieces.insert(plan.pieces.end(), open.begin(), open.end());
	plan.pieces.insert(plan.pieces.end(), joins.begin(), joins.end());
	return plan;
}

/** The points the player marked, and the preview. */
struct HighwayTool {
	std::vector<TileIndex> points; ///< The points, on the surface.
	TileIndex hover = INVALID_TILE; ///< Tile of the last preview.
	bool interchange = false; ///< Whether it was for an interchange.
	bool shown = false; ///< Whether there is a preview.
	std::chrono::steady_clock::time_point next{}; ///< Not before this time another preview is made.
};
static HighwayTool _highway;

/** Forget the points and the preview. */
void HighwayReset()
{
	if (_highway.shown) ClearBuildGhost();
	_highway = {};
}

/**
 * The player clicked with a highway tool: mark a point, or build when it is the last one again.
 * @param tile The tile.
 * @param roadtype Type of the road.
 * @param interchange Whether to build an interchange on a highway and not a highway.
 */
void HighwayClick(TileIndex tile, RoadType roadtype, bool interchange)
{
	tile = TileOnLayer(tile, MAP_LAYER_SURFACE);
	if (_highway.interchange != interchange) HighwayReset();
	_highway.interchange = interchange;
	_highway.hover = INVALID_TILE;
	_highway.next = {};
	const int x = TileX(tile) * TILE_SIZE, y = TileY(tile) * TILE_SIZE;
	const StringID title = interchange ? STR_ERROR_CAN_T_BUILD_INTERCHANGE_HERE : STR_ERROR_CAN_T_BUILD_HIGHWAY_HERE;
	auto fail = [&](EncodedString &&why) { ShowErrorMessage(GetEncodedString(title), std::move(why), WarningLevel::Info, x, y); };
	if (_build_plan_mode) {
		fail(GetEncodedString(STR_ERROR_HIGHWAY_PLAN_MODE));
		return;
	}

	auto &points = _highway.points;
	if (!interchange && (points.empty() || points.back() != tile)) {
		points.push_back(tile);
		return;
	}
	if (!interchange && points.size() < 2) return;

	const HighwayPlan plan = interchange ? PlanInterchange(tile, roadtype) : FindHighway(points, roadtype);
	if (plan.pieces.empty()) {
		fail(GetEncodedString(plan.error));
		return;
	}
	if (IsShiftPressed()) {
		ShowErrorMessage(GetEncodedString(STR_MESSAGE_ESTIMATED_COST, plan.cost), {}, WarningLevel::Info, x, y);
		return;
	}
	if (plan.cost > GetAvailableMoney(_local_company)) {
		fail(GetEncodedString(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, plan.cost));
		return;
	}
	{
		UndoGroup undo_group;
		BuildPiecesPatiently(plan.pieces);
	}
	if (_settings_client.sound.confirm) SndPlayTileFx(SND_1F_CONSTRUCTION_OTHER, tile);
	HighwayReset();
}

/**
 * Update the preview while a highway tool is in hand.
 * @param w The window of the tool.
 * @param roadtype Type of the road.
 * @param interchange Whether it is for an interchange on a highway and not a highway.
 */
void HighwayHover(Window *w, RoadType roadtype, bool interchange)
{
	if (_highway.interchange != interchange) HighwayReset();
	_highway.interchange = interchange;
	if ((!interchange && _highway.points.empty()) || _thd.drawstyle == HT_NONE) return;

	const TileIndex tile = TileOnLayer(TileVirtXY(_thd.pos.x, _thd.pos.y), MAP_LAYER_SURFACE);
	const auto now = std::chrono::steady_clock::now();
	if (tile == _highway.hover || now < _highway.next) return;
	_highway.hover = tile;

	std::vector<TileIndex> points = _highway.points;
	if (points.empty() || points.back() != tile) points.push_back(tile);
	const bool first = !interchange && points.size() < 2;
	const HighwayPlan plan = interchange ? PlanInterchange(tile, roadtype) : first ? HighwayPlan{} : FindHighway(points, roadtype);
	BuildGhost ghost;
	AddGhostPieces(ghost, plan.pieces, std::vector<bool>(plan.pieces.size(), true));
	for (TileIndex t : points) {
		GhostMark &m = ghost[TileOnLayer(t, _view_layer)];
		m.solid = true;
		if (!first && plan.pieces.empty()) m.ok = false;
	}
	SetBuildGhost(std::move(ghost));
	_highway.shown = true;

	if (first) {
		GuiShowTooltips(w, GetEncodedString(STR_AUTO_ROUTE_FIRST_POINT), TooltipCloseCondition::ExitViewport);
	} else if (plan.pieces.empty()) {
		GuiShowTooltips(w, GetEncodedString(STR_AUTO_ROUTE_ERROR, plan.error), TooltipCloseCondition::ExitViewport);
	} else if (interchange) {
		GuiShowTooltips(w, GetEncodedString(STR_INTERCHANGE_READY, plan.cost), TooltipCloseCondition::ExitViewport);
	} else {
		GuiShowTooltips(w, GetEncodedString(tile == _highway.points.back() ? STR_HIGHWAY_READY : STR_HIGHWAY_PREVIEW, plan.length, plan.bridges, plan.cost), TooltipCloseCondition::ExitViewport);
	}
	/* A long search must not hold up the game: rest five times as long as it took. */
	_highway.next = std::chrono::steady_clock::now() + (std::chrono::steady_clock::now() - now) * 5;
}
