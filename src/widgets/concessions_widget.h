/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file concessions_widget.h Types related to the concessions widgets. */

#ifndef WIDGETS_CONCESSIONS_WIDGET_H
#define WIDGETS_CONCESSIONS_WIDGET_H

/** Widgets of the #ConcessionsWindow class. */
enum ConcessionsWidgets : WidgetID {
	WID_CO_CAPTION, ///< Caption of the window.
	WID_CO_SUMMARY, ///< What others paid, and what was paid to others.
	WID_CO_HEADER, ///< Names of the columns.
	WID_CO_LIST, ///< The works.
	WID_CO_SCROLLBAR, ///< Scrollbar of the list.
	WID_CO_INFO, ///< More about the chosen work.
	WID_CO_DOWN, ///< Lower the fee.
	WID_CO_UP, ///< Raise the fee.
	WID_CO_NORMAL, ///< Use the normal fee.
	WID_CO_GOTO, ///< Look at the work.
	WID_CO_OPEN, ///< Open the window of the work.
};

#endif /* WIDGETS_CONCESSIONS_WIDGET_H */
