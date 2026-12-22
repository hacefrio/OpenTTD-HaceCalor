/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file metro_map.cpp Laying out the metro map: which stations and lines it has and where they go. */

#include "stdafx.h"
#include "metro_map.h"
#include "lines.h"
#include "order_base.h"
#include "station_base.h"
#include "vehicle_base.h"
#include "map_func.h"
#include <cmath>
#include <map>
#include <queue>
#include <set>

#include "safeguards.h"

/**
 * Put coordinates in few columns: near ones share a column, and long distances become short.
 * @param coords The coordinates.
 * @param unit Distance that is about one column.
 * @return The column of each coordinate, from 0.
 */
static std::vector<int> CompressCoordinates(const std::vector<int> &coords, int unit)
{
	std::map<int, int> column; // Sorted by coordinate.
	for (int c : coords) column[c] = 0;
	int current = 0;
	int start = column.empty() ? 0 : column.begin()->first;
	for (auto &[c, col] : column) {
		const int distance = c - start;
		if (distance * 5 > unit * 3) {
			current += std::clamp((distance + unit / 2) / unit, 1, 3);
			start = c;
		}
		col = current;
	}
	std::vector<int> result;
	for (int c : coords) result.push_back(column[c]);
	return result;
}

/** Put the stations on a coarse grid, one on each cell, keeping roughly where they are. */
static void LayOutSchematic(MetroMap &map)
{
	if (map.stops.empty()) return;
	std::vector<int> xs, ys;
	for (const MetroStop &s : map.stops) {
		xs.push_back(s.x);
		ys.push_back(s.y);
	}
	const auto [min_x, max_x] = std::ranges::minmax(xs);
	const auto [min_y, max_y] = std::ranges::minmax(ys);
	const int columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(map.stops.size())))) * 2;
	const int unit = std::max(1, std::max(max_x - min_x, max_y - min_y) / columns);
	xs = CompressCoordinates(xs, unit);
	ys = CompressCoordinates(ys, unit);

	std::set<std::pair<int, int>> used;
	for (size_t i = 0; i < map.stops.size(); i++) {
		int x = xs[i], y = ys[i];
		/* Taken: the nearest free cell around it. */
		for (int radius = 1; used.contains({x, y}); radius++) {
			int best = INT_MAX;
			for (int dy = -radius; dy <= radius; dy++) {
				for (int dx = -radius; dx <= radius; dx++) {
					if (used.contains({xs[i] + dx, ys[i] + dy})) continue;
					const int d = dx * dx + dy * dy;
					if (d >= best) continue;
					best = d;
					x = xs[i] + dx;
					y = ys[i] + dy;
				}
			}
		}
		used.emplace(x, y);
		map.stops[i].x = x;
		map.stops[i].y = y;
	}
}

static constexpr int METRO_LANES = 3; ///< Places for a line between two neighbouring stations of the diagram.

/** The eight directions, clockwise. */
static constexpr std::array<Point, 8> _metro_directions = {Point{1, 0}, Point{1, 1}, Point{0, 1}, Point{-1, 1}, Point{-1, 0}, Point{-1, -1}, Point{0, -1}, Point{1, -1}};

/** All pairs of stops that some line joins. */
static std::set<std::pair<uint, uint>> CollectEdges(const MetroMap &map)
{
	std::set<std::pair<uint, uint>> edges;
	for (const MetroLine &line : map.lines) edges.insert(line.edges.begin(), line.edges.end());
	return edges;
}

/**
 * Move the stations a little, so more lines are straight and fewer pass over a station where they do not stop.
 * @param map The map, already on the grid.
 * @param real Where the stations really are.
 */
static void ImproveSchematic(MetroMap &map, const std::vector<Point> &real)
{
	const size_t count = map.stops.size();
	const auto edges = CollectEdges(map);
	std::vector<std::vector<uint>> next(count);
	for (const auto &[a, b] : edges) {
		next[a].push_back(b);
		next[b].push_back(a);
	}
	std::vector<Point> start;
	std::set<std::pair<int, int>> used;
	for (const MetroStop &s : map.stops) {
		start.push_back({s.x, s.y});
		used.emplace(s.x, s.y);
	}

	/* On which side of the line from a to b a point is. */
	auto side = [](Point a, Point b, Point c) {
		const int v = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		return (v > 0) - (v < 0);
	};

	auto cost_at = [&](uint i, Point p) {
		double cost = 0.4 * ((p.x - start[i].x) * (p.x - start[i].x) + (p.y - start[i].y) * (p.y - start[i].y));
		for (uint j : next[i]) {
			const int dx = map.stops[j].x - p.x, dy = map.stops[j].y - p.y;
			const int adx = abs(dx), ady = abs(dy);
			cost += std::max(adx, ady);
			if (dx == 0 || dy == 0 || adx == ady) {
				const int steps = std::max(adx, ady);
				for (int k = 1; k < steps; k++) {
					if (used.contains({p.x + dx / steps * k, p.y + dy / steps * k})) cost += 4;
				}
			} else {
				cost += 2.5;
			}
			/* It should still be on the same side. */
			const double rx = real[j].x - real[i].x, ry = real[j].y - real[i].y;
			const double lengths = std::hypot(rx, ry) * std::hypot(dx, dy);
			if (lengths > 0) cost += 4 * (1 - (rx * dx + ry * dy) / lengths);
		}
		/* In the way of others. */
		for (const auto &[a, b] : edges) {
			if (a == i || b == i) continue;
			const Point pa{map.stops[a].x, map.stops[a].y}, pb{map.stops[b].x, map.stops[b].y};
			for (uint j : next[i]) {
				if (j == a || j == b) continue;
				const Point pj{map.stops[j].x, map.stops[j].y};
				if (side(p, pj, pa) * side(p, pj, pb) < 0 && side(pa, pb, p) * side(pa, pb, pj) < 0) cost += 3.5; // They cross.
			}
			if (p.x < std::min(pa.x, pb.x) || p.x > std::max(pa.x, pb.x) || p.y < std::min(pa.y, pb.y) || p.y > std::max(pa.y, pb.y)) continue;
			if ((pb.x - pa.x) * (p.y - pa.y) == (pb.y - pa.y) * (p.x - pa.x)) cost += 4;
		}
		return cost;
	};

	const int passes = count > 150 ? 2 : 10;
	for (int pass = 0; pass < passes; pass++) {
		bool moved = false;
		for (uint i = 0; i < count; i++) {
			MetroStop &s = map.stops[i];
			const Point old{s.x, s.y};
			used.erase({old.x, old.y});
			Point best = old;
			double best_cost = cost_at(i, old) - 0.01;
			for (int dy = -2; dy <= 2; dy++) {
				for (int dx = -2; dx <= 2; dx++) {
					const Point p{old.x + dx, old.y + dy};
					if ((dx == 0 && dy == 0) || used.contains({p.x, p.y})) continue;
					if (const double cost = cost_at(i, p); cost < best_cost) {
						best_cost = cost;
						best = p;
					}
				}
			}
			moved |= best.x != old.x || best.y != old.y;
			s.x = best.x;
			s.y = best.y;
			used.emplace(best.x, best.y);
		}
		if (!moved) break;
	}
}

/** Find the ways of the lines over the grid: around the stations where they do not stop, with few bends and crossings. */
class MetroRouter {
	static constexpr int MARGIN = METRO_LANES; ///< Room around the outer stations.
	static constexpr uint NO_STOP = UINT_MAX; ///< No station here.

	MetroMap &map; ///< The map.
	int width = 0, height = 0; ///< Size of the grid.
	std::vector<uint> stop_at; ///< The station on each node.
	std::vector<bool> near_stop; ///< Nodes beside a station.
	std::vector<uint8_t> passing; ///< Ways over each node.
	std::vector<uint8_t> parts; ///< Ways over each piece: node * 4 + direction modulo 4, from the end where that direction is below 4.
	std::vector<int> best; ///< Lowest cost to each node and direction.
	std::vector<uint> visited; ///< Search in which \c best was set.
	std::vector<int> from; ///< State before each state.
	uint search = 0; ///< Number of the search.

	int Node(int x, int y) const { return y * this->width + x; }

	/** Index of a piece from a node in a direction. */
	int Part(int node, int dir) const
	{
		if (dir < 4) return node * 4 + dir;
		return (node + _metro_directions[dir].y * this->width + _metro_directions[dir].x) * 4 + dir - 4;
	}

public:
	MetroRouter(MetroMap &map) : map(map)
	{
		int max_x = 0, max_y = 0;
		int min_x = INT_MAX, min_y = INT_MAX;
		for (const MetroStop &s : map.stops) {
			min_x = std::min(min_x, s.x);
			min_y = std::min(min_y, s.y);
		}
		for (MetroStop &s : map.stops) {
			s.x = (s.x - min_x) * METRO_LANES + MARGIN;
			s.y = (s.y - min_y) * METRO_LANES + MARGIN;
			max_x = std::max(max_x, s.x);
			max_y = std::max(max_y, s.y);
		}
		this->width = max_x + MARGIN + 1;
		this->height = max_y + MARGIN + 1;
		const size_t nodes = static_cast<size_t>(this->width) * this->height;
		this->stop_at.assign(nodes, NO_STOP);
		this->near_stop.assign(nodes, false);
		this->passing.assign(nodes, 0);
		this->parts.assign(nodes * 4, 0);
		this->best.assign(nodes * 8, 0);
		this->visited.assign(nodes * 8, 0);
		this->from.assign(nodes * 8, -1);
		for (uint i = 0; i < map.stops.size(); i++) {
			const int node = this->Node(map.stops[i].x, map.stops[i].y);
			this->stop_at[node] = i;
			for (const Point &d : _metro_directions) this->near_stop[node + d.y * this->width + d.x] = true;
		}
	}

	/** Find the way between two stations. */
	std::vector<Point> Route(uint a, uint b)
	{
		const int start = this->Node(this->map.stops[a].x, this->map.stops[a].y);
		const int goal = this->Node(this->map.stops[b].x, this->map.stops[b].y);
		const Point to{this->map.stops[b].x, this->map.stops[b].y};
		auto estimate = [&](int node) {
			const int dx = abs(node % this->width - to.x), dy = abs(node / this->width - to.y);
			return 10 * std::max(dx, dy) + 4 * std::min(dx, dy);
		};
		static constexpr int BEND_COST[] = {0, 8, 40};

		this->search++;
		using Item = std::pair<int, int>; // Estimated cost and state.
		std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
		int end = -1;
		auto expand = [&](int node, int dir, int cost, int state) {
			for (int d = 0; d < 8; d++) {
				int bend = 0;
				if (dir >= 0) {
					bend = abs(d - dir);
					if (bend > 4) bend = 8 - bend;
					if (bend > 2) continue;
				}
				const int x = node % this->width + _metro_directions[d].x, y = node / this->width + _metro_directions[d].y;
				if (x < 0 || y < 0 || x >= this->width || y >= this->height) continue;
				const int n = this->Node(x, y);
				if (this->stop_at[n] != NO_STOP && n != goal) continue;
				int c = cost + (d % 2 == 0 ? 10 : 14) + BEND_COST[bend];
				if (const uint8_t shared = this->parts[this->Part(node, d)]; shared != 0) {
					c += 5 + 2 * shared;
				} else if (n != goal && this->passing[n] != 0) {
					c += 9;
				}
				if (n != goal && this->near_stop[n] && node != start) c += 5;
				if (d % 2 == 1) {
					/* The other diagonal of the same square. */
					const int side = this->Node(node % this->width, y);
					if (this->parts[this->Part(side, (8 - d) % 8)] != 0) c += 10;
				}
				const int next = n * 8 + d;
				if (this->visited[next] == this->search && this->best[next] <= c) continue;
				this->visited[next] = this->search;
				this->best[next] = c;
				this->from[next] = state;
				open.emplace(c + estimate(n), next);
			}
		};
		expand(start, -1, 0, -1);
		while (!open.empty()) {
			const auto [total, state] = open.top();
			open.pop();
			const int node = state / 8;
			if (total > this->best[state] + estimate(node)) continue; // A better way here was found later.
			if (node == goal) {
				end = state;
				break;
			}
			expand(node, state % 8, this->best[state], state);
		}

		std::vector<Point> nodes;
		if (end < 0) return {{this->map.stops[a].x, this->map.stops[a].y}, to}; // Closed in: straight.
		for (int state = end; state >= 0; state = this->from[state]) {
			const int node = state / 8, dir = state % 8;
			nodes.push_back({node % this->width, node / this->width});
			if (node != goal && this->passing[node] < UINT8_MAX) this->passing[node]++;
			if (uint8_t &part = this->parts[this->Part(node, (dir + 4) % 8)]; part < UINT8_MAX) part++;
		}
		nodes.push_back({this->map.stops[a].x, this->map.stops[a].y});
		std::ranges::reverse(nodes);
		return nodes;
	}
};

/**
 * Give the stops of a map their places, and the lines their ways.
 * @param map The map.
 * @param schematic Tidy positions on a grid, or the real ones.
 */
void LayOutMetroMap(MetroMap &map, bool schematic)
{
	map.paths.clear();
	std::vector<std::pair<uint, uint>> edges;
	for (const auto &edge : CollectEdges(map)) edges.push_back(edge);

	if (schematic && !map.stops.empty()) {
		std::vector<Point> real;
		for (const MetroStop &s : map.stops) real.push_back({s.x, s.y});
		LayOutSchematic(map);
		ImproveSchematic(map, real);
		MetroRouter router(map);
		/* The short ones first: they have the least choice. */
		auto length = [&](const std::pair<uint, uint> &e) {
			const int dx = abs(map.stops[e.first].x - map.stops[e.second].x), dy = abs(map.stops[e.first].y - map.stops[e.second].y);
			return 10 * std::max(dx, dy) + 4 * std::min(dx, dy);
		};
		std::ranges::stable_sort(edges, std::less{}, length);
		for (const auto &[a, b] : edges) map.paths.push_back({{a, b}, router.Route(a, b)});
	} else {
		for (const auto &[a, b] : edges) map.paths.push_back({{a, b}, {{map.stops[a].x, map.stops[a].y}, {map.stops[b].x, map.stops[b].y}}});
	}

	int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
	auto include = [&](int x, int y) {
		left = std::min(left, x);
		right = std::max(right, x);
		top = std::min(top, y);
		bottom = std::max(bottom, y);
	};
	for (const MetroStop &s : map.stops) include(s.x, s.y);
	for (const MetroPath &p : map.paths) {
		for (const Point &n : p.nodes) include(n.x, n.y);
	}
	if (map.stops.empty()) left = right = top = bottom = 0;
	map.left = left;
	map.top = top;
	map.width = right - left;
	map.height = bottom - top;
}

/**
 * Make the metro map of a company.
 * @param company The company.
 * @param filter Which lines to show.
 * @param schematic Tidy positions on a grid, or the real ones.
 * @return The map.
 */
MetroMap BuildMetroMap(CompanyID company, const MetroMapFilter &filter, bool schematic)
{
	MetroMap map = CollectMetroMap(company, filter);
	LayOutMetroMap(map, schematic);
	return map;
}

/**
 * Find the stops and lines of a company, with the stops where they really are.
 * @param company The company.
 * @param filter Which lines to show.
 * @return The map, without layout.
 */
MetroMap CollectMetroMap(CompanyID company, const MetroMapFilter &filter)
{
	MetroMap map;
	std::map<StationID, uint> index;

	/* The stop of a station; made when it is not there yet. */
	auto stop_of = [&](const Station *st) -> uint {
		if (auto it = index.find(st->index); it != index.end()) return it->second;
		const uint n = static_cast<uint>(map.stops.size());
		MetroStop s;
		s.station = st->index;
		const TileIndex t = TileOnLayer(st->xy, MAP_LAYER_SURFACE);
		/* As on the screen: x grows to the lower left and y to the lower right, and tiles are twice as wide as high. */
		s.x = (static_cast<int>(TileY(t)) - static_cast<int>(TileX(t))) * 2;
		s.y = static_cast<int>(TileX(t)) + static_cast<int>(TileY(t));
		index[st->index] = n;
		if (const Station *other = Station::GetIfValid(st->transfer_station); other != nullptr && !index.contains(other->index)) {
			s.joined = other->index;
			index[other->index] = n;
		}
		map.stops.push_back(s);
		return n;
	};

	for (const LineRow &row : CollectLines(company)) {
		const Vehicle *v = Vehicle::Get(row.first);
		switch (v->type) {
			case VehicleType::Train: if (!filter.trains) continue; break;
			case VehicleType::Road: if (!filter.road) continue; break;
			default: if (!filter.other) continue; break;
		}

		std::vector<const Station *> stations;
		for (VehicleOrderID i = 0; i < v->orders->GetNumOrders(); i++) {
			const Order *o = v->orders->GetOrderAt(i);
			if (!o->IsType(OT_GOTO_STATION)) continue;
			const Station *st = Station::GetIfValid(o->GetDestination().ToStationID());
			if (st != nullptr && (stations.empty() || stations.back() != st)) stations.push_back(st);
		}
		if (std::set<const Station *>(stations.begin(), stations.end()).size() < 2) continue;

		std::vector<uint> route;
		for (const Station *st : stations) route.push_back(stop_of(st));

		MetroLine line;
		line.first = row.first;
		line.type = v->type;
		line.vehicles = row.vehicles;
		line.name = GetLineRouteText(row);
		auto add_edge = [&](uint a, uint b) {
			if (a == b) return;
			const std::pair<uint, uint> edge{std::min(a, b), std::max(a, b)};
			if (std::ranges::find(line.edges, edge) == line.edges.end()) line.edges.push_back(edge);
		};
		auto length = [&](uint a, uint b) { return std::hypot(map.stops[a].x - map.stops[b].x, map.stops[a].y - map.stops[b].y); };
		double longest = 0;
		for (size_t i = 1; i < route.size(); i++) {
			add_edge(route[i - 1], route[i]);
			longest = std::max(longest, length(route[i - 1], route[i]));
		}
		/* Back to the start: only drawn for a circle. The others go back the way they came. */
		if (length(route.back(), route.front()) <= longest * 1.5) add_edge(route.back(), route.front());
		if (line.edges.empty()) continue;

		/* Vehicles without shared orders that do the same are one line on the map. */
		std::ranges::sort(line.edges);
		auto same = std::ranges::find_if(map.lines, [&](const MetroLine &l) { return l.type == line.type && l.edges == line.edges; });
		if (same != map.lines.end()) {
			same->vehicles += line.vehicles;
		} else {
			map.lines.push_back(std::move(line));
		}
	}

	for (const MetroLine &line : map.lines) {
		std::set<uint> stops;
		for (const auto &[a, b] : line.edges) {
			stops.insert(a);
			stops.insert(b);
		}
		for (uint s : stops) map.stops[s].lines++;
	}
	return map;
}
