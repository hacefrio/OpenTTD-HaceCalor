/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file lines.h Lines: vehicles sharing their orders, kept at an even distance and added automatically. */

#ifndef LINES_H
#define LINES_H

#include "vehicle_type.h"
#include "order_type.h"
#include "company_type.h"
#include "timer/timer_game_tick.h"

struct OrderList;

static constexpr uint LINE_AUTO_ADD_MAX = 16; ///< A line with this many vehicles gets no more automatically.
static constexpr uint LINE_AUTO_ADD_WAITING = 2; ///< A vehicle is added when this many vehicle loads wait at a station.

int GetLineFirstStationOrder(const OrderList *ol);
TimerGameTick::Ticks GetLineInterval(const OrderList *ol);
bool LineHoldsVehicle(const Vehicle *v);
void LineVehicleDeparted(Vehicle *v);
void LineCargoMoved(const Vehicle *front, uint amount);
bool LineNeedsVehicle(const OrderList *ol);
void LinesMonthlyLoop();
void ShowLinesWindow(CompanyID company);

#endif /* LINES_H */
