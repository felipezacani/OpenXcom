#pragma once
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
#include <SDL3/SDL.h>

namespace OpenXcom
{

/**
 * Puts the game's 8-bit frame on the window through SDL's GPU renderer.
 * The frame is uploaded at the game's own resolution and drawn with a custom
 * shader, which does the palette lookup and is where effects can be added.
 */
class GPUOutput
{
private:
	SDL_Renderer *_renderer;
	SDL_GPUDevice *_device;
	SDL_GPUShader *_shader;
	SDL_GPUSampler *_sampler;
	SDL_GPURenderState *_state;
	SDL_Texture *_frame, *_palette;
	const SDL_Palette *_paletteShown;
	Uint32 _paletteVersion;
public:
	/// Creates an inactive output.
	GPUOutput();
	/// Cleans up the output.
	~GPUOutput();
	/// Sets up the shader on a renderer.
	bool init(SDL_Renderer *renderer);
	/// Frees everything the output created on its renderer.
	void term();
	/// Checks if the output is set up.
	bool isReady() const { return _state != nullptr; }
	/// Draws a frame into an area of the renderer.
	bool draw(SDL_Surface *frame, SDL_Palette *palette, const SDL_FRect &area);
};

}
