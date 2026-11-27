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
#include "GPUOutput.h"
#include "Logger.h"
#include "Shaders/Frame.frag.dxil.h"
#include "Shaders/Frame.frag.msl.h"
#include "Shaders/Frame.frag.spv.h"

namespace OpenXcom
{

GPUOutput::GPUOutput() : _renderer(0), _device(0), _shader(0), _sampler(0), _state(0), _frame(0), _palette(0), _paletteShown(0), _paletteVersion(0)
{
}

GPUOutput::~GPUOutput()
{
	term();
}

/**
 * Sets up the frame shader on a renderer.
 * @param renderer A renderer created with SDL's GPU renderer driver.
 * @return True if the output is ready to draw.
 */
bool GPUOutput::init(SDL_Renderer *renderer)
{
	term();
	_renderer = renderer;
	_device = SDL_GetGPURendererDevice(renderer);
	if (!_device)
	{
		return false;
	}

	SDL_GPUShaderCreateInfo shaderInfo;
	SDL_zero(shaderInfo);
	const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(_device);
	if (formats & SDL_GPU_SHADERFORMAT_SPIRV)
	{
		shaderInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
		shaderInfo.code = Frame_frag_spv;
		shaderInfo.code_size = sizeof(Frame_frag_spv);
		shaderInfo.entrypoint = "main";
	}
	else if (formats & SDL_GPU_SHADERFORMAT_DXIL)
	{
		shaderInfo.format = SDL_GPU_SHADERFORMAT_DXIL;
		shaderInfo.code = Frame_frag_dxil;
		shaderInfo.code_size = sizeof(Frame_frag_dxil);
		shaderInfo.entrypoint = "main";
	}
	else if (formats & SDL_GPU_SHADERFORMAT_MSL)
	{
		shaderInfo.format = SDL_GPU_SHADERFORMAT_MSL;
		shaderInfo.code = Frame_frag_msl;
		shaderInfo.code_size = sizeof(Frame_frag_msl);
		shaderInfo.entrypoint = "main0";
	}
	else
	{
		SDL_SetError("No supported shader format");
		return false;
	}
	shaderInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
	shaderInfo.num_samplers = 2;
	_shader = SDL_CreateGPUShader(_device, &shaderInfo);

	// the palette, one color per texel, read by the shader instead of SDL's own palette lookup
	_palette = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, 256, 1);

	SDL_GPUSamplerCreateInfo samplerInfo;
	SDL_zero(samplerInfo);
	samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
	samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
	samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
	samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	_sampler = SDL_CreateGPUSampler(_device, &samplerInfo);

	if (!_shader || !_palette || !_sampler)
	{
		term();
		return false;
	}

	SDL_GPUTextureSamplerBinding paletteBinding;
	SDL_zero(paletteBinding);
	paletteBinding.texture = (SDL_GPUTexture*)SDL_GetPointerProperty(SDL_GetTextureProperties(_palette), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, NULL);
	paletteBinding.sampler = _sampler;

	SDL_GPURenderStateCreateInfo stateInfo;
	SDL_zero(stateInfo);
	stateInfo.fragment_shader = _shader;
	stateInfo.num_sampler_bindings = 1;
	stateInfo.sampler_bindings = &paletteBinding;
	_state = paletteBinding.texture ? SDL_CreateGPURenderState(renderer, &stateInfo) : 0;
	if (!_state)
	{
		term();
		return false;
	}
	return true;
}

/**
 * Frees everything the output created. Must be called before its renderer is destroyed.
 */
void GPUOutput::term()
{
	SDL_DestroyGPURenderState(_state);
	SDL_DestroyTexture(_frame);
	SDL_DestroyTexture(_palette);
	if (_device)
	{
		SDL_ReleaseGPUSampler(_device, _sampler);
		SDL_ReleaseGPUShader(_device, _shader);
	}
	_renderer = 0;
	_device = 0;
	_shader = 0;
	_sampler = 0;
	_state = 0;
	_frame = 0;
	_palette = 0;
	_paletteShown = 0;
	_paletteVersion = 0;
}

/**
 * Draws a frame into an area of the renderer, scaled with nearest-neighbour filtering.
 * @param frame The game's 8-bit frame.
 * @param palette Palette to show the frame with.
 * @param area Where to draw it, in render coordinates.
 * @return True on success.
 */
bool GPUOutput::draw(SDL_Surface *frame, SDL_Palette *palette, const SDL_FRect &area)
{
	if (!_frame || _frame->w != frame->w || _frame->h != frame->h)
	{
		SDL_DestroyTexture(_frame);
		_frame = SDL_CreateTexture(_renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STREAMING, frame->w, frame->h);
		if (!_frame)
		{
			return false;
		}
		SDL_SetTextureScaleMode(_frame, SDL_SCALEMODE_NEAREST);
		_paletteShown = 0;
	}

	if (_paletteShown != palette || _paletteVersion != palette->version)
	{
		// SDL won't draw an indexed texture without a palette, even though the shader does the lookup
		SDL_SetTexturePalette(_frame, palette);
		const SDL_Rect colors = { 0, 0, SDL_min(palette->ncolors, 256), 1 };
		if (!SDL_UpdateTexture(_palette, &colors, palette->colors, colors.w * sizeof(SDL_Color)))
		{
			return false;
		}
		_paletteShown = palette;
		_paletteVersion = palette->version;
	}

	return SDL_UpdateTexture(_frame, NULL, frame->pixels, frame->pitch) &&
		SDL_SetGPURenderState(_renderer, _state) &&
		SDL_RenderTexture(_renderer, _frame, NULL, &area) &&
		SDL_SetGPURenderState(_renderer, NULL);
}

}
