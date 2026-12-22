/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file metro_map.h The metro map: the lines of a company as a diagram. */

#ifndef METRO_MAP_H
#define METRO_MAP_H

#include "company_type.h"
#include "station_type.h"
#include "vehicle_type.h"
#include "core/geometry_type.hpp"
#include <string>
#include <vector>

/** Which lines the metro map shows. */
struct MetroMapFilter {
	bool trains = true; ///< Train lines.
	bool road = true; ///< Bus, lorry and tram lines.
	bool other = false; ///< Ship and aircraft lines.
};

/** A station on the metro map; stations joined by a walkway are one. */
struct MetroStop {
	StationID station = StationID::Invalid(); ///< The station.
	StationID joined = StationID::Invalid(); ///< Station joined to it by a walkway.
	int x = 0; ///< Position from left to right.
	int y = 0; ///< Position from top to bottom.
	uint lines = 0; ///< Lines that stop here.

	bool operator==(const MetroStop &) const = default;
};

/** A line on the metro map. */
struct MetroLine {
	VehicleID first = VehicleID::Invalid(); ///< First vehicle of the line.
	VehicleType type = VehicleType::Train; ///< Kind of its vehicles.
	uint vehicles = 0; ///< Number of vehicles.
	std::vector<std::pair<uint, uint>> edges; ///< Pairs of stops joined by the line, the lower index first.
	std::string name; ///< Where it goes.

	bool operator==(const MetroLine &) const = default;
};

/** The way a line on the map goes between two stops. */
struct MetroPath {
	std::pair<uint, uint> edge; ///< The stops, the lower index first.
	std::vector<Point> nodes; ///< Where it goes, from the first stop to the second.

	bool operator==(const MetroPath &) const = default;
};

/** The whole map. */
struct MetroMap {
	std::vector<MetroStop> stops; ///< The stations.
	std::vector<MetroLine> lines; ///< The lines.
	std::vector<MetroPath> paths; ///< One for each pair of stops that some line joins.
	int left = 0; ///< Lowest x of the stops and paths.
	int top = 0; ///< Lowest y of the stops and paths.
	int width = 0; ///< Width of the stops and paths.
	int height = 0; ///< Height of the stops and paths.

	bool operator==(const MetroMap &) const = default;
};

MetroMap CollectMetroMap(CompanyID company, const MetroMapFilter &filter);
void LayOutMetroMap(MetroMap &map, bool schematic);
MetroMap BuildMetroMap(CompanyID company, const MetroMapFilter &filter, bool schematic);
void ShowMetroMapWindow(CompanyID company);

#endif /* METRO_MAP_H */
