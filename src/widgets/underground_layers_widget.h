/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_layers_widget.h Types related to the underground layers window. */

#ifndef WIDGETS_UNDERGROUND_LAYERS_WIDGET_H
#define WIDGETS_UNDERGROUND_LAYERS_WIDGET_H

/** Widgets of the #UndergroundLayersWindow class. */
enum UndergroundLayersWidgets : WidgetID {
	WID_UL_RAMP, ///< Button to build a ramp down to the next layer.
	WID_UL_RAIL, ///< Button to open the rail construction toolbar.
	WID_UL_HELP, ///< Explanation of how to build a ramp on the current layer.
	WID_UL_LAYER_BEGIN, ///< First of the buttons to show a layer, one per layer.
};

#endif /* WIDGETS_UNDERGROUND_LAYERS_WIDGET_H */
