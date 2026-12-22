/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_layers_widget.h Types related to the underground levels widgets. */

#ifndef WIDGETS_UNDERGROUND_LAYERS_WIDGET_H
#define WIDGETS_UNDERGROUND_LAYERS_WIDGET_H

/** Widgets of the #UndergroundLayersWindow class. */
enum UndergroundLayersWidgets : WidgetID {
	WID_UL_GAUGE, ///< Depth gauge: click or drag to pick a level.
	WID_UL_LEVEL, ///< Which level is shown.
	WID_UL_UP, ///< Go one level up.
	WID_UL_DOWN, ///< Go one level down.
	WID_UL_SURFACE, ///< Show the surface.
	WID_UL_GHOSTS, ///< Toggle the ghosts of the levels above and below.
	WID_UL_BUILT, ///< Levels with constructions near the view.
	WID_UL_PREV_BUILT, ///< Go to the next higher level with constructions.
	WID_UL_NEXT_BUILT, ///< Go to the next deeper level with constructions.
	WID_UL_RAMP, ///< Build an entrance or a ramp down.
	WID_UL_RAMP_UP, ///< Build a ramp up.
	WID_UL_RAIL, ///< Open the rail construction toolbar.
	WID_UL_SECTION, ///< Open the side cut.
	WID_UL_DIG, ///< Dig out the rock of an area.
	WID_UL_VENT, ///< Build a ventilation shaft.
	WID_UL_WORKS, ///< Open the list of underground works.
	WID_UL_XRAY, ///< Toggle showing the underground from the surface.
	WID_UL_SEE_THROUGH, ///< Toggle fading the surface to see the underground.
	WID_UL_STYLE, ///< Choose what the viaducts of the company look like.
	WID_UL_HELP, ///< Explanation for the shown level.
	WID_UL_INDICATOR, ///< Text of the underground indicator, a separate small window.
	WID_UL_AUTO_TUNNEL, ///< Build a whole tunnel from one surface tile to another.
	WID_UL_AUTO_VIADUCT, ///< Build a whole viaduct from one surface tile to another.
	WID_UL_COPY, ///< Copy the rail, roads and ramps of an area of the shown level.
	WID_UL_PASTE, ///< Build the copied area again, here or on another level.
	WID_UL_ROTATE, ///< Turn the copied area a quarter before pasting it.
	WID_UL_MIRROR, ///< Mirror the copied area before pasting it.
	WID_UL_SAVE_TEMPLATE, ///< Save the copied area as a template, for any game.
	WID_UL_TEMPLATES, ///< Load a saved template to paste it.
	WID_UL_PLAN_MODE, ///< Draw rail and roads in the plan instead of building them.
	WID_UL_PLAN_BUILD, ///< Build the plan.
	WID_UL_PLAN_CLEAR, ///< Throw away the plan.
	WID_UL_UNDO, ///< Undo the last construction.
	WID_UL_REDO, ///< Build again what was undone.
	WID_UL_RENEW, ///< Renew the worn rail of an area.
	WID_UL_TUTORIAL, ///< Show the tutorial.
	WID_UL_TAB_VIEW, ///< Tab with what to see.
	WID_UL_TAB_BUILD, ///< Tab with the construction tools.
	WID_UL_TAB_COPY, ///< Tab to copy and paste.
	WID_UL_TAB_PLAN, ///< Tab of the plan.
	WID_UL_TAB_PAGES, ///< The pages of the tabs, in the same order.
};

/** Widgets of the #UndergroundWorksWindow class. */
enum UndergroundWorksWidgets : WidgetID {
	WID_UW_CAPTION, ///< Caption.
	WID_UW_LIST, ///< The list.
	WID_UW_SCROLLBAR, ///< Scrollbar of the list.
	WID_UW_SUMMARY, ///< Totals.
};

#endif /* WIDGETS_UNDERGROUND_LAYERS_WIDGET_H */
