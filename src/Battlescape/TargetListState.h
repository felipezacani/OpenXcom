#pragma once
/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "../Engine/State.h"
#include <vector>

namespace OpenXcom
{

class BattlescapeState;
class BattleUnit;
class SavedBattleGame;
class TextButton;
class TextList;
class Text;
class Window;

/**
 * Lists the units an aimed action can target, so a controller can pick one
 * without moving the cursor there, or choose to aim freely instead.
 */
class TargetListState : public State
{
private:
	BattlescapeState *_parent;
	std::vector<BattleUnit*> _targets;
	Window *_window;
	Text *_txtTitle;
	TextList *_lstTargets;
	TextButton *_btnCancel;
	unsigned int _selectedRow;
	BattleUnit *_aimed;

	/// Gets what the player knows to call a target, without an alien's rank.
	std::string getTargetName(BattleUnit *target) const;
	/// Aims at a target, showing it and the chance to hit it.
	void aimAt(BattleUnit *target);
public:
	/// Gets the units the selected unit can target, nearest enemies first.
	static std::vector<BattleUnit*> findTargets(SavedBattleGame *save);
	/// Creates the Target List state.
	TargetListState(BattlescapeState *parent, std::vector<BattleUnit*> targets);
	/// Aims at the target the list selects.
	void think() override;
	/// Handler for clicking the list.
	void lstTargetsClick(Action *action);
	/// Handler for clicking the Cancel button.
	void btnCancelClick(Action *action);
};

}
