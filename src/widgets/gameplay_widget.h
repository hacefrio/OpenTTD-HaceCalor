/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gameplay_widget.h Types related to the window of contracts and events. */

#ifndef WIDGETS_GAMEPLAY_WIDGET_H
#define WIDGETS_GAMEPLAY_WIDGET_H

/** Widgets of the #ContractsWindow class. */
enum ContractsWidgets : WidgetID {
	WID_CT_LIST, ///< Contracts and events.
	WID_CT_SCROLLBAR, ///< Scrollbar of the list.
	WID_CT_ACCEPT, ///< Accept the selected contract.
	WID_CT_GOTO, ///< Scroll to the town or industry of the selected row.
	WID_CT_EVENTS, ///< Random events on or off.
	WID_CT_WEAR, ///< Track wear on or off.
	WID_CT_ALERTS, ///< Smart alerts on or off.
	WID_CT_TOWN_STOPS, ///< Common stops of towns on or off.
	WID_CT_INFO, ///< Explanation.
};

#endif /* WIDGETS_GAMEPLAY_WIDGET_H */
