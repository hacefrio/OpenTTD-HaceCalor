/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file signal_rules_widget.h Types related to the window with the rules of a signal. */

#ifndef WIDGETS_SIGNAL_RULES_WIDGET_H
#define WIDGETS_SIGNAL_RULES_WIDGET_H

/** Widgets of the #SignalRulesWindow class. */
enum SignalRulesWidgets : WidgetID {
	WID_SR_CAPTION, ///< Caption of the window.
	WID_SR_LIST, ///< The rules.
	WID_SR_REMOVE, ///< Remove the chosen rule.
	WID_SR_COPY, ///< Copy all rules.
	WID_SR_PASTE, ///< Paste the copied rules.
	WID_SR_GOTO, ///< Look at the signal.
	WID_SR_EFFECT, ///< What the new rule does.
	WID_SR_NEGATE, ///< Whether the new rule is the other way round.
	WID_SR_CONDITION, ///< Which trains the new rule is for.
	WID_SR_VALUE, ///< The value of the condition.
	WID_SR_ADD, ///< Add the new rule.
};

#endif /* WIDGETS_SIGNAL_RULES_WIDGET_H */
