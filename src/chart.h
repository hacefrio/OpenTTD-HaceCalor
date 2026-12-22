/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file chart.h Drawing of charts: lines, smooth curves, areas, bars, pies and the box with values below the mouse. */

#ifndef CHART_H
#define CHART_H

#include "gfx_type.h"
#include "core/geometry_type.hpp"

/** Ways to draw the data of a graph. */
enum class ChartStyle : uint8_t {
	Lines, ///< Straight lines with a dot at each value.
	Smooth, ///< Curves through the values.
	Areas, ///< Curves with the area below them filled.
	Bars, ///< Bars side by side.
	Pie, ///< Parts of a whole.
	End, ///< End marker.
};

/** One part of a pie, or one row of the box with values. */
struct ChartRow {
	PixelColour colour; ///< Colour of the data.
	std::string name; ///< Name of the data.
	double value = 0; ///< The value, to compare it.
	std::string text; ///< The value, to show it.
};

double GetNiceChartStep(double step);
std::vector<Point> SmoothChartCurve(std::span<const Point> points);
void DrawChartCurve(std::span<const Point> points, PixelColour colour, int width, int dash);
void DrawChartArea(std::span<const Point> points, int zero_y, PixelColour colour, PixelColour background);
void DrawChartBar(int left, int right, int y, int zero_y, PixelColour colour, bool faint);
void DrawChartPie(const Rect &r, std::vector<ChartRow> rows, const std::string &others, PixelColour gap);
void DrawChartTooltip(const Rect &bounds, int x, const std::string &title, std::span<const ChartRow> rows, const std::string &more);

#endif /* CHART_H */
