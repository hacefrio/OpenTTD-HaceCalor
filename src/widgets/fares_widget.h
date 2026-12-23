/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fares_widget.h Types related to the fares widgets. */

#ifndef WIDGETS_FARES_WIDGET_H
#define WIDGETS_FARES_WIDGET_H

/** Widgets of the #FaresWindow class. */
enum FaresWidgets : WidgetID {
	WID_FA_CAPTION, ///< Caption of the window.
	WID_FA_HEADER, ///< Names of the columns.
	WID_FA_LIST, ///< The prices.
	WID_FA_SCROLLBAR, ///< Scrollbar of the list.
	WID_FA_INFO, ///< More about the chosen price.
	WID_FA_DOWN, ///< Lower the price.
	WID_FA_UP, ///< Raise the price.
	WID_FA_DEFAULT, ///< Use the more general price.
	WID_FA_UNDERCUT, ///< Ask less than the cheapest rival.
};

#endif /* WIDGETS_FARES_WIDGET_H */
