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

GPUOutput::GPUOutput() : _renderer(0), _device(0), _shader(0), _nearest(0), _linear(0), _state(0), _frame(0), _palette(0), _map(0), _tints(0), _glows(0), _paletteShown(0), _paletteVersion(0)
{
}

GPUOutput::~GPUOutput()
{
	term();
}

/**
 * Creates a GPU sampler with the given filter, clamping at the edges.
 * @param device GPU device.
 * @param filter Filter for both magnification and minification.
 * @return The sampler, or null on failure.
 */
static SDL_GPUSampler *createSampler(SDL_GPUDevice *device, SDL_GPUFilter filter)
{
	SDL_GPUSamplerCreateInfo info;
	SDL_zero(info);
	info.min_filter = filter;
	info.mag_filter = filter;
	info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
	info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
	return SDL_CreateGPUSampler(device, &info);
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
	shaderInfo.num_samplers = 5;
	shaderInfo.num_uniform_buffers = 1;
	_shader = SDL_CreateGPUShader(_device, &shaderInfo);
	_nearest = createSampler(_device, SDL_GPU_FILTER_NEAREST);
	_linear = createSampler(_device, SDL_GPU_FILTER_LINEAR);

	// the palette, one color per texel, read by the shader instead of SDL's own palette lookup;
	// the map and its light get their real size once there is a map to light
	bool changed;
	if (!_shader || !_nearest || !_linear ||
		!prepareTexture(_palette, SDL_PIXELFORMAT_RGBA32, 256, 1, changed) ||
		!prepareTexture(_map, SDL_PIXELFORMAT_INDEX8, 1, 1, changed) ||
		!prepareTexture(_tints, SDL_PIXELFORMAT_RGBA32, 1, 1, changed) ||
		!prepareTexture(_glows, SDL_PIXELFORMAT_RGBA32, 1, 1, changed) ||
		!createState())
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
	SDL_DestroyTexture(_map);
	SDL_DestroyTexture(_tints);
	SDL_DestroyTexture(_glows);
	if (_device)
	{
		SDL_ReleaseGPUSampler(_device, _nearest);
		SDL_ReleaseGPUSampler(_device, _linear);
		SDL_ReleaseGPUShader(_device, _shader);
	}
	_renderer = 0;
	_device = 0;
	_shader = 0;
	_nearest = 0;
	_linear = 0;
	_state = 0;
	_frame = 0;
	_palette = 0;
	_map = 0;
	_tints = 0;
	_glows = 0;
	_paletteShown = 0;
	_paletteVersion = 0;
}

/**
 * Makes sure a streaming texture exists with the given size, recreating it if it has another size.
 * @param texture The texture to check.
 * @param format Its pixel format.
 * @param width Width it needs.
 * @param height Height it needs.
 * @param changed Set to true if the texture was recreated.
 * @return True on success.
 */
bool GPUOutput::prepareTexture(SDL_Texture *&texture, SDL_PixelFormat format, int width, int height, bool &changed)
{
	changed = false;
	if (texture && texture->w == width && texture->h == height)
	{
		return true;
	}
	SDL_DestroyTexture(texture);
	texture = SDL_CreateTexture(_renderer, format, SDL_TEXTUREACCESS_STREAMING, width, height);
	if (!texture)
	{
		return false;
	}
	SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
	changed = true;
	return true;
}

/**
 * Creates the render state with the shader and the textures it reads besides the frame.
 * Must be redone whenever one of those textures is recreated.
 * @return True on success.
 */
bool GPUOutput::createState()
{
	SDL_DestroyGPURenderState(_state);
	_state = 0;

	SDL_Texture *textures[] = { _palette, _map, _tints, _glows };
	SDL_GPUSampler *samplers[] = { _nearest, _nearest, _linear, _linear };
	SDL_GPUTextureSamplerBinding bindings[4];
	for (int i = 0; i < 4; ++i)
	{
		SDL_zero(bindings[i]);
		bindings[i].texture = (SDL_GPUTexture*)SDL_GetPointerProperty(SDL_GetTextureProperties(textures[i]), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, NULL);
		bindings[i].sampler = samplers[i];
		if (!bindings[i].texture)
		{
			return false;
		}
	}

	SDL_GPURenderStateCreateInfo stateInfo;
	SDL_zero(stateInfo);
	stateInfo.fragment_shader = _shader;
	stateInfo.num_sampler_bindings = 4;
	stateInfo.sampler_bindings = bindings;
	_state = SDL_CreateGPURenderState(_renderer, &stateInfo);
	return _state != 0;
}

/**
 * Draws a frame into an area of the renderer, scaled with nearest-neighbour filtering.
 * @param frame The game's 8-bit frame.
 * @param palette Palette to show the frame with.
 * @param area Where to draw it, in render coordinates.
 * @param light Coloured light for the battlescape map, or null if the frame doesn't show one.
 * @return True on success.
 */
bool GPUOutput::draw(SDL_Surface *frame, SDL_Palette *palette, const SDL_FRect &area, const LightOverlay *light)
{
	bool changed;
	if (!prepareTexture(_frame, SDL_PIXELFORMAT_INDEX8, frame->w, frame->h, changed))
	{
		return false;
	}
	if (changed)
	{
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

	// matches the Light constant buffer in Frame.frag.hlsl
	struct
	{
		float frameSize[4];
		float mapRect[4];
		float tileOrigin[4];
		float mapSize[4];
	} uniforms = {
		{ (float)frame->w, (float)frame->h, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f, 1.0f },
		{ 1.0f, 1.0f, 0.0f, 0.0f } };

	if (light)
	{
		bool mapChanged, tintsChanged, glowsChanged;
		if (!prepareTexture(_map, SDL_PIXELFORMAT_INDEX8, light->map->w, light->map->h, mapChanged) ||
			!prepareTexture(_tints, SDL_PIXELFORMAT_RGBA32, light->tilesX, light->tilesY, tintsChanged) ||
			!prepareTexture(_glows, SDL_PIXELFORMAT_RGBA32, light->tilesX, light->tilesY, glowsChanged) ||
			((mapChanged || tintsChanged || glowsChanged) && !createState()) ||
			!SDL_UpdateTexture(_map, NULL, light->map->pixels, light->map->pitch) ||
			!SDL_UpdateTexture(_tints, NULL, light->tints->data(), light->tilesX * 4) ||
			!SDL_UpdateTexture(_glows, NULL, light->glows->data(), light->tilesX * 4))
		{
			return false;
		}
		// the time drives the heat haze; it wraps around before floats lose precision
		const float time = (SDL_GetTicks() % 1000000) / 1000.0f;
		uniforms = {
			{ (float)frame->w, (float)frame->h, 1.0f, time },
			{ (float)light->mapX, (float)light->mapY, (float)light->map->w, (float)light->map->h },
			{ light->tileX, light->tileY, light->tileHalfWidth, light->tileHalfHeight },
			{ (float)light->tilesX, (float)light->tilesY, 0.0f, 0.0f } };
	}

	return SDL_UpdateTexture(_frame, NULL, frame->pixels, frame->pitch) &&
		SDL_SetGPURenderStateFragmentUniforms(_state, 0, &uniforms, sizeof(uniforms)) &&
		SDL_SetGPURenderState(_renderer, _state) &&
		SDL_RenderTexture(_renderer, _frame, NULL, &area) &&
		SDL_SetGPURenderState(_renderer, NULL);
}

}
