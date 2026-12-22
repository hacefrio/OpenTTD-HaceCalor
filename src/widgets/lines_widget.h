/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file lines_widget.h Types related to the lines window. */

#ifndef WIDGETS_LINES_WIDGET_H
#define WIDGETS_LINES_WIDGET_H

/** Widgets of the #LinesWindow class. */
enum LinesWidgets : WidgetID {
	WID_LN_CAPTION, ///< Caption.
	WID_LN_LIST, ///< List of the lines.
	WID_LN_SCROLLBAR, ///< Scrollbar of the list.
	WID_LN_INFO, ///< Details of the selected line.
	WID_LN_SPREAD, ///< Spread the vehicles of the selected line evenly.
	WID_LN_AUTO_ADD, ///< Add vehicles to the selected line automatically.
	WID_LN_FREQUENCY, ///< Set how often a vehicle of the selected line should come.
	WID_LN_VEHICLES, ///< Show the vehicles of the selected line.
	WID_LN_ORDERS, ///< Show the orders of the selected line.
	WID_LN_WAITING, ///< Show what waits for each line.
	WID_LN_GRAPH, ///< Show the profit of the selected line over time.
};

/** Widgets of the #AnnualReportWindow class. */
enum AnnualReportWidgets : WidgetID {
	WID_AR_CAPTION, ///< Caption.
	WID_AR_REPORT, ///< The report.
	WID_AR_LINES, ///< Show the lines.
};

#endif /* WIDGETS_LINES_WIDGET_H */
