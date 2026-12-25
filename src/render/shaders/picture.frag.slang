import vkte;

struct Constants
{
	vkte.ImageHandle image;
	float exposure;
	float3 middle_tint;
	float3 edge_tint;
};

[[vk::push_constant]]
ConstantBuffer<Constants, ScalarDataLayout> pc;

// Narkowicz' approximation of the ACES film curve: bright colors get closer to white instead of being cut off
float3 to_display_range(float3 color)
{
	return saturate(color * (2.51 * color + 0.03) / (color * (2.43 * color + 0.59) + 0.14));
}

// the window's image has the values as the display wants them
float3 to_srgb(float3 color)
{
	return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1.0 / 2.4) - 0.055);
}

[shader("fragment")]
float4 main(float4 position : SV_Position, float2 clip_position : TEXCOORD0) : SV_Target0
{
	const float3 color = vkte.get_texture(pc.image).Load(int3(int2(position.xy), 0)).rgb;
	const float edge = smoothstep(0.35, 1.45, length(clip_position));
	return float4(to_srgb(to_display_range(color * pc.exposure)) * lerp(pc.middle_tint, pc.edge_tint, edge), 1.0);
}
