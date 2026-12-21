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

/**
 * Make the metro map of a company.
 * @param company The company.
 * @param filter Which lines to show.
 * @param schematic Tidy positions on a grid, or the real ones.
 * @return The map.
 */
MetroMap BuildMetroMap(CompanyID company, const MetroMapFilter &filter, bool schematic)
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

	if (schematic) LayOutSchematic(map);

	/* Start at 0. */
	int min_x = INT_MAX, min_y = INT_MAX;
	for (const MetroStop &s : map.stops) {
		min_x = std::min(min_x, s.x);
		min_y = std::min(min_y, s.y);
	}
	for (MetroStop &s : map.stops) {
		s.x -= min_x;
		s.y -= min_y;
		map.width = std::max(map.width, s.x);
		map.height = std::max(map.height, s.y);
	}
	return map;
}
