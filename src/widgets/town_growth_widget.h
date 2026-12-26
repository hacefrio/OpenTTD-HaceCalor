/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */
/** @file town_growth_widget.h Types related to the town growth widgets. */

#ifndef WIDGETS_TOWN_GROWTH_WIDGET_H
#define WIDGETS_TOWN_GROWTH_WIDGET_H

/** Widgets of the #TownGrowthWindow class. */
enum TownGrowthWidgets : WidgetID {
	WID_TG_CAPTION, ///< Name of the town.
	WID_TG_RANK, ///< Rank, and how far the next one is.
	WID_TG_SCORE, ///< The score and its parts.
	WID_TG_ADVICE, ///< What to do.
	WID_TG_GOTO, ///< Go to the town.
	WID_TG_CATCHMENT, ///< Show which houses are close to a station.
	WID_TG_DESTINATIONS, ///< Where the passengers want to go.
};

#endif /* WIDGETS_TOWN_GROWTH_WIDGET_H */
