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

namespace OpenXcom
{

class TextButton;
class Window;
class Text;
class TextList;

/**
 * Lists the controller buttons and what they do
 * on the screen it was opened from.
 */
class ControllerHelpState : public State
{
private:
	static const Uint8 DARK_COLOR = 15; // the darkest gray, in the geoscape and battlescape palettes
	Window *_window;
	Text *_txtTitle;
	TextList *_lstHelp;
	TextButton *_btnOk;
	bool _battlescape;
public:
	/// Creates the Controller Help state.
	ControllerHelpState(const ControllerHelp &help);
	/// Refreshes the Controller Help state.
	void init() override;
	/// Handler for clicking the OK button.
	void btnOkClick(Action *action);
};

}
