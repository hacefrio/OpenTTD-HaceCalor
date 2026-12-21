/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_tutorial_widget.h Types related to the underground tutorial window. */

#ifndef WIDGETS_UNDERGROUND_TUTORIAL_WIDGET_H
#define WIDGETS_UNDERGROUND_TUTORIAL_WIDGET_H

/** Widgets of the #UndergroundTutorialWindow class. */
enum UndergroundTutorialWidgets : WidgetID {
	WID_UT_CAPTION, ///< Title with the step.
	WID_UT_TEXT, ///< What to do in this step.
	WID_UT_STATUS, ///< Whether it is done.
	WID_UT_PREVIOUS, ///< Previous step.
	WID_UT_SHOW, ///< Show which button to use.
	WID_UT_NEXT, ///< Next step.
};

#endif /* WIDGETS_UNDERGROUND_TUTORIAL_WIDGET_H */
