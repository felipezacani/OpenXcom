// Draws the game's 8-bit frame on the GPU renderer: each pixel holds a palette index,
// which is looked up in a 256x1 palette texture.
// On the battlescape the map's pixels are then tinted by the colour of the steady light on the
// tile under them, found by undoing the isometric projection, and brightened by the glow of
// flashes there, which can go beyond what the palette shows.
// Run build-shaders.sh after changing this file.

cbuffer Light : register(b0, space3)
{
    float4 u_frameSize;  // xy: frame size in pixels, z: 1 when the map is lit
    float4 u_mapRect;    // where the map surface is on the frame: x, y, width, height
    float4 u_tileOrigin; // xy: frame position of the middle of tile (0, 0) on the viewed level, zw: half a tile's width and height
    float4 u_mapSize;    // xy: map size in tiles
};

Texture2D u_frame : register(t0, space2);
SamplerState u_frameSampler : register(s0, space2);
Texture2D u_palette : register(t1, space2);
SamplerState u_paletteSampler : register(s1, space2);
Texture2D u_map : register(t2, space2);
SamplerState u_mapSampler : register(s2, space2);
Texture2D u_tints : register(t3, space2);
SamplerState u_tintSampler : register(s3, space2);
Texture2D u_glows : register(t4, space2);
SamplerState u_glowSampler : register(s4, space2);

struct PSInput {
    float4 v_color : COLOR0;
    float2 v_uv : TEXCOORD0;
};

struct PSOutput {
    float4 o_color : SV_Target;
};

PSOutput main(PSInput input) {
    PSOutput output;
    float index = round(u_frame.Sample(u_frameSampler, input.v_uv).r * 255.0);
    float3 color = u_palette.Sample(u_paletteSampler, float2((index + 0.5) / 256.0, 0.5)).rgb;

    if (u_frameSize.z > 0.5)
    {
        float2 pixel = floor(input.v_uv * u_frameSize.xy) + 0.5;
        float2 mapPixel = pixel - u_mapRect.xy;
        if (all(mapPixel >= 0.0) && all(mapPixel < u_mapRect.zw))
        {
            // only pixels the map drew itself, not the interface on top of it
            float mapIndex = round(u_map.Sample(u_mapSampler, mapPixel / u_mapRect.zw).r * 255.0);
            if (mapIndex == index)
            {
                float2 d = (pixel - u_tileOrigin.xy) / u_tileOrigin.zw;
                float2 tile = float2(d.x + d.y, d.y - d.x) * 0.5;
                float2 uv = (tile + 0.5) / u_mapSize.xy;
                color *= u_tints.Sample(u_tintSampler, uv).rgb + u_glows.Sample(u_glowSampler, uv).rgb;
            }
        }
    }

    output.o_color = float4(color, 1.0) * input.v_color;
    return output;
}
