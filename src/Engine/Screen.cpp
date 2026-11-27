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
#include "Screen.h"
#include "../resource.h"
#include <algorithm>
#include <sstream>
#include <cmath>
#include <iomanip>
#include <climits>
#include <cstdio>
#include "../lodepng.h"
#include "Exception.h"
#include "Surface.h"
#include "Logger.h"
#include "Action.h"
#include "Options.h"
#include "CrossPlatform.h"
#include "FileMap.h"
#include "Zoom.h"
#include "Timer.h"
#include <SDL3/SDL.h>

namespace OpenXcom
{

const int Screen::ORIGINAL_WIDTH = 320;
const int Screen::ORIGINAL_HEIGHT = 200;

/**
 * Sets up all the internal display flags depending on
 * the current video settings.
 */
void Screen::makeVideoFlags()
{
	_flags = 0;
	if (useOpenGL())
	{
		_flags |= SDL_WINDOW_OPENGL;
		SDL_GL_SetAttribute( SDL_GL_RED_SIZE, 5 );
		SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, 5 );
		SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, 5 );
		SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 16 );
		SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	}
	if (Options::allowResize)
	{
		_flags |= SDL_WINDOW_RESIZABLE;
	}
	if (Options::fullscreen)
	{
		_flags |= SDL_WINDOW_FULLSCREEN;
	}
	if (Options::borderless)
	{
		_flags |= SDL_WINDOW_BORDERLESS;
	}

	_bpp = (use32bitScaler() || useOpenGL()) ? 32 : 8;
	_baseWidth = Options::baseXResolution;
	_baseHeight = Options::baseYResolution;
}


/**
 * Initializes a new display screen for the game to render contents to.
 * The screen is set up based on the current options.
 */
Screen::Screen() : _window(0), _renderer(0), _texture(0), _glContext(0), _screen(0), _baseWidth(ORIGINAL_WIDTH), _baseHeight(ORIGINAL_HEIGHT), _scaleX(1.0), _scaleY(1.0), _flags(0), _numColors(0), _firstColor(0), _pushPalette(false), _flickerFix(false), _lightOverlay(0)
{
	_flickerFix = Options::oxceEnablePaletteFlickerFix;

	resetDisplay();
	memset(deferredPalette, 0, 256*sizeof(SDL_Color));
}

/**
 * Closes the game window and frees the display buffers.
 */
Screen::~Screen()
{
	closeWindow();
}

/**
 * Returns the game window.
 * @return Pointer to the window.
 */
SDL_Window *Screen::getWindow() const
{
	return _window;
}

/**
 * Opens the game window with the current video flags, or updates it if it's already open.
 * A window can't switch between OpenGL and the SDL renderer, so in that case it's recreated.
 * @param width Window width in pixels.
 * @param height Window height in pixels.
 * @return True if the window is ready to draw on.
 */
bool Screen::openWindow(int width, int height)
{
	bool openGL = (_flags & SDL_WINDOW_OPENGL) != 0;
	std::string title;
	if (_window && openGL != ((SDL_GetWindowFlags(_window) & SDL_WINDOW_OPENGL) != 0))
	{
		title = SDL_GetWindowTitle(_window);
		closeWindow();
	}

	if (!_window)
	{
		_window = SDL_CreateWindow(title.c_str(), width, height, _flags);
		if (!_window)
		{
			return false;
		}
		CrossPlatform::setWindowIcon(_window, IDI_ICON1, "openxcom.png");
		SDL_SetWindowMouseGrab(_window, Options::captureMouse);
		if (openGL)
		{
			_glContext = SDL_GL_CreateContext(_window);
		}
		else
		{
			createRenderer();
		}
		if (!_glContext && !_renderer)
		{
			return false;
		}
	}
	else
	{
		SDL_SetWindowFullscreen(_window, Options::fullscreen);
		SDL_SetWindowBordered(_window, !Options::borderless);
		SDL_SetWindowResizable(_window, Options::allowResize);
		SDL_SetWindowSize(_window, width, height);
	}

	if (!Options::fullscreen && Options::rootWindowedMode)
	{
		SDL_SetWindowPosition(_window, Options::windowedModePositionX, Options::windowedModePositionY);
	}
	else if (Options::borderless)
	{
		SDL_SetWindowPosition(_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	}
	SDL_SyncWindow(_window);
	return true;
}

/**
 * Closes the game window along with everything drawing to it.
 */
void Screen::closeWindow()
{
	_gpuOutput.term();
	SDL_DestroyTexture(_texture);
	SDL_DestroyRenderer(_renderer);
	if (_glContext)
	{
		SDL_GL_DestroyContext(_glContext);
	}
	SDL_DestroyWindow(_window);
	SDL_DestroySurface(_screen);
	_texture = 0;
	_renderer = 0;
	_glContext = 0;
	_window = 0;
	_screen = 0;
}

/**
 * Creates the renderer for the window. SDL's GPU renderer comes first, since it can run
 * the frame shader; if it isn't available the default renderer is used instead.
 * @return True if a renderer was created.
 */
bool Screen::createRenderer()
{
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, _window);
	SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER);
	SDL_SetBooleanProperty(props, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_SPIRV_BOOLEAN, true);
	SDL_SetBooleanProperty(props, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_DXIL_BOOLEAN, true);
	SDL_SetBooleanProperty(props, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_MSL_BOOLEAN, true);
	_renderer = SDL_CreateRendererWithProperties(props);
	SDL_DestroyProperties(props);

	if (_renderer)
	{
		if (_gpuOutput.init(_renderer))
		{
			Log(LOG_INFO) << "Using the GPU renderer with the frame shader.";
		}
		else
		{
			Log(LOG_WARNING) << "Couldn't set up the GPU frame shader: " << SDL_GetError();
		}
	}
	else
	{
		Log(LOG_INFO) << "GPU renderer not available: " << SDL_GetError();
		_renderer = SDL_CreateRenderer(_window, NULL);
	}
	return _renderer != 0;
}

/**
 * Checks if frames go through the GPU output: the GPU renderer is running its shader
 * and no OpenGL or CPU scaler has been chosen, as those need the CPU path.
 * @return True if the GPU output draws the frames.
 */
bool Screen::useGPUOutput() const
{
	return _renderer && _gpuOutput.isReady() && _bpp == 8 && !Options::useScaleFilter;
}

/**
 * Sets the coloured light to tint the next frame with. The battlescape map sets it
 * every frame it's shown, and it's cleared once the frame is drawn.
 * @param light The light, which must stay valid until the next flip.
 */
void Screen::setLightOverlay(const LightOverlay *light)
{
	_lightOverlay = light;
}

/**
 * Creates the buffer the game image is scaled into, matching the window size,
 * and the texture that puts it on the window.
 * @return True if the buffer was created.
 */
bool Screen::createScreenBuffer()
{
	SDL_DestroyTexture(_texture);
	SDL_DestroySurface(_screen);
	_texture = 0;

	int width, height;
	SDL_GetWindowSizeInPixels(_window, &width, &height);
	_screen = SDL_CreateSurface(width, height, (_bpp == 8) ? SDL_PIXELFORMAT_INDEX8 : SDL_PIXELFORMAT_XRGB8888);
	if (!_screen || (_bpp == 8 && !SDL_CreateSurfacePalette(_screen)))
	{
		return false;
	}
	if (_renderer)
	{
		_texture = SDL_CreateTexture(_renderer, _screen->format, SDL_TEXTUREACCESS_STREAMING, width, height);
		if (!_texture)
		{
			return false;
		}
		SDL_SetTextureScaleMode(_texture, SDL_SCALEMODE_NEAREST);
		if (_bpp == 8)
		{
			SDL_SetTexturePalette(_texture, SDL_GetSurfacePalette(_screen));
		}
	}
	return true;
}

/**
 * Returns the screen's internal buffer surface. Any
 * contents that need to be shown will be blitted to this.
 * @return Pointer to the buffer surface.
 */
SDL_Surface *Screen::getSurface()
{
	_pushPalette = true;
	return _surface.get();
}

/**
 * Handles screen key shortcuts.
 * @param action Pointer to an action.
 */
void Screen::handle(Action *action)
{
	if (Options::debug)
	{
		if (action->getDetails()->type == SDL_EVENT_KEY_DOWN && action->getDetails()->key.key == SDLK_F8 && (SDL_GetModState() & SDL_KMOD_ALT) != 0)
		{
			switch(Timer::gameSlowSpeed)
			{
				case 1: Timer::gameSlowSpeed = 5; break;
				case 5: Timer::gameSlowSpeed = 15; break;
				default: Timer::gameSlowSpeed = 1; break;
			}
		}
	}

	if (action->getDetails()->type == SDL_EVENT_KEY_DOWN && action->getDetails()->key.key == SDLK_RETURN && (SDL_GetModState() & SDL_KMOD_ALT) != 0)
	{
		Options::fullscreen = !Options::fullscreen;
		resetDisplay();
	}
	else if (action->getDetails()->type == SDL_EVENT_KEY_DOWN && action->getDetails()->key.key == Options::keyScreenshot)
	{
		std::ostringstream ss;
		int i = 0;
		do
		{
			ss.str("");
			ss << Options::getMasterUserFolder() << "screen" << std::setfill('0') << std::setw(3) << i << ".png";
			i++;
		}
		while (CrossPlatform::fileExists(ss.str()));
		screenshot(ss.str());
		return;
	}
}


/**
 * Renders the buffer's contents onto the screen, applying
 * any necessary filters or conversions in the process.
 * If the scaling factor is bigger than 1, the entire contents
 * of the buffer are resized by that factor (eg. 2 = doubled)
 * before being put on screen.
 */
void Screen::flip()
{
	// perform any requested palette update
	if (_flickerFix && _pushPalette && _numColors && SDL_BITSPERPIXEL(_screen->format) == 8)
	{
		if (SDL_BITSPERPIXEL(_screen->format) == 8 && !SDL_SetPaletteColors(SDL_GetSurfacePalette(_screen), &(deferredPalette[_firstColor]), _firstColor, _numColors))
		{
			Log(LOG_DEBUG) << "Display palette doesn't match requested palette";
		}
		_numColors = 0;
		_pushPalette = false;
	}

	if (useGPUOutput())
	{
		// the GPU scales the frame itself
	}
	else if (getWidth() != _baseWidth || getHeight() != _baseHeight || useOpenGL())
	{
		Zoom::flipWithZoom(_surface.get(), _screen, _topBlackBand, _bottomBlackBand, _leftBlackBand, _rightBlackBand, &glOutput);
	}
	else
	{
		SDL_BlitSurface(_surface.get(), 0, _screen, 0);
	}

	// perform any requested palette update
	if (!_flickerFix && _pushPalette && _numColors && SDL_BITSPERPIXEL(_screen->format) == 8)
	{
		if (SDL_BITSPERPIXEL(_screen->format) == 8 && !SDL_SetPaletteColors(SDL_GetSurfacePalette(_screen), &(deferredPalette[_firstColor]), _firstColor, _numColors))
		{
			Log(LOG_DEBUG) << "Display palette doesn't match requested palette";
		}
		_numColors = 0;
		_pushPalette = false;
	}



	if (useGPUOutput())
	{
		const SDL_FRect area = {
			(float)_leftBlackBand,
			(float)_topBlackBand,
			(float)(getWidth() - _leftBlackBand - _rightBlackBand),
			(float)(getHeight() - _topBlackBand - _bottomBlackBand) };
		if (!SDL_SetRenderDrawColor(_renderer, 0, 0, 0, 255) ||
			!SDL_RenderClear(_renderer) ||
			!_gpuOutput.draw(_surface.get(), SDL_GetSurfacePalette(_screen), area, _lightOverlay) ||
			!SDL_RenderPresent(_renderer))
		{
			throw Exception(SDL_GetError());
		}
	}
	else if (_renderer)
	{
		if (!SDL_UpdateTexture(_texture, NULL, _screen->pixels, _screen->pitch) ||
			!SDL_RenderTexture(_renderer, _texture, NULL, NULL) ||
			!SDL_RenderPresent(_renderer))
		{
			throw Exception(SDL_GetError());
		}
	}
	_lightOverlay = 0;
}

/**
 * Clears all the contents out of the internal buffer.
 */
void Screen::clear()
{
	Surface::CleanSdlSurface(_surface.get());
	Surface::CleanSdlSurface(_screen);
}

/**
 * Changes the 8bpp palette used to render the screen's contents.
 * @param colors Pointer to the set of colors.
 * @param firstcolor Offset of the first color to replace.
 * @param ncolors Amount of colors to replace.
 * @param immediately Apply palette changes immediately, otherwise wait for next blit.
 */
void Screen::setPalette(const SDL_Color* colors, int firstcolor, int ncolors, bool immediately)
{
	if (_numColors && (_numColors != ncolors) && (_firstColor != firstcolor))
	{
		// an initial palette setup has not been committed to the screen yet
		// just update it with whatever colors are being sent now
		memmove(&(deferredPalette[firstcolor]), colors, sizeof(SDL_Color)*ncolors);
		_numColors = 256; // all the use cases are just a full palette with 16-color follow-ups
		_firstColor = 0;
	}
	else
	{
		memmove(&(deferredPalette[firstcolor]), colors, sizeof(SDL_Color) * ncolors);
		_numColors = ncolors;
		_firstColor = firstcolor;
	}

	SDL_SetPaletteColors(SDL_GetSurfacePalette(_surface.get()), colors, firstcolor, ncolors);

	// defer actual update of screen until flip()
	if (immediately && SDL_BITSPERPIXEL(_screen->format) == 8 && !SDL_SetPaletteColors(SDL_GetSurfacePalette(_screen), colors, firstcolor, ncolors))
	{
		Log(LOG_DEBUG) << "Display palette doesn't match requested palette";
	}

	// Sanity check
	/*
	SDL_Color *newcolors = SDL_GetSurfacePalette(_screen)->colors;
	for (int i = firstcolor, j = 0; i < firstcolor + ncolors; i++, j++)
	{
		Log(LOG_DEBUG) << (int)newcolors[i].r << " - " << (int)newcolors[i].g << " - " << (int)newcolors[i].b;
		Log(LOG_DEBUG) << (int)colors[j].r << " + " << (int)colors[j].g << " + " << (int)colors[j].b;
		if (newcolors[i].r != colors[j].r ||
			newcolors[i].g != colors[j].g ||
			newcolors[i].b != colors[j].b)
		{
			Log(LOG_ERROR) << "Display palette doesn't match requested palette";
			break;
		}
	}
	*/
}

/**
 * Returns the screen's 8bpp palette.
 * @return Pointer to the palette's colors.
 */
SDL_Color *Screen::getPalette() const
{
	return (SDL_Color*)deferredPalette;
}

/**
 * Returns the width of the screen.
 * @return Width in pixels.
 */
int Screen::getWidth() const
{
	return _screen->w;
}

/**
 * Returns the height of the screen.
 * @return Height in pixels
 */
int Screen::getHeight() const
{
	return _screen->h;
}

/**
 * Resets the screen surfaces based on the current display options,
 * as they don't automatically take effect.
 * @param resetVideo Reset display surface.
 */
void Screen::resetDisplay(bool resetVideo, bool noShaders)
{
	int width = Options::displayWidth;
	int height = Options::displayHeight;
	makeVideoFlags();

	if (!_surface || (SDL_BITSPERPIXEL(_surface->format) != _bpp ||
		_surface->w != _baseWidth ||
		_surface->h != _baseHeight)) // don't reallocate _surface if not necessary, it's a waste of CPU cycles
	{
		if (_bpp == 32)
		{
			std::tie(_buffer, _surface) = Surface::NewPair32Bit(_baseWidth, _baseHeight);
		}
		else
		{
			std::tie(_buffer, _surface) = Surface::NewPair8Bit(_baseWidth, _baseHeight);
		}

		if (SDL_BITSPERPIXEL(_surface->format) == 8)
		{
			SDL_SetPaletteColors(SDL_GetSurfacePalette(_surface.get()), deferredPalette, 0, 255);
		}
	}
	SDL_SetSurfaceColorKey(_surface.get(), false, 0); // turn off color key!

	if (resetVideo || !_screen || SDL_BITSPERPIXEL(_screen->format) != _bpp)
	{
		Log(LOG_INFO) << "Attempting to set display to " << width << "x" << height << "x" << _bpp << "...";
		if (!openWindow(width, height) || !createScreenBuffer())
		{
			Log(LOG_ERROR) << SDL_GetError();
			Log(LOG_INFO) << "Attempting to set display to default resolution...";
			if (!openWindow(640, 400) || !createScreenBuffer())
			{
				if (_flags & SDL_WINDOW_OPENGL)
				{
					Options::useOpenGL = false;
				}
				throw Exception(SDL_GetError());
			}
		}
		Log(LOG_INFO) << "Display set to " << getWidth() << "x" << getHeight() << "x" << (int)SDL_BITSPERPIXEL(_screen->format) << ".";
	}
	else
	{
		clear();
	}

	Options::displayWidth = getWidth();
	Options::displayHeight = getHeight();
	_scaleX = getWidth() / (double)_baseWidth;
	_scaleY = getHeight() / (double)_baseHeight;

	double pixelRatioY = 1.0;
	if (Options::nonSquarePixelRatio && !Options::allowResize)
	{
		pixelRatioY = 1.2;
	}
	bool cursorInBlackBands;
	if (!Options::keepAspectRatio)
	{
		cursorInBlackBands = false;
	}
	else if (Options::fullscreen)
	{
		cursorInBlackBands = Options::cursorInBlackBandsInFullscreen;
	}
	else if (!Options::borderless)
	{
		cursorInBlackBands = Options::cursorInBlackBandsInWindow;
	}
	else
	{
		cursorInBlackBands = Options::cursorInBlackBandsInBorderlessWindow;
	}

	if (_scaleX > _scaleY && Options::keepAspectRatio)
	{
		int targetWidth = (int)floor(_scaleY * (double)_baseWidth);
		_topBlackBand = _bottomBlackBand = 0;
		_leftBlackBand = (getWidth() - targetWidth) / 2;
		if (_leftBlackBand < 0)
		{
			_leftBlackBand = 0;
		}
		_rightBlackBand = getWidth() - targetWidth - _leftBlackBand;
		_cursorTopBlackBand = 0;

		if (cursorInBlackBands)
		{
			_scaleX = _scaleY;
			_cursorLeftBlackBand = _leftBlackBand;
		}
		else
		{
			_cursorLeftBlackBand = 0;
		}
	}
	else if (_scaleY > _scaleX && Options::keepAspectRatio)
	{
		int targetHeight = (int)floor(_scaleX * (double)_baseHeight * pixelRatioY);
		_topBlackBand = (getHeight() - targetHeight) / 2;
		if (_topBlackBand < 0)
		{
			_topBlackBand = 0;
		}
		_bottomBlackBand = getHeight() - targetHeight - _topBlackBand;
		if (_bottomBlackBand < 0)
		{
			_bottomBlackBand = 0;
		}
		_leftBlackBand = _rightBlackBand = 0;
		_cursorLeftBlackBand = 0;

		if (cursorInBlackBands)
		{
			_scaleY = _scaleX;
			_cursorTopBlackBand = _topBlackBand;
		}
		else
		{
			_cursorTopBlackBand = 0;
		}
	}
	else
	{
		_topBlackBand = _bottomBlackBand = _leftBlackBand = _rightBlackBand = _cursorTopBlackBand = _cursorLeftBlackBand = 0;
	}

	if (useOpenGL())
	{
#ifndef __NO_OPENGL
		OpenGL::checkErrors = Options::checkOpenGLErrors;
		glOutput.init(_baseWidth, _baseHeight);
		glOutput.linear = Options::useOpenGLSmoothing; // setting from shader file will override this, though
		if (!noShaders && FileMap::fileExists(Options::useOpenGLShader))
		{
			if (!glOutput.set_shader(Options::useOpenGLShader.c_str()))
			{
				Options::useOpenGLShader = "";
			}
		}
		glOutput.setVSync(Options::vSyncForOpenGL);
#endif
	}

	if (SDL_BITSPERPIXEL(_screen->format) == 8)
	{
		setPalette(getPalette());
	}
}

/**
 * Returns the screen's X scale.
 * @return Scale factor.
 */
double Screen::getXScale() const
{
	return _scaleX;
}

/**
 * Returns the screen's Y scale.
 * @return Scale factor.
 */
double Screen::getYScale() const
{
	return _scaleY;
}

/**
 * Returns the screen's top black forbidden to cursor band's height.
 * @return Height in pixel.
 */
int Screen::getCursorTopBlackBand() const
{
	return _cursorTopBlackBand;
}

/**
 * Returns the screen's left black forbidden to cursor band's width.
 * @return Width in pixel.
 */
int Screen::getCursorLeftBlackBand() const
{
	return _cursorLeftBlackBand;
}

/**
 * Saves a screenshot of the screen's contents.
 * @param filename Filename of the PNG file.
 */
void Screen::screenshot(const std::string &filename) const
{
	SDL_Surface *screenshot = SDL_CreateSurface(getWidth() - getWidth()%4, getHeight(), SDL_PIXELFORMAT_RGB24);

	if (useOpenGL())
	{
#ifndef __NO_OPENGL
		GLenum format = GL_RGB;

		for (int y = 0; y < getHeight(); ++y)
		{
			glReadPixels(0, getHeight()-(y+1), getWidth() - getWidth()%4, 1, format, GL_UNSIGNED_BYTE, ((Uint8*)screenshot->pixels) + y*screenshot->pitch);
		}
		glErrorCheck();
#endif
	}
	else
	{
		if (useGPUOutput())
		{
			// the GPU output doesn't fill the window-sized buffer, so scale the frame into it now
			Zoom::flipWithZoom(_surface.get(), _screen, _topBlackBand, _bottomBlackBand, _leftBlackBand, _rightBlackBand, nullptr);
		}
		SDL_BlitSurface(_screen, 0, screenshot, 0);
	}
	std::vector<unsigned char> out;
	if (SDL_BITSPERPIXEL(_screen->format) == 8 && Options::oxceRawScreenShots)
	{
		SDL_Color *palette = getPalette();
		lodepng::State state;
		for (size_t i = 0; i < 256; ++i)
		{
			SDL_Color color = palette[i];
			lodepng_palette_add(&state.info_png.color, color.r, color.g, color.b, 255);
			lodepng_palette_add(&state.info_raw, color.r, color.g, color.b, 255);
		}
		state.info_png.color.colortype = LCT_PALETTE; //if you comment this line, and create the above palette in info_raw instead, then you get the same image in a RGBA PNG.
		state.info_png.color.bitdepth = 8;
		state.info_raw.colortype = LCT_PALETTE;
		state.info_raw.bitdepth = 8;
		state.encoder.auto_convert = 0; //we specify ourselves exactly what output PNG color mode we want
		unsigned error = lodepng::encode(out, (const unsigned char *)(_surface->pixels), _surface->w, _surface->h, state);
		if (error)
		{
			Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
		}
	}
	else
	{
		unsigned error = lodepng::encode(out, (const unsigned char *)(screenshot->pixels), getWidth() - getWidth()%4, getHeight(), LCT_RGB);
		if (error)
		{
			Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
		}
	}

	SDL_DestroySurface(screenshot);

	CrossPlatform::writeFile(filename, out);
}


/**
 * Check whether a 32bpp scaler has been selected.
 * @return if it is enabled with a compatible resolution.
 */
bool Screen::use32bitScaler()
{
	int w = Options::displayWidth;
	int h = Options::displayHeight;
	int baseW = Options::baseXResolution;
	int baseH = Options::baseYResolution;
	int maxScale = 0;

	if (Options::useHQXFilter)
	{
		maxScale = 4;
	}
	else if (Options::useXBRZFilter)
	{
		maxScale = 6;
	}

	for (int i = 2; i <= maxScale; i++)
	{
		if (w == baseW * i && h == baseH * i)
		{
			return true;
		}
	}
	return false;
}

/**
 * Check if OpenGL is enabled.
 * @return if it is enabled.
 */
bool Screen::useOpenGL()
{
#ifdef __NO_OPENGL
	return false;
#else
	return Options::useOpenGL;
#endif
}

/**
 * Gets the Horizontal offset from the mid-point of the screen, in pixels.
 * @return the horizontal offset.
 */
int Screen::getDX() const
{
	return (_baseWidth - ORIGINAL_WIDTH) / 2;
}

/**
 * Gets the Vertical offset from the mid-point of the screen, in pixels.
 * @return the vertical offset.
 */
int Screen::getDY() const
{
	return (_baseHeight - ORIGINAL_HEIGHT) / 2;
}

/**
 * Changes a given scale, and if necessary, switch the current base resolution.
 * @param type the new scale level.
 * @param width reference to which x scale to adjust.
 * @param height reference to which y scale to adjust.
 * @param change should we change the current scale.
 */
void Screen::updateScale(int type, int &width, int &height, bool change)
{
	double pixelRatioY = 1.0;

	if (Options::nonSquarePixelRatio)
	{
		pixelRatioY = 1.2;
	}

	switch (type)
	{
	case SCALE_15X:
		width = Screen::ORIGINAL_WIDTH * 1.5;
		height = Screen::ORIGINAL_HEIGHT * 1.5;
		break;
	case SCALE_2X:
		width = Screen::ORIGINAL_WIDTH * 2;
		height = Screen::ORIGINAL_HEIGHT * 2;
		break;
	case SCALE_SCREEN_DIV_10:
		width = Options::displayWidth / 10.0;
		height = Options::displayHeight / pixelRatioY / 10.0;
		break;
	case SCALE_SCREEN_DIV_8:
		width = Options::displayWidth / 8.0;
		height = Options::displayHeight / pixelRatioY / 8.0;
		break;
	case SCALE_SCREEN_DIV_6:
		width = Options::displayWidth / 6.0;
		height = Options::displayHeight / pixelRatioY / 6.0;
		break;
	case SCALE_SCREEN_DIV_5:
		width = Options::displayWidth / 5.0;
		height = Options::displayHeight / pixelRatioY / 5.0;
		break;
	case SCALE_SCREEN_DIV_4:
		width = Options::displayWidth / 4.0;
		height = Options::displayHeight / pixelRatioY / 4.0;
		break;
	case SCALE_SCREEN_DIV_3:
		width = Options::displayWidth / 3.0;
		height = Options::displayHeight / pixelRatioY / 3.0;
		break;
	case SCALE_SCREEN_DIV_2:
		width = Options::displayWidth / 2.0;
		height = Options::displayHeight / pixelRatioY  / 2.0;
		break;
	case SCALE_SCREEN:
		width = Options::displayWidth;
		height = Options::displayHeight / pixelRatioY;
		break;
	case SCALE_ORIGINAL:
	default:
		width = Screen::ORIGINAL_WIDTH;
		height = Screen::ORIGINAL_HEIGHT;
		break;
	}

	// don't go under minimum resolution... it's bad, mmkay?
	width = std::max(width, Screen::ORIGINAL_WIDTH);
	height = std::max(height, Screen::ORIGINAL_HEIGHT);

	if (change && (Options::baseXResolution != width || Options::baseYResolution != height))
	{
		Options::baseXResolution = width;
		Options::baseYResolution = height;
	}
}

}
