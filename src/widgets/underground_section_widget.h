/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_section_widget.h Types related to the side cut of the underground. */

#ifndef WIDGETS_UNDERGROUND_SECTION_WIDGET_H
#define WIDGETS_UNDERGROUND_SECTION_WIDGET_H

/** Widgets of the #UndergroundSectionWindow class. */
enum UndergroundSectionWidgets : WidgetID {
	WID_US_CAPTION, ///< Caption.
	WID_US_GRAPH, ///< The side cut itself.
	WID_US_AXIS, ///< Turn the cut by a quarter.
	WID_US_ZOOM, ///< Show more or fewer tiles.
};

#endif /* WIDGETS_UNDERGROUND_SECTION_WIDGET_H */
