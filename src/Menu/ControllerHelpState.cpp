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
#include "ControllerHelpState.h"
#include "../Engine/Game.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextList.h"
#include "../Interface/Window.h"
#include "../Savegame/SavedGame.h"

namespace OpenXcom
{

/**
 * Initializes all the elements in the Controller Help window.
 * @param help Buttons and what they do, as string IDs.
 */
ControllerHelpState::ControllerHelpState(const ControllerHelp &help)
{
	_screen = false;
	SavedBattleGame *battleGame = _game->getSavedGame() ? _game->getSavedGame()->getSavedBattle() : 0;
	_battlescape = battleGame != 0;

	// Create objects
	_window = new Window(this, 256, 160, 32, 20, POPUP_BOTH);
	_txtTitle = new Text(236, 17, 42, 30);
	_lstHelp = new TextList(224, 96, 40, 52);
	_btnOk = new TextButton(120, 16, 100, 154);

	// Set palette
	setInterface("geoscape", true, battleGame);

	add(_window, "window", "controllerHelp");
	add(_txtTitle, "text", "controllerHelp");
	add(_lstHelp, "list", "controllerHelp");
	add(_btnOk, "button", "controllerHelp");

	centerAllSurfaces();

	// Set up objects
	_window->setInnerColor(DARK_COLOR);

	_txtTitle->setBig();
	_txtTitle->setAlign(ALIGN_CENTER);
	_txtTitle->setText(tr("STR_CONTROLLER"));

	_lstHelp->setColumns(2, 88, 136);
	_lstHelp->setWordWrap(true);
	for (const auto& entry : help)
	{
		_lstHelp->addRow(2, tr(entry.first).c_str(), tr(entry.second).c_str());
	}
	_lstHelp->addRow(2, tr("STR_CONTROLLER_L3").c_str(), tr("STR_CONTROLLER_SHOW_HELP").c_str());

	_btnOk->setText(tr("STR_OK"));
	_btnOk->onMouseClick((ActionHandler)&ControllerHelpState::btnOkClick);
	_btnOk->onKeyboardPress((ActionHandler)&ControllerHelpState::btnOkClick, Options::keyOk);
	_btnOk->onKeyboardPress((ActionHandler)&ControllerHelpState::btnOkClick, Options::keyCancel);
}

/**
 * Refreshes the Controller Help state.
 */
void ControllerHelpState::init()
{
	State::init();

	if (_battlescape)
	{
		applyBattlescapeTheme("controllerHelp");
		// Keep the dark fill instead of the theme's background
		_window->setBackground(0);
	}
}

/**
 * Returns to the previous screen.
 * @param action Pointer to an action.
 */
void ControllerHelpState::btnOkClick(Action *)
{
	_game->popState();
}

}
