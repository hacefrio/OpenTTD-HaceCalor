/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rivals_widget.h Types related to the window of the rivals. */

#ifndef WIDGETS_RIVALS_WIDGET_H
#define WIDGETS_RIVALS_WIDGET_H

/** Widgets of the #RivalsWindow class. */
enum RivalsWidgets : WidgetID {
	WID_RV_PLAYING, ///< Rivals that play now.
	WID_RV_SCROLLBAR, ///< Scrollbar of them.
	WID_RV_COMPANY, ///< Open the window of the selected company.
	WID_RV_REMOVE, ///< Take the selected company out of the game.
	WID_RV_CHARACTERS, ///< The characters to choose from.
	WID_RV_DIFFICULTY, ///< How hard the next rival plays.
	WID_RV_ADD, ///< Let the selected character play.
	WID_RV_NEW_GAMES, ///< Number of rivals of new games.
};

#endif /* WIDGETS_RIVALS_WIDGET_H */
