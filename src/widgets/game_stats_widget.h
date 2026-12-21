/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file game_stats_widget.h Types related to the statistics windows. */

#ifndef WIDGETS_GAME_STATS_WIDGET_H
#define WIDGETS_GAME_STATS_WIDGET_H

/** Widgets of the #StatisticsWindow class. */
enum GameStatsWidgets : WidgetID {
	WID_GS_LINES, ///< Graph of the profit of the lines.
	WID_GS_COMPANIES, ///< Comparison of the companies.
	WID_GS_INCOME, ///< Where the money comes from and goes.
	WID_GS_UNDERGROUND, ///< Panel of the underground.
	WID_GS_MILESTONES, ///< Milestones of the game.
	WID_GS_EXPORT, ///< Write the statistics to CSV files.
	WID_GS_INFO, ///< Explanation.
};

/** Widgets of the #StatsPanelWindow class. */
enum StatsPanelWidgets : WidgetID {
	WID_SP_CAPTION, ///< Caption.
	WID_SP_CHOICE, ///< Dropdown to choose what to compare, or button to switch the year.
	WID_SP_PANEL, ///< The bars.
	WID_SP_SCROLLBAR, ///< Scrollbar of the bars.
};

/** Widgets of the #MilestonesWindow class. */
enum MilestonesWidgets : WidgetID {
	WID_MS_MINE, ///< Show only the milestones of the own company and the towns.
	WID_MS_LIST, ///< The list.
	WID_MS_SCROLLBAR, ///< Scrollbar of the list.
};

#endif /* WIDGETS_GAME_STATS_WIDGET_H */
