/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file line_waiting_widget.h Types related to the window with the cargo waiting for each line. */

#ifndef WIDGETS_LINE_WAITING_WIDGET_H
#define WIDGETS_LINE_WAITING_WIDGET_H

/** Widgets of the #LineWaitingWindow class. */
enum LineWaitingWidgets : WidgetID {
	WID_LW_CAPTION, ///< Caption.
	WID_LW_SUMMARY, ///< The line with the most waiting.
	WID_LW_LINES, ///< The lines, those with the most waiting first.
	WID_LW_LINES_SCROLLBAR, ///< Scrollbar of the lines.
	WID_LW_STOPS_TITLE, ///< The line whose stops are shown.
	WID_LW_STOPS, ///< The stops of the selected line.
	WID_LW_STOPS_SCROLLBAR, ///< Scrollbar of the stops.
	WID_LW_PASSENGERS, ///< Count only passengers.
	WID_LW_VEHICLES, ///< Show the vehicles of the selected line.
	WID_LW_ORDERS, ///< Show the orders of the selected line.
	WID_LW_OPTIONS, ///< Show the window with all the lines and their options.
};

#endif /* WIDGETS_LINE_WAITING_WIDGET_H */
