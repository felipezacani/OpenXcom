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
#include "TargetListState.h"
#include <algorithm>
#include <cmath>
#include "BattlescapeGame.h"
#include "BattlescapeState.h"
#include "Camera.h"
#include "Map.h"
#include "../Engine/Game.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Engine/Palette.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextList.h"
#include "../Interface/Window.h"
#include "../Mod/Unit.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/SavedGame.h"

namespace OpenXcom
{

/**
 * Gets the units the selected unit can target: the other factions' units
 * the player can see, enemies first, then the nearest first.
 * @param save Pointer to the battle.
 * @return The units.
 */
std::vector<BattleUnit*> TargetListState::findTargets(SavedBattleGame *save)
{
	BattleUnit *actor = save->getSelectedUnit();
	std::vector<BattleUnit*> targets;
	if (!actor)
	{
		return targets;
	}
	for (auto* unit : *save->getUnits())
	{
		if (unit != actor && unit->getVisible() && !unit->isOut() && unit->getFaction() != FACTION_PLAYER)
		{
			targets.push_back(unit);
		}
	}
	const Position from = actor->getPosition();
	std::sort(targets.begin(), targets.end(), [&from](BattleUnit *a, BattleUnit *b)
	{
		bool aEnemy = a->getFaction() == FACTION_HOSTILE, bEnemy = b->getFaction() == FACTION_HOSTILE;
		if (aEnemy != bEnemy)
		{
			return aEnemy;
		}
		return Position::distanceSq(from, a->getPosition()) < Position::distanceSq(from, b->getPosition());
	});
	return targets;
}

/**
 * Initializes all the elements in the Target List window, in the top
 * right corner so the targets can be seen on the map.
 * @param parent Pointer to the Battlescape state.
 * @param targets The units that can be targeted.
 */
TargetListState::TargetListState(BattlescapeState *parent, std::vector<BattleUnit*> targets) : _parent(parent), _targets(std::move(targets)), _selectedRow(-1), _aimed(0)
{
	_screen = false;

	// Create objects
	int x = Options::baseXResolution - 136;
	_window = new Window(this, 136, 120, x, 0);
	_txtTitle = new Text(120, 9, x + 8, 8);
	_lstTargets = new TextList(112, 72, x + 8, 20);
	_btnCancel = new TextButton(120, 16, x + 8, 96);

	// Set palette
	_game->getSavedGame()->getSavedBattle()->setPaletteByDepth(this);

	add(_window, "messageWindowBorder", "battlescape");
	add(_txtTitle, "messageWindows", "battlescape");
	add(_lstTargets, "messageWindows", "battlescape");
	add(_btnCancel, "messageWindowButtons", "battlescape");

	// Set up objects
	_window->setHighContrast(true);
	_window->setInnerColor(Palette::blockOffset(0) + 15); // darkest gray, so the selected row stands out

	_txtTitle->setHighContrast(true);
	_txtTitle->setText(tr("STR_TARGETS"));

	const Position from = _game->getSavedGame()->getSavedBattle()->getSelectedUnit()->getPosition();
	_lstTargets->setHighContrast(true);
	_lstTargets->setColumns(2, 96, 16);
	_lstTargets->setSelectable(true);
	_lstTargets->setBackground(_window);
	for (auto* target : _targets)
	{
		int distance = std::lround(Position::distance(from, target->getPosition()));
		_lstTargets->addRow(2, getTargetName(target).c_str(), std::to_string(distance).c_str());
	}
	_lstTargets->addRow(1, tr("STR_FREE_AIM").c_str());
	_lstTargets->onMouseClick((ActionHandler)&TargetListState::lstTargetsClick);

	_btnCancel->setHighContrast(true);
	_btnCancel->setText(tr("STR_CANCEL_UC"));
	_btnCancel->onMouseClick((ActionHandler)&TargetListState::btnCancelClick);
	_btnCancel->onKeyboardPress((ActionHandler)&TargetListState::btnCancelClick, Options::keyCancel);
}

/**
 * Gets what the player knows to call a target, like the alien inventory
 * does: an alien's race, as its rank takes a mind probe to learn, unless
 * the mod shows full names; civilians and soldiers go by their names.
 * @param target The unit.
 * @return The name.
 */
std::string TargetListState::getTargetName(BattleUnit *target) const
{
	if (target->getOriginalFaction() == FACTION_NEUTRAL)
	{
		return tr(target->getType());
	}
	if (target->getUnitRules() && !target->getUnitRules()->getShowFullNameInAlienInventory(_game->getMod()))
	{
		return tr(target->getUnitRules()->getRace());
	}
	return target->getName(_game->getLanguage());
}

/**
 * Aims at a target: centers the map on it and puts the map's cursor
 * on it, which shows the chance to hit it.
 * @param target The unit.
 */
void TargetListState::aimAt(BattleUnit *target)
{
	_aimed = target;
	Map *map = _parent->getMap();
	map->getCamera()->centerOnPosition(target->getPosition());
	int x, y;
	map->getTileMousePosition(target->getPosition(), x, y);
	map->setSelectorPosition(x, y);
	map->setCursorHidden(false);
}

/**
 * Aims at the target the list selects, as it changes.
 */
void TargetListState::think()
{
	State::think();
	unsigned int row = _lstTargets->getSelectedRow();
	if (row != _selectedRow)
	{
		_selectedRow = row;
		if (row < _targets.size())
		{
			aimAt(_targets[row]);
		}
	}
}

/**
 * Acts on the clicked target, or with Free Aim, returns to the map to aim
 * with the cursor, starting where the list aimed last.
 * @param action Pointer to an action.
 */
void TargetListState::lstTargetsClick(Action *)
{
	unsigned int row = _lstTargets->getSelectedRow();
	BattlescapeState *parent = _parent;
	_game->popState();
	if (row < _targets.size())
	{
		parent->setControllerTarget(_targets[row]);
		parent->getBattleGame()->primaryAction(_targets[row]->getPosition());
	}
	else
	{
		BattleUnit *aimed = _aimed ? _aimed : _game->getSavedGame()->getSavedBattle()->getSelectedUnit();
		parent->setControllerTarget(0);
		parent->aimMarkerAt(aimed->getPosition());
	}
}

/**
 * Cancels the aimed action and returns to the map.
 * @param action Pointer to an action.
 */
void TargetListState::btnCancelClick(Action *)
{
	BattlescapeState *parent = _parent;
	_game->popState();
	parent->getBattleGame()->cancelCurrentAction();
}

}
