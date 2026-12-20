/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file road_toll_widget.h Types related to the toll booth window. */

#ifndef WIDGETS_ROAD_TOLL_WIDGET_H
#define WIDGETS_ROAD_TOLL_WIDGET_H

/** Widgets of the #TollBoothWindow class. */
enum TollBoothWidgets : WidgetID {
	WID_TB_CAPTION, ///< Caption.
	WID_TB_INFO, ///< Fee, income and traffic.
	WID_TB_FEE_DOWN, ///< Lower the fee.
	WID_TB_FEE_NORMAL, ///< Set the normal fee.
	WID_TB_FEE_BEST, ///< Set the fee private traffic pays most with.
	WID_TB_FEE_UP, ///< Raise the fee.
	WID_TB_GOTO, ///< Centre the view on the booth.
	WID_TB_REMOVE, ///< Remove the booth.
};

#endif /* WIDGETS_ROAD_TOLL_WIDGET_H */
