/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file alerts_widget.h Types related to the windows of alerts and track maintenance. */

#ifndef WIDGETS_ALERTS_WIDGET_H
#define WIDGETS_ALERTS_WIDGET_H

/** Widgets of the #AlertsWindow class. */
enum AlertsWidgets : WidgetID {
	WID_AL_CAPTION, ///< Title with the number of problems.
	WID_AL_LIST, ///< The problems.
	WID_AL_SCROLLBAR, ///< Scrollbar of the list.
	WID_AL_GOTO, ///< Scroll to the selected problem.
	WID_AL_OPEN, ///< Open the window to solve it.
	WID_AL_IGNORE, ///< Hide the selected problem.
	WID_AL_SHOW_ALL, ///< Show the hidden problems again.
};

/** Widgets of the #TrackMaintenanceWindow class. */
enum TrackMaintenanceWidgets : WidgetID {
	WID_TM_INFO, ///< The wear of the rail, and what was renewed.
	WID_TM_AUTO, ///< Automatic renewal on or off.
	WID_TM_PERCENT, ///< From which wear rail is renewed.
	WID_TM_BUDGET, ///< Most money a month.
	WID_TM_RENEW_ALL, ///< Renew now all rail that is worn enough.
	WID_TM_WORST, ///< Scroll to the most worn rail.
};

#endif /* WIDGETS_ALERTS_WIDGET_H */
