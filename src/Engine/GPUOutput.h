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
#include <vector>

namespace OpenXcom
{

/**
 * The coloured light on the battlescape map, for the GPU output to tint the frame with.
 */
struct LightOverlay
{
	/// The map's own 8-bit pixels, to tell them from the interface drawn over the map.
	SDL_Surface *map;
	/// Where the map surface is on the frame.
	int mapX, mapY;
	/// Frame position of the middle of tile (0, 0) on the viewed level.
	float tileX, tileY;
	/// Half a tile's width and height on screen.
	float tileHalfWidth, tileHalfHeight;
	/// Colour of the steady light on each tile of the viewed level, as RGBA bytes, row by row;
	/// alpha is how strongly the tile shines, for bloom.
	const std::vector<Uint8> *tints;
	/// Colour and strength of the flashes on each tile, added to the tint, in the same layout;
	/// alpha is the heat of fires, for the haze above them.
	const std::vector<Uint8> *glows;
	/// Map size in tiles.
	int tilesX, tilesY;
};

/**
 * Puts the game's 8-bit frame on the window through SDL's GPU renderer.
 * The frame is uploaded at the game's own resolution and drawn with a custom
 * shader, which does the palette lookup and tints the map with coloured light.
 */
class GPUOutput
{
private:
	SDL_Renderer *_renderer;
	SDL_GPUDevice *_device;
	SDL_GPUShader *_shader;
	SDL_GPUSampler *_nearest, *_linear;
	SDL_GPURenderState *_state;
	SDL_Texture *_frame, *_palette, *_map, *_tints, *_glows;
	const SDL_Palette *_paletteShown;
	Uint32 _paletteVersion;
	/// Makes sure a texture exists with the given size, recreating it if needed.
	bool prepareTexture(SDL_Texture *&texture, SDL_PixelFormat format, int width, int height, bool &changed);
	/// Creates the render state that binds the shader's textures.
	bool createState();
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
	bool draw(SDL_Surface *frame, SDL_Palette *palette, const SDL_FRect &area, const LightOverlay *light);
};

}
