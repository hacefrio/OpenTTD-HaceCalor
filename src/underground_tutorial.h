/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_tutorial.h The tutorial that teaches to build underground, step by step in the real game. */

#ifndef UNDERGROUND_TUTORIAL_H
#define UNDERGROUND_TUTORIAL_H

#include "command_type.h"
#include "tile_type.h"

/** Steps of the tutorial, in order; the same as the strings from STR_TUTORIAL_STEP_WELCOME on. */
enum class TutorialStep : uint8_t {
	Welcome, ///< What the levels are.
	GoDown, ///< Look underground.
	GoUp, ///< Back to the surface.
	SurfaceRail, ///< Build rail on the surface.
	Entrance, ///< Build an entrance.
	UndergroundRail, ///< Build rail underground.
	Station, ///< Build a station underground.
	Exit, ///< Build a second ramp.
	SideCut, ///< Look at the side cut.
	Ventilation, ///< About ventilation and depth.
	Tools, ///< About undo, the plan and copying.
	Finish, ///< The end.
	End, ///< End marker.
};

void NoteTutorialBuild(Commands cmd, TileIndex tile);
bool IsTutorialStepDone(TutorialStep step);
void ResetTutorial();
void ShowUndergroundTutorialWindow();

#endif /* UNDERGROUND_TUTORIAL_H */
