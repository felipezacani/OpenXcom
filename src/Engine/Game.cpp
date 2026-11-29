/*
 * Copyright 2010-2016 OpenXcom Developers.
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
#include "Game.h"
#include "../resource.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include "Audio.h"
#include "State.h"
#include "InteractiveSurface.h"
#include "Screen.h"
#include "Sound.h"
#include "Music.h"
#include "Language.h"
#include "Logger.h"
#include "../Interface/Cursor.h"
#include "../Interface/FpsCounter.h"
#include "../Interface/TextList.h"
#include "../Mod/Mod.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "Action.h"
#include "Exception.h"
#include "Options.h"
#include "CrossPlatform.h"
#include "FileMap.h"
#include "Unicode.h"
#include "../Ufopaedia/UfopaediaStartState.h"
#include "../Menu/NotesState.h"
#include "../Menu/ControllerHelpState.h"
#include "../Geoscape/GeoscapeState.h"
#include "../Menu/TestState.h"
#include "../fallthrough.h"

namespace OpenXcom
{

const double Game::VOLUME_GRADIENT = 10.0;

namespace
{

// How far the stick has to be pushed to move the controller focus
const Sint16 STICK_THRESHOLD = SDL_JOYSTICK_AXIS_MAX / 2;
// How far a stick or trigger is ignored around its rest position, as a fraction
const float STICK_DEAD_ZONE = 0.2f;
// How fast the right stick moves the cursor when pushed all the way, in screen pixels per second
const float CURSOR_SPEED = 240.0f;
// How far the right stick keeps the cursor from the window edges, in screen pixels,
// as the system shows its resize cursor over them
const float CURSOR_EDGE_MARGIN = 2.0f;
// How fast the left stick scrolls lists when pushed all the way, in rows per second
const float LIST_SCROLL_SPEED = 20.0f;
// When the focus starts and keeps moving while a direction is held, in ms
const Uint64 FOCUS_REPEAT_DELAY = 400;
const Uint64 FOCUS_REPEAT_INTERVAL = 120;

}

/**
 * Starts up all the SDL subsystems,
 * creates the display screen and sets up the cursor.
 * @param title Title of the game window.
 */
Game::Game(const std::string &title) : _screen(0), _cursor(0), _lang(0), _save(0), _mod(0), _quit(false), _init(false), _update(false),  _mouseActive(true), _controllerActive(false), _controllerFocusShown(false), _cursorHidden(false),
	_heldX(0), _heldY(0), _stickX(0), _stickY(0), _nextFocusRepeat(0), _lastCursorMove(0), _lastListScroll(0), _stickScroll(0), _warpX(0), _warpY(0), _warpPending(false), _timeUntilNextFrame(0),
	_ctrl(false), _alt(false), _shift(false), _rmb(false), _mmb(false), _scrollStep(1)
{
	Options::reload = false;
	Options::mute = false;

	// Initialize SDL
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
	{
		Log(LOG_ERROR) << SDL_GetError();
		Log(LOG_WARNING) << "No video detected, quit.";
		throw Exception(SDL_GetError());
	}
	Log(LOG_INFO) << "SDL initialized successfully.";

	// Initialize SDL_mixer
	if (!MIX_Init())
	{
		Log(LOG_ERROR) << SDL_GetError();
	}
	initAudio();

	// Set up unicode
	Unicode::getUtf8Locale();

	// Create display
	_screen = new Screen();

	// Set the window caption
	SDL_SetWindowTitle(_screen->getWindow(), title.c_str());

	// Create cursor
	_cursor = new Cursor(9, 13);

	// Hide the system cursor, the game draws its own
	SDL_HideCursor();

	// Create fps counter
	_fpsCounter = new FpsCounter(15, 5, 0, 0);

	// Create blank language
	_lang = new Language();

	_timeOfLastFrame = 0;
}

/**
 * Deletes the display screen, cursor, states and shuts down all the SDL subsystems.
 */
Game::~Game()
{
	Sound::stop();
	Music::stop();

	for (auto* state : _states)
	{
		delete state;
	}

	delete _cursor;
	delete _lang;
	delete _save;
	delete _mod;
	delete _screen;
	delete _fpsCounter;

	Audio::quit();
	MIX_Quit();

	SDL_Quit();
}

/**
 * The state machine takes care of passing all the events from SDL to the
 * active state, running any code within and blitting all the states and
 * cursor to the screen. This is run indefinitely until the game quits.
 */
void Game::run()
{
	enum ApplicationState { RUNNING = 0, SLOWED = 1, PAUSED = 2 } runningState = RUNNING;
	static const ApplicationState kbFocusRun[4] = { RUNNING, RUNNING, SLOWED, PAUSED };
	static const ApplicationState stateRun[4] = { SLOWED, PAUSED, PAUSED, PAUSED };
	Uint32 lastMouseMoveEvent = 0;
	float xrel = 0;
	float yrel = 0;

	while (!_quit)
	{
		// Clean up states
		while (!_deleted.empty())
		{
			delete _deleted.back();
			_deleted.pop_back();
		}

		// Initialize active state
		if (!_init)
		{
			_init = true;
			openGamepads();
			revealCursor();
			_states.back()->init();

			// Unpress buttons
			_states.back()->resetAll();

			// Refresh mouse position, unless the controller focus has the hover
			if (!isControllerFocusShown())
			{
				SDL_Event ev;
				float x, y;
				SDL_GetMouseState(&x, &y);
				ev.type = SDL_EVENT_MOUSE_MOTION;
				ev.motion.x = x;
				ev.motion.y = y;
				Action action = Action(&ev, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
				_states.back()->handle(&action);
			}
			updateControllerFocus();
		}

		// Process events
		while (SDL_PollEvent(&_event))
		{
			if (CrossPlatform::isQuitShortcut(_event))
				_event.type = SDL_EVENT_QUIT;
			if (_event.type == SDL_EVENT_MOUSE_MOTION || _event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || _event.type == SDL_EVENT_MOUSE_WHEEL)
			{
				setControllerActive(false);
				if (!isCursorWarp(_event))
				{
					revealCursor();
				}
			}
			if (_event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || _event.type == SDL_EVENT_MOUSE_BUTTON_UP)
			{
				// SDL3 numbers the thumb buttons where the engine has the wheel
				if (_event.button.button == SDL_BUTTON_X1)
					_event.button.button = MOUSE_BUTTON_X1;
				else if (_event.button.button == SDL_BUTTON_X2)
					_event.button.button = MOUSE_BUTTON_X2;
			}
			switch (_event.type)
			{
				case SDL_EVENT_QUIT:
					quit();
					break;
				case SDL_EVENT_WINDOW_MINIMIZED:
				case SDL_EVENT_WINDOW_RESTORED:
				case SDL_EVENT_WINDOW_FOCUS_GAINED:
				case SDL_EVENT_WINDOW_FOCUS_LOST:
				{
					SDL_WindowFlags windowState = SDL_GetWindowFlags(_screen->getWindow());
					// Game is minimized
					if (windowState & SDL_WINDOW_MINIMIZED)
					{
						runningState = stateRun[Options::pauseMode];
						if (Options::backgroundMute)
						{
							setVolume(0, 0, 0);
						}
					}
					// Game is not minimized but has no keyboard focus.
					else if (!(windowState & SDL_WINDOW_INPUT_FOCUS))
					{
						runningState = kbFocusRun[Options::pauseMode];
						if (Options::backgroundMute)
						{
							setVolume(0, 0, 0);
						}
					}
					// Game has keyboard focus.
					else
					{
						runningState = RUNNING;
						if (Options::backgroundMute)
						{
							setVolume(Options::soundVolume, Options::musicVolume, Options::uiVolume);
						}
					}
					break;
				}
				case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
					if (Options::allowResize && (_event.window.data1 != _screen->getWidth() || _event.window.data2 != _screen->getHeight()))
					{
						Options::newDisplayWidth = Options::displayWidth = std::max(Screen::ORIGINAL_WIDTH, (int)_event.window.data1);
						Options::newDisplayHeight = Options::displayHeight = std::max(Screen::ORIGINAL_HEIGHT, (int)_event.window.data2);
						int dX = 0, dY = 0;
						Screen::updateScale(Options::battlescapeScale, Options::baseXBattlescape, Options::baseYBattlescape, false);
						Screen::updateScale(Options::geoscapeScale, Options::baseXGeoscape, Options::baseYGeoscape, false);
						for (auto* state : _states)
						{
							state->resize(dX, dY);
						}
						_screen->resetDisplay();
					}
					break;
				case SDL_EVENT_KEY_DOWN:
					// Like SDL 1.2 did by default, only repeat keys while typing text
					if (_event.key.repeat && !SDL_TextInputActive(_screen->getWindow())) continue;
					handleEvent(&_event);
					break;
				case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
				case SDL_EVENT_GAMEPAD_BUTTON_UP:
				case SDL_EVENT_GAMEPAD_AXIS_MOTION:
					runningState = RUNNING;
					FALLTHROUGH;
				case SDL_EVENT_GAMEPAD_ADDED:
				case SDL_EVENT_GAMEPAD_REMOVED:
					handleGamepadEvent(_event);
					break;
				case SDL_EVENT_MOUSE_WHEEL:
				{
					// The engine sees the wheel as buttons, the way SDL 1.2 reported it
					if (!_mouseActive || _event.wheel.integer_y == 0) continue;
					runningState = RUNNING;
					SDL_Event button = {};
					button.button.button = (_event.wheel.integer_y > 0) ? MOUSE_WHEEL_UP : MOUSE_WHEEL_DOWN;
					button.button.x = _event.wheel.mouse_x;
					button.button.y = _event.wheel.mouse_y;
					for (int i = 0; i < SDL_abs(_event.wheel.integer_y) && _init; ++i)
					{
						button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
						button.button.down = true;
						handleEvent(&button);
						button.type = SDL_EVENT_MOUSE_BUTTON_UP;
						button.button.down = false;
						handleEvent(&button);
					}
					break;
				}
				case SDL_EVENT_MOUSE_MOTION:
					if (Options::oxceThrottleMouseMoveEvent > 0)
					{
						Uint32 last = SDL_GetTicks();
						if (0 == lastMouseMoveEvent)
						{
							lastMouseMoveEvent = last;
						}
						if (last - lastMouseMoveEvent < (Uint32)Options::oxceThrottleMouseMoveEvent)
						{
							xrel += _event.motion.xrel;
							yrel += _event.motion.yrel;
							continue;
						}
						lastMouseMoveEvent = 0;
						_event.motion.xrel += std::exchange(xrel, 0);
						_event.motion.yrel += std::exchange(yrel, 0);
					}
					FALLTHROUGH;
				case SDL_EVENT_MOUSE_BUTTON_DOWN:
				case SDL_EVENT_MOUSE_BUTTON_UP:
					// Skip mouse events if they're disabled
					if (!_mouseActive) continue;
					// re-gain focus on mouse-over or keypress.
					runningState = RUNNING;
					// Go on, feed the event to others
					FALLTHROUGH;
				default:
					handleEvent(&_event);
					break;
			}
			if (!_init)
			{
				// States stack was changed, break the loop so new state
				// can be initialized before processing new events
				break;
			}
		}

		// Keep moving the controller focus while a direction is held
		if ((_heldX || _heldY) && SDL_GetTicks() >= _nextFocusRepeat)
		{
			_nextFocusRepeat = SDL_GetTicks() + FOCUS_REPEAT_INTERVAL;
			_states.back()->moveControllerFocus(_heldX, _heldY);
			updateControllerFocus();
		}
		moveCursorWithStick();
		scrollListWithStick();
		// Follow the states starting or stopping to use the focus on their own, like dogfights
		if (isControllerFocusShown() != _controllerFocusShown)
		{
			updateControllerFocus();
		}

		// Process rendering
		if (runningState != PAUSED)
		{
			// Process logic
			_states.back()->think();
			_fpsCounter->think();
			if (Options::FPS > 0 && !(Options::useOpenGL && Options::vSyncForOpenGL))
			{
				// Update our FPS delay time based on the time of the last draw.
				int fps = SDL_GetWindowFlags(_screen->getWindow()) & SDL_WINDOW_INPUT_FOCUS ? Options::FPS : Options::FPSInactive;

				_timeUntilNextFrame = (1000.0f / fps) - (SDL_GetTicks() - _timeOfLastFrame);
			}
			else
			{
				_timeUntilNextFrame = 0;
			}

			if (_init && _timeUntilNextFrame <= 0)
			{
				// make a note of when this frame update occurred.
				_timeOfLastFrame = SDL_GetTicks();
				_fpsCounter->addFrame();
				_screen->clear();
				std::list<State*>::iterator i = _states.end();
				do
				{
					--i;
				}
				while (i != _states.begin() && !(*i)->isScreen());

				for (; i != _states.end(); ++i)
				{
					(*i)->blit();
				}
				_fpsCounter->blit(_screen->getSurface());
				// A cursor hidden until it moves is only left undrawn, as the
				// battlescape takes the cursor's visibility as the battle being ready
				if (!_cursorHidden)
				{
					_cursor->blit(_screen->getSurface());
				}
				_screen->flip();
			}
		}

		// Save on CPU
		switch (runningState)
		{
			case RUNNING:
				SDL_Delay(1); //Save CPU from going 100%
				break;
			case SLOWED: case PAUSED:
				SDL_Delay(100); break; //More slowing down.
		}
	}

	Options::save();
}

/**
 * Passes an event to the screen, cursor, global shortcuts and the active state.
 * @param event Event to handle.
 */
void Game::handleEvent(SDL_Event *event)
{
	Action action = Action(event, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
	_screen->handle(&action);
	_cursor->handle(&action);
	_fpsCounter->handle(&action);
	if (action.getDetails()->type == SDL_EVENT_KEY_DOWN)
	{
		// "ctrl-g" grab input
		if (action.getDetails()->key.key == SDLK_G && isCtrlPressed())
		{
			Options::captureMouse = !Options::captureMouse;
			SDL_SetWindowMouseGrab(_screen->getWindow(), Options::captureMouse);
		}
		// "ctrl-n" notes UI
		else if (action.getDetails()->key.key == SDLK_N && isCtrlPressed() && !isAltPressed())
		{
			if (_save && !containsNotesState())
			{
				if (_save->getSavedBattle())
				{
					if (!_save->getSavedBattle()->isBattlescapeStateBusy())
					{
						pushState(new NotesState(OPT_BATTLESCAPE));
					}
				}
				else
				{
					pushState(new NotesState(OPT_GEOSCAPE));
				}
			}
		}
		else if (Options::debug)
		{
			if (action.getDetails()->key.key == SDLK_T && isCtrlPressed())
			{
				pushState(new TestState);
			}
			// "ctrl-u" debug UI
			else if (action.getDetails()->key.key == SDLK_U && isCtrlPressed())
			{
				Options::debugUi = !Options::debugUi;
				_states.back()->redrawText();
			}
		}
	}
	_states.back()->handle(&action);
}

/**
 * Opens the connected controllers that aren't open yet. Besides reacting
 * to connections, this is done whenever a state starts, since other
 * event loops (like the intro's) can swallow the connection events.
 */
void Game::openGamepads()
{
	int count = 0;
	SDL_JoystickID *gamepads = SDL_GetGamepads(&count);
	for (int i = 0; i < count; ++i)
	{
		if (SDL_GetGamepadFromID(gamepads[i]))
		{
			continue;
		}
		SDL_Gamepad *gamepad = SDL_OpenGamepad(gamepads[i]);
		if (gamepad)
		{
			Log(LOG_INFO) << "Controller connected: " << SDL_GetGamepadName(gamepad);
		}
		else
		{
			Log(LOG_ERROR) << SDL_GetError();
		}
	}
	SDL_free(gamepads);
}

/**
 * Handles controllers being connected and disconnected, and turns
 * their buttons and left stick into moving the controller focus,
 * clicking (South button), cancelling (East button), jumping between
 * buttons (shoulder buttons) and showing the controller help (left stick button).
 * While the cursor is in use, the first direction only shows the focus,
 * and the South button clicks at the cursor.
 * @param event Gamepad event.
 */
void Game::handleGamepadEvent(const SDL_Event &event)
{
	switch (event.type)
	{
		case SDL_EVENT_GAMEPAD_ADDED:
			openGamepads();
			break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			SDL_CloseGamepad(SDL_GetGamepadFromID(event.gdevice.which));
			Log(LOG_INFO) << "Controller disconnected.";
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
		{
			bool down = event.gbutton.down;
			bool usesFocus = _states.back()->usesControllerFocus();
			int dx = 0, dy = 0;
			switch (event.gbutton.button)
			{
				case SDL_GAMEPAD_BUTTON_DPAD_LEFT: dx = -1; break;
				case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: dx = 1; break;
				case SDL_GAMEPAD_BUTTON_DPAD_UP: dy = -1; break;
				case SDL_GAMEPAD_BUTTON_DPAD_DOWN: dy = 1; break;
				case SDL_GAMEPAD_BUTTON_SOUTH:
				case SDL_GAMEPAD_BUTTON_EAST:
					break;
				case SDL_GAMEPAD_BUTTON_LEFT_STICK:
					// Shows or hides the controls of the current state
					if (!down)
						return;
					if (dynamic_cast<ControllerHelpState*>(_states.back()))
						popState();
					else
						pushState(new ControllerHelpState(_states.back()->getControllerHelp()));
					return;
				case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
				case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
					if (usesFocus && _states.back()->cyclesFocusWithShoulders())
					{
						// Jumps between the buttons, past any list
						if (down)
						{
							_states.back()->cycleControllerFocus(event.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? -1 : 1);
							setControllerActive(true);
							updateControllerFocus();
						}
						return;
					}
					FALLTHROUGH;
				default:
				{
					// Other buttons click the focus if it takes them, or are up to the state
					InteractiveSurface *focus = _states.back()->getControllerFocus();
					if (isControllerFocusShown() && focus && focus->getControllerClick((SDL_GamepadButton)event.gbutton.button))
					{
						sendControllerClick((SDL_GamepadButton)event.gbutton.button, down);
						return;
					}
					SDL_Event stateEvent = event;
					handleEvent(&stateEvent);
					return;
				}
			}
			if (usesFocus && down && !_controllerActive && (dx || dy))
			{
				setControllerActive(true);
				break;
			}
			if (event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
			{
				// Continue past a screen any press closes, like the next turn's, unless
				// the focus was moved onto one of its buttons, without needing the cursor
				if (_states.back()->continuesOnAnyPress() && !(isControllerFocusShown() && _states.back()->getControllerFocus()))
					sendControllerKey(Options::keyOk, down);
				else
					sendControllerClick(SDL_GAMEPAD_BUTTON_SOUTH, down);
			}
			else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)
			{
				// Back, unless the focus or the state at the cursor clicks with it
				InteractiveSurface *focus = _states.back()->getControllerFocus();
				bool clicks = isControllerFocusShown()
					? focus && focus->getControllerClick(SDL_GAMEPAD_BUTTON_EAST)
					: _states.back()->getCursorClick(SDL_GAMEPAD_BUTTON_EAST);
				if (clicks)
					sendControllerClick(SDL_GAMEPAD_BUTTON_EAST, down);
				else
					sendControllerKey(Options::keyCancel, down);
			}
			else if (!usesFocus)
			{
				// With no focus to move, the D-pad is up to the state
				SDL_Event stateEvent = event;
				handleEvent(&stateEvent);
				return;
			}
			else if (down)
			{
				holdControllerDirection(dx, dy);
			}
			else if (dx == _heldX && dy == _heldY)
			{
				holdControllerDirection(0, 0);
			}
			break;
		}
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
		{
			bool leftStick = (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY);
			if (!leftStick || !_states.back()->usesControllerFocus() || !_states.back()->movesFocusWithLeftStick())
			{
				break;
			}
			// Follow whichever axis is pushed further, once it's pushed far enough
			SDL_Gamepad *gamepad = SDL_GetGamepadFromID(event.gaxis.which);
			int x = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
			// Up and down scroll a list that can scroll, so only left and right move the focus
			int y = _states.back()->getControllerScrollList() ? 0 : SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY);
			int dx = 0, dy = 0;
			if (std::max(std::abs(x), std::abs(y)) >= STICK_THRESHOLD)
			{
				if (std::abs(x) > std::abs(y))
					dx = (x > 0) ? 1 : -1;
				else
					dy = (y > 0) ? 1 : -1;
			}
			if (dx == _stickX && dy == _stickY)
			{
				break;
			}
			bool released = (_heldX == _stickX && _heldY == _stickY);
			_stickX = dx;
			_stickY = dy;
			if ((dx || dy) && !_controllerActive)
			{
				setControllerActive(true);
			}
			else if (dx || dy || released)
			{
				holdControllerDirection(dx, dy);
			}
			break;
		}
		default:
			break;
	}
}

/**
 * Switches between the controller focus and the mouse cursor: the focus
 * hides the cursor and Cross clicks it, the cursor does the opposite.
 * States with a focus switch to it on the first controller input,
 * others only when they move the focus themselves.
 * @param active Is the controller focus in use?
 */
void Game::setControllerActive(bool active)
{
	if (_controllerActive == active)
	{
		return;
	}
	_controllerActive = active;
	updateControllerFocus();
	if (!active)
	{
		holdControllerDirection(0, 0);
	}
}

/**
 * Checks if the controller focus is shown on the current state,
 * which it is while in use, on a state that uses one or has given one.
 * @return Is it shown?
 */
bool Game::isControllerFocusShown() const
{
	State *state = _states.back();
	return _controllerActive && (state->usesControllerFocus() || state->getControllerFocus());
}

/**
 * Shows the controller focus on the current state while it's in use,
 * and the mouse cursor otherwise.
 */
void Game::updateControllerFocus()
{
	_controllerFocusShown = isControllerFocusShown();
	_cursor->setVisible(_mouseActive && !_controllerFocusShown);
	for (auto* state : _states)
	{
		state->showControllerFocus(state == _states.back() && isControllerFocusShown());
	}
	hoverControllerFocus();
}

/**
 * Moves the mouse cursor with the right stick, faster the further it's
 * pushed. Moving it switches from the controller focus to the cursor.
 */
void Game::moveCursorWithStick()
{
	Uint64 now = SDL_GetTicks();
	float seconds = std::min((now - _lastCursorMove) / 1000.0f, 0.1f);
	_lastCursorMove = now;

	float x = getGamepadAxis(SDL_GAMEPAD_AXIS_RIGHTX);
	float y = getGamepadAxis(SDL_GAMEPAD_AXIS_RIGHTY);
	if ((x == 0 && y == 0) || !_mouseActive || _states.back()->handlesRightStick())
	{
		return;
	}
	setControllerActive(false);
	revealCursor();
	// Squared, for finer control when barely pushed
	float distance = CURSOR_SPEED * seconds;
	float mouseX, mouseY;
	SDL_GetMouseState(&mouseX, &mouseY);
	mouseX += x * std::abs(x) * distance * _screen->getXScale();
	mouseY += y * std::abs(y) * distance * _screen->getYScale();
	int width, height;
	SDL_GetWindowSize(_screen->getWindow(), &width, &height);
	float marginX = CURSOR_EDGE_MARGIN * _screen->getXScale();
	float marginY = CURSOR_EDGE_MARGIN * _screen->getYScale();
	SDL_WarpMouseInWindow(_screen->getWindow(), std::clamp(mouseX, marginX, width - 1 - marginX), std::clamp(mouseY, marginY, height - 1 - marginY));
}

/**
 * Scrolls the state's list that can scroll with the left stick, faster
 * the further it's pushed up or down, on states where the stick moves
 * the controller focus. With the focus on the list, its row follows.
 */
void Game::scrollListWithStick()
{
	Uint64 now = SDL_GetTicks();
	float seconds = std::min((now - _lastListScroll) / 1000.0f, 0.1f);
	_lastListScroll = now;

	State *state = _states.back();
	float y = getGamepadAxis(SDL_GAMEPAD_AXIS_LEFTY);
	TextList *list = (state->usesControllerFocus() && state->movesFocusWithLeftStick()) ? state->getControllerScrollList() : 0;
	if (y == 0 || !list)
	{
		_stickScroll = 0;
		return;
	}
	// Squared, for finer control when barely pushed, keeping the part of a row left over for the next frames
	_stickScroll += y * std::abs(y) * LIST_SCROLL_SPEED * seconds;
	int rows = (int)_stickScroll;
	_stickScroll -= rows;
	if (rows != 0)
	{
		list->scrollWithController(rows);
		hoverControllerFocus();
	}
}

/**
 * Moves the controller focus in a direction, and keeps
 * moving it there while the direction is held.
 * @param dx Horizontal direction, 0 to stop holding.
 * @param dy Vertical direction, 0 to stop holding.
 */
void Game::holdControllerDirection(int dx, int dy)
{
	_heldX = dx;
	_heldY = dy;
	if (dx || dy)
	{
		_nextFocusRepeat = SDL_GetTicks() + FOCUS_REPEAT_DELAY;
		_states.back()->moveControllerFocus(dx, dy);
		updateControllerFocus();
	}
}

/**
 * Clicks the element with the controller focus, sending the same mouse
 * button events a mouse would send over it, with the mouse button the
 * element maps the controller button to. Without the focus, it clicks
 * at the cursor with the mouse button the state maps it to.
 * @param button Controller button.
 * @param down Is the button pressed or released?
 */
void Game::sendControllerClick(SDL_GamepadButton button, bool down)
{
	if (!_mouseActive)
	{
		return;
	}
	if (isControllerFocusShown())
	{
		InteractiveSurface *focus = _states.back()->getControllerFocus();
		Uint8 mouseButton = focus ? focus->getControllerClick(button) : 0;
		if (mouseButton)
		{
			int x, y;
			float windowX, windowY;
			focus->getControllerClickPoint(x, y);
			screenToWindow(x, y, windowX, windowY);
			sendClickAt(windowX, windowY, mouseButton, down);
			if (!down)
			{
				// The click can move the focus, like putting down an item
				hoverControllerFocus();
			}
		}
	}
	else if (_cursorHidden && !_states.back()->handlesRightStick())
	{
		// Show where the cursor is before clicking with it, unless the state
		// shows where it clicks its own way, like the battlescape's marker
		if (down)
		{
			revealCursor();
		}
	}
	else if (Uint8 mouseButton = _states.back()->getCursorClick(button))
	{
		float x, y;
		SDL_GetMouseState(&x, &y);
		sendClickAt(x, y, mouseButton, down);
	}
}

/**
 * Sends the mouse button events a mouse would send at a window position.
 * @param x Horizontal position in the window.
 * @param y Vertical position in the window.
 * @param mouseButton Mouse button to press or release.
 * @param down Is the button pressed or released?
 */
void Game::sendClickAt(float x, float y, Uint8 mouseButton, bool down)
{
	SDL_Event event = {};
	event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	event.button.button = mouseButton;
	event.button.down = down;
	event.button.clicks = 1;
	event.button.x = x;
	event.button.y = y;
	handleEvent(&event);
}

/**
 * Moves the mouse hover to the element with the controller focus, as if
 * the mouse moved over it, so it shows what it shows on hover, like names.
 */
void Game::hoverControllerFocus()
{
	InteractiveSurface *focus = _states.back()->getControllerFocus();
	if (!isControllerFocusShown() || !focus || !_mouseActive)
	{
		return;
	}
	int x, y;
	focus->getControllerClickPoint(x, y);
	SDL_Event event = {};
	event.type = SDL_EVENT_MOUSE_MOTION;
	screenToWindow(x, y, event.motion.x, event.motion.y);
	handleEvent(&event);
}

/**
 * Moves the mouse cursor to a position on the screen, as if the mouse
 * moved there, for states that move it with the controller their own way.
 * A cursor hidden until it moves stays hidden.
 * @param x Horizontal screen position.
 * @param y Vertical screen position.
 */
void Game::moveCursor(int x, int y)
{
	float windowX, windowY;
	screenToWindow(x, y, windowX, windowY);
	SDL_WarpMouseInWindow(_screen->getWindow(), windowX, windowY);
	// The warp comes back as a mouse motion, which isn't the mouse moving
	_warpX = windowX;
	_warpY = windowY;
	_warpPending = true;
}

/**
 * Hides the mouse cursor until the mouse or the right stick moves it,
 * for when what's under it moves instead, like the globe spinning, or
 * when something else shows where it is, like the battlescape's marker.
 * Clicking with the controller only shows it again, unless the state
 * handles the right stick its own way.
 */
void Game::hideCursorUntilMoved()
{
	_cursorHidden = true;
}

/**
 * Checks if a mouse event only reports the game moving the cursor
 * with moveCursor(), rather than the mouse moving.
 * @param event Mouse event.
 * @return True for the motion the last move sends.
 */
bool Game::isCursorWarp(const SDL_Event &event)
{
	if (!_warpPending || event.type != SDL_EVENT_MOUSE_MOTION
		|| std::abs(event.motion.x - _warpX) >= 1 || std::abs(event.motion.y - _warpY) >= 1)
	{
		return false;
	}
	_warpPending = false;
	return true;
}

/**
 * Shows the mouse cursor again after it was hidden until it moves.
 */
void Game::revealCursor()
{
	_cursorHidden = false;
}

/**
 * Converts a position on the screen, in the game's pixels,
 * into a position in the window, the way mouse events report it.
 * @param x Horizontal screen position.
 * @param y Vertical screen position.
 * @param windowX Horizontal window position.
 * @param windowY Vertical window position.
 */
void Game::screenToWindow(int x, int y, float &windowX, float &windowY) const
{
	windowX = x * _screen->getXScale() + _screen->getCursorLeftBlackBand();
	windowY = y * _screen->getYScale() + _screen->getCursorTopBlackBand();
}

/**
 * Presses or releases a key for the controller, the same way the keyboard would.
 * @param key Key to press.
 * @param down Is the key pressed or released?
 */
void Game::sendControllerKey(SDL_Keycode key, bool down)
{
	SDL_Event event = {};
	event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	event.key.key = key;
	event.key.scancode = SDL_GetScancodeFromKey(key, NULL);
	event.key.down = down;
	handleEvent(&event);
}

/**
 * Stops the state machine and the game is shut down.
 */
void Game::quit()
{
	// Hard-learned lesson: there's a billion+ situations, where this causes a corrupted save and subsequent crashes. It's not worth it!
#if 0
	// Always save ironman
	if (_save != 0 && _save->isIronman() && !_save->getName().empty())
	{
		std::string filename = CrossPlatform::sanitizeFilename(_save->getName()) + ".sav";
		_save->save(filename, _mod);
	}
#endif
	_quit = true;
}

/**
 * Changes the audio volume of the music and
 * sound effect channels.
 * @param sound Sound volume, from 0 to Audio::MAX_VOLUME.
 * @param music Music volume, from 0 to Audio::MAX_VOLUME.
 * @param ui UI volume, from 0 to Audio::MAX_VOLUME.
 */
void Game::setVolume(int sound, int music, int ui)
{
	if (!Options::mute)
	{
		if (sound >= 0)
		{
			sound = volumeExponent(sound) * (double)Audio::MAX_VOLUME;
			Audio::setChannelVolume(-1, sound);
			if (_save && _save->getSavedBattle())
			{
				Audio::setChannelVolume(3, sound * _save->getSavedBattle()->getAmbientVolume());
			}
			else
			{
				// channel 3: reserved for ambient sound effect.
				Audio::setChannelVolume(3, sound / 2);
			}
			// channel 4: reserved for unit responses
			Audio::setChannelVolume(4, sound);
		}
		if (music >= 0)
		{
			music = volumeExponent(music) * (double)Audio::MAX_VOLUME;
			Audio::setMusicVolume(music);
		}
		if (ui >= 0)
		{
			ui = volumeExponent(ui) * (double)Audio::MAX_VOLUME;
			Audio::setChannelVolume(1, ui);
			Audio::setChannelVolume(2, ui);
		}
	}
}

double Game::volumeExponent(int volume)
{
	return (exp(log(Game::VOLUME_GRADIENT + 1.0) * volume / (double)Audio::MAX_VOLUME) -1.0 ) / Game::VOLUME_GRADIENT;
}

/**
 * Pops all the states currently in stack and pushes in the new state.
 * A shortcut for cleaning up all the old states when they're not necessary
 * like in one-way transitions.
 * @param state Pointer to the new state.
 */
void Game::setState(State *state)
{
	while (!_states.empty())
	{
		popState();
	}
	pushState(state);
	_init = false;
}

/**
 * Pushes a new state into the top of the stack and initializes it.
 * The new state will be used once the next game cycle starts.
 * @param state Pointer to the new state.
 */
void Game::pushState(State *state)
{
	_states.push_back(state);
	_init = false;
}

/**
 * Pops the last state from the top of the stack. Since states
 * can't actually be deleted mid-cycle, it's moved into a separate queue
 * which is cleared at the start of every cycle, so the transition
 * is seamless.
 */
void Game::popState()
{
	_deleted.push_back(_states.back());
	_states.pop_back();
	_init = false;
}

/**
 * Sets a new saved game for the game to use.
 * @param save Pointer to the saved game.
 */
void Game::setSavedGame(SavedGame *save)
{
	delete _save;
	_save = save;
}

/**
 * Loads the mods specified in the game options.
 */
void Game::loadMods()
{
	Mod::resetGlobalStatics();
	delete _mod;
	_mod = new Mod();
	_mod->loadAll();
}

/**
 * Sets whether the mouse is activated.
 * If it is, mouse events are processed, otherwise
 * they are ignored and the cursor is hidden.
 * @param active Is mouse activated?
 */
void Game::setMouseActive(bool active)
{
	_mouseActive = active;
	_cursor->setVisible(active && !isControllerFocusShown());
}

/**
 * Gets how far a stick or trigger is pushed on the connected controllers.
 * The dead zone around its rest position is ignored, and the rest scaled
 * back to the full range.
 * @param axis Stick direction or trigger.
 * @return From -1 to 1 for sticks, from 0 to 1 for triggers.
 */
float Game::getGamepadAxis(SDL_GamepadAxis axis) const
{
	float value = 0;
	int count = 0;
	SDL_JoystickID *gamepads = SDL_GetGamepads(&count);
	for (int i = 0; i < count; ++i)
	{
		SDL_Gamepad *gamepad = SDL_GetGamepadFromID(gamepads[i]);
		float pushed = gamepad ? SDL_GetGamepadAxis(gamepad, axis) / (float)SDL_JOYSTICK_AXIS_MAX : 0;
		if (std::abs(pushed) > std::abs(value))
		{
			value = pushed;
		}
	}
	SDL_free(gamepads);
	if (std::abs(value) < STICK_DEAD_ZONE)
	{
		return 0;
	}
	float sign = (value > 0) ? 1.0f : -1.0f;
	return std::clamp((value - sign * STICK_DEAD_ZONE) / (1 - STICK_DEAD_ZONE), -1.0f, 1.0f);
}


/**
 * Returns whether current state is *state
 * @param state The state to test against the stack state
 * @return Is state the current state?
 */
bool Game::isState(State *state) const
{
	return !_states.empty() && _states.back() == state;
}

/**
 * Returns whether a UfopaediaStartState is in the background.
 * @return Is there a UfopaediaStartState in the background?
 */
bool Game::containsUfopaediaStartState() const
{
	for (auto* state : _states)
	{
		auto* pedia = dynamic_cast<UfopaediaStartState*>(state);
		if (pedia)
		{
			return true;
		}
	}
	return false;
}

/**
 * Returns whether a NotesState is in the background.
 * @return Is there a NotesState in the background?
 */
bool Game::containsNotesState() const
{
	for (auto* state : _states)
	{
		auto* notes = dynamic_cast<NotesState*>(state);
		if (notes)
		{
			return true;
		}
	}
	return false;
}

/**
 * Returns the GeoscapeState from the background (if available).
 * @return Pointer to GeoscapeState, or nullptr if not available.
 */
GeoscapeState* Game::getGeoscapeState() const
{
	for (auto* state : _states)
	{
		auto* geoscape = dynamic_cast<GeoscapeState*>(state);
		if (geoscape)
		{
			return geoscape;
		}
	}
	return nullptr;
}

/**
 * Checks if the game is currently quitting.
 * @return whether the game is shutting down or not.
 */
bool Game::isQuitting() const
{
	return _quit;
}

/**
 * Loads the most appropriate languages
 * given current system and game options.
 */
void Game::loadLanguages()
{
	const std::string defaultLang = "en-US";
	std::string currentLang = defaultLang;

	// No language set, detect based on system
	if (Options::language.empty())
	{
		std::string locale = CrossPlatform::getLocale();
		std::string lang = locale.substr(0, locale.find_first_of('-'));
		// Try to load full locale
		if (Language::isSupported(locale) && FileMap::fileExists("Language/" + locale + ".yml"))
		{
			currentLang = locale;
		}
		else
		{
			// Try to load language locale
			if (Language::isSupported(lang) && FileMap::fileExists("Language/" + lang + ".yml"))
			{
				currentLang = lang;
			}
			// Give up, use default
			else
			{
				currentLang = defaultLang;
			}
		}
	}
	else
	{
		// Use options language
		if (FileMap::fileExists("Language/" + Options::language + ".yml"))
		{
			currentLang = Options::language;
		}
		// Language not found, use default
		else
		{
			currentLang = defaultLang;
		}
	}
	Options::language = currentLang;

	delete _lang;
	_lang = new Language();

	const std::string dirLanguage = "Language/";
	const std::string dirLanguageAndroid = "Language/Android/";
	const std::string dirLanguageOXCE = "Language/OXCE/";
	const std::string dirLanguageTechnical = "Language/Technical/";

	const std::string defaultLangYml = defaultLang + ".yml";
	const std::string currentLangYml = currentLang + ".yml";

	// get vertical VFS map slices for the four filenames,
	// then submit frecs in lockstep to the _lang->loadFile().

	auto slice = FileMap::getSlice(dirLanguage + defaultLangYml);
	auto sliceAndroid = FileMap::getSlice(dirLanguageAndroid + defaultLangYml);
	auto sliceOXCE = FileMap::getSlice(dirLanguageOXCE + defaultLangYml);
	auto sliceTechnical = FileMap::getSlice(dirLanguageTechnical + defaultLangYml);

	auto slice2 = FileMap::getSlice(dirLanguage + currentLangYml);
	auto sliceAndroid2 = FileMap::getSlice(dirLanguageAndroid + currentLangYml);
	auto sliceOXCE2 = FileMap::getSlice(dirLanguageOXCE + currentLangYml);
	auto sliceTechnical2 = FileMap::getSlice(dirLanguageTechnical + currentLangYml);

	bool twoLangs = currentLang != defaultLang;
	for (size_t i = 0; i < slice.size(); ++i) {
		if (slice[i]) { _lang->loadFile(slice[i]); }
		if (twoLangs && slice2[i]) { _lang->loadFile(slice2[i]); }
		if (sliceAndroid[i]) { _lang->loadFile(sliceAndroid[i]); }
		if (twoLangs && sliceAndroid2[i]) { _lang->loadFile(sliceAndroid2[i]); }
		if (sliceOXCE[i]) { _lang->loadFile(sliceOXCE[i]); }
		if (twoLangs && sliceOXCE2[i]) { _lang->loadFile(sliceOXCE2[i]); }
		if (sliceTechnical[i]) { _lang->loadFile(sliceTechnical[i]); }
		if (twoLangs && sliceTechnical2[i]) { _lang->loadFile(sliceTechnical2[i]); }
	}

	_lang->loadRule(_mod->getExtraStrings(), defaultLang);
	if (twoLangs)
		_lang->loadRule(_mod->getExtraStrings(), currentLang);
}

/**
 * Initializes the audio subsystem.
 */
void Game::initAudio()
{
	SDL_AudioFormat format = SDL_AUDIO_S16;
	if (Options::audioBitDepth == 8)
		format = SDL_AUDIO_S8;

	int minChunk = Options::audioSampleRate / 11025 * 512;
	Options::audioChunkSize = std::max(minChunk, Options::audioChunkSize);

	if (!Audio::init(Options::audioSampleRate, format, Options::audioChunkSize))
	{
		Log(LOG_ERROR) << SDL_GetError();
		Log(LOG_WARNING) << "Sound device failed, audio disabled.";
		Options::mute = true;
	}
	else
	{
		Log(LOG_INFO) << "SDL_mixer initialized successfully.";
		setVolume(Options::soundVolume, Options::musicVolume, Options::uiVolume);
	}
}

/**
 * Is CTRL pressed?
 */
bool Game::isCtrlPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _ctrl)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
}

/**
 * Is ALT pressed?
 */
bool Game::isAltPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _alt)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_ALT) != 0;
}

/**
 * Is SHIFT pressed?
 */
bool Game::isShiftPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _shift)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
}

/**
 * Is LMB pressed?
 */
bool Game::isLeftClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_LEFT) && !_rmb && !_mmb;
	}
	return (action->getDetails()->button.button == SDL_BUTTON_LEFT);
}

/**
 * Is RMB pressed?
 */
bool Game::isRightClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_RIGHT) || ((action->getDetails()->button.button == SDL_BUTTON_LEFT) && _rmb);
	}
	return (action->getDetails()->button.button == SDL_BUTTON_RIGHT);
}

/**
 * Is MMB pressed?
 */
bool Game::isMiddleClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_MIDDLE) || ((action->getDetails()->button.button == SDL_BUTTON_LEFT) && _mmb);
	}
	return (action->getDetails()->button.button == SDL_BUTTON_MIDDLE);
}

/**
 * Resets the touch button flags.
 */
void Game::resetTouchButtonFlags()
{
	_ctrl = false;
	_alt = false;
	_shift = false;
	_rmb = false;
	_mmb = false;
	_scrollStep = 1;
}

}
