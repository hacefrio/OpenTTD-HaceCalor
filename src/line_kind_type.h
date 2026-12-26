/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file line_kind_type.h Kinds of lines that rivals tell about. */

#ifndef LINE_KIND_TYPE_H
#define LINE_KIND_TYPE_H

/** Kinds of lines that rivals tell about. */
enum class LineKind : uint8_t {
	Bus, ///< Buses between towns.
	Metro, ///< A metro between towns.
	Viaduct, ///< Trains on a viaduct between towns.
	Air, ///< Aircraft between towns.
	Truck, ///< Lorries between industries.
	FreightTrain, ///< Trains between industries.
	Express, ///< Trains along many towns.
	Highway, ///< A toll highway between towns.
	End, ///< End marker.
};

#endif /* LINE_KIND_TYPE_H */
