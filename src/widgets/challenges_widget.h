/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */
/** @file challenges_widget.h Types related to the challenges widgets. */

#ifndef WIDGETS_CHALLENGES_WIDGET_H
#define WIDGETS_CHALLENGES_WIDGET_H

/** Widgets of the #ChallengesWindow class. */
enum ChallengesWidgets : WidgetID {
	WID_CH_LIST, ///< The challenges.
	WID_CH_STATUS, ///< How the one going on is doing.
	WID_CH_START, ///< Start the selected challenge.
	WID_CH_GIVE_UP, ///< Give up the one going on.
};

#endif /* WIDGETS_CHALLENGES_WIDGET_H */
