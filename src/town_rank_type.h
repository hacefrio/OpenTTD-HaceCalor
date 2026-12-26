/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_rank_type.h How big a town is. */

#ifndef TOWN_RANK_TYPE_H
#define TOWN_RANK_TYPE_H

/** How big a town is. */
enum class TownRank : uint8_t {
	Village, ///< Low houses only.
	Town, ///< Houses of a few floors.
	City, ///< Office buildings.
	BigCity, ///< Towers; wants trains.
	Metropolis, ///< Skyscrapers; wants a metro or elevated trains.
	End, ///< End marker.
	Unknown = 0xFF, ///< Not looked at yet: a new town, or a game from before the ranks.
};

static constexpr uint8_t TOWN_SCORE_UNKNOWN = 0xFF; ///< No score yet: the town grows like in the original game.

#endif /* TOWN_RANK_TYPE_H */
