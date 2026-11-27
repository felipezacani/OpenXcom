// Draws the game's 8-bit frame on the GPU renderer: each pixel holds a palette index,
// which is looked up in a 256x1 palette texture.
// On the battlescape the map's pixels are then tinted by the colour of the steady light on the
// tile under them, found by undoing the isometric projection, and brightened by the glow of
// flashes there, which can go beyond what the palette shows. Light sources get a halo of bloom
// around them, and the air above fires shimmers with heat.
// Everything works in whole game pixels, to keep the pixel art crisp.
// Run build-shaders.sh after changing this file.

cbuffer Light : register(b0, space3)
{
    float4 u_frameSize;  // xy: frame size in pixels, z: 1 when the map is lit, w: time in seconds
    float4 u_mapRect;    // where the map surface is on the frame: x, y, width, height
    float4 u_tileOrigin; // xy: frame position of the middle of tile (0, 0) on the viewed level, zw: half a tile's width and height
    float4 u_mapSize;    // xy: map size in tiles
};

// rgb: tint of the steady light, a: how strongly the tile shines (fires, lamps, flares)
Texture2D u_tints : register(t3, space2);
SamplerState u_tintSampler : register(s3, space2);
// rgb: glow of flashes added to the tint, a: heat from fires
Texture2D u_glows : register(t4, space2);
SamplerState u_glowSampler : register(s4, space2);

Texture2D u_frame : register(t0, space2);
SamplerState u_frameSampler : register(s0, space2);
Texture2D u_palette : register(t1, space2);
SamplerState u_paletteSampler : register(s1, space2);
Texture2D u_map : register(t2, space2);
SamplerState u_mapSampler : register(s2, space2);

struct PSInput {
    float4 v_color : COLOR0;
    float2 v_uv : TEXCOORD0;
};

struct PSOutput {
    float4 o_color : SV_Target;
};

static const float BLOOM_STRENGTH = 0.6;
static const float BLOOM_RADIUS = 1.5; // in tiles
static const float HAZE_SHIFT = 1.5; // in pixels, at full heat
static const float HAZE_RISE = 12.0; // how far above the fire the haze sits, in pixels

float frameIndex(float2 pixel)
{
    return round(u_frame.Sample(u_frameSampler, pixel / u_frameSize.xy).r * 255.0);
}

// checks that a pixel shows what the map drew, not the interface on top of it
bool isMapPixel(float2 pixel, float index)
{
    float2 mapPixel = pixel - u_mapRect.xy;
    if (any(mapPixel < 0.0) || any(mapPixel >= u_mapRect.zw))
    {
        return false;
    }
    return round(u_map.Sample(u_mapSampler, mapPixel / u_mapRect.zw).r * 255.0) == index;
}

// texture coordinates of the tile under a pixel, on the viewed level
float2 tileUV(float2 pixel)
{
    float2 d = (pixel - u_tileOrigin.xy) / u_tileOrigin.zw;
    float2 tile = float2(d.x + d.y, d.y - d.x) * 0.5;
    return (tile + 0.5) / u_mapSize.xy;
}

PSOutput main(PSInput input) {
    PSOutput output;
    float2 pixel = floor(input.v_uv * u_frameSize.xy) + 0.5;
    float index = frameIndex(pixel);
    bool lit = u_frameSize.z > 0.5 && isMapPixel(pixel, index);

    if (lit)
    {
        // heat haze: rows above a fire shift sideways in a wave
        float heat = u_glows.Sample(u_glowSampler, tileUV(pixel + float2(0.0, HAZE_RISE))).a;
        float shift = round(sin(pixel.y * 0.8 + u_frameSize.w * 5.0) * heat * HAZE_SHIFT);
        if (shift != 0.0)
        {
            float2 shifted = pixel + float2(shift, 0.0);
            float shiftedIndex = frameIndex(shifted);
            if (isMapPixel(shifted, shiftedIndex))
            {
                index = shiftedIndex;
            }
        }
    }

    float3 color = u_palette.Sample(u_paletteSampler, float2((index + 0.5) / 256.0, 0.5)).rgb;

    if (lit)
    {
        float2 uv = tileUV(pixel);
        float4 tint = u_tints.Sample(u_tintSampler, uv);
        float3 glow = u_glows.Sample(u_glowSampler, uv).rgb;
        color *= tint.rgb + glow;

        // bloom: light in the air around shining tiles and flashes, added even over dark pixels
        float3 bloom = tint.rgb * tint.a + glow;
        float2 step = BLOOM_RADIUS / u_mapSize.xy;
        for (int i = 0; i < 8; ++i)
        {
            float angle = i * 0.7853982;
            float2 tapUV = uv + float2(cos(angle), sin(angle)) * step;
            float4 tapTint = u_tints.Sample(u_tintSampler, tapUV);
            bloom += tapTint.rgb * tapTint.a + u_glows.Sample(u_glowSampler, tapUV).rgb;
        }
        color += bloom / 9.0 * BLOOM_STRENGTH;
    }

    output.o_color = float4(saturate(color), 1.0) * input.v_color;
    return output;
}
