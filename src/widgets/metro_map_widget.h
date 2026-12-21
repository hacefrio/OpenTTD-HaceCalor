/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file metro_map_widget.h Types related to the metro map window. */

#ifndef WIDGETS_METRO_MAP_WIDGET_H
#define WIDGETS_METRO_MAP_WIDGET_H

/** Widgets of the #MetroMapWindow class. */
enum MetroMapWidgets : WidgetID {
	WID_MM_CAPTION, ///< Title with the company.
	WID_MM_MAP, ///< The map.
	WID_MM_LEGEND, ///< The lines, with their colours.
	WID_MM_SCROLLBAR, ///< Scrollbar of the lines.
	WID_MM_SCHEMATIC, ///< Tidy diagram, or the real positions.
	WID_MM_TRAINS, ///< Show train lines.
	WID_MM_ROAD, ///< Show bus, lorry and tram lines.
	WID_MM_OTHER, ///< Show ship and aircraft lines.
	WID_MM_NAMES, ///< Show the station names.
};

#endif /* WIDGETS_METRO_MAP_WIDGET_H */
