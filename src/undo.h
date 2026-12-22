/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file undo.h Undo the last things the player built. */

#ifndef UNDO_H
#define UNDO_H

#include "command_type.h"

void UndoBeginGroup();
void UndoEndGroup();
void ClearUndo();
uint GetUndoCount();
uint GetRedoCount();
bool RedoBuild();

/** While alive, the commands the player sends are undone together. */
struct UndoGroup {
	UndoGroup() { UndoBeginGroup(); }
	~UndoGroup() { UndoEndGroup(); }
};

#endif /* UNDO_H */
