// Draws the game's 8-bit frame on the GPU renderer: each pixel holds a palette index,
// which is looked up in a 256x1 palette texture.
// Run build-shaders.sh after changing this file.

Texture2D u_frame : register(t0, space2);
SamplerState u_frameSampler : register(s0, space2);
Texture2D u_palette : register(t1, space2);
SamplerState u_paletteSampler : register(s1, space2);

struct PSInput {
    float4 v_color : COLOR0;
    float2 v_uv : TEXCOORD0;
};

struct PSOutput {
    float4 o_color : SV_Target;
};

PSOutput main(PSInput input) {
    PSOutput output;
    float index = u_frame.Sample(u_frameSampler, input.v_uv).r * 255.0;
    float3 color = u_palette.Sample(u_paletteSampler, float2((index + 0.5) / 256.0, 0.5)).rgb;
    output.o_color = float4(color, 1.0) * input.v_color;
    return output;
}
