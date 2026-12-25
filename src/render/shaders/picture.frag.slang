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

// as the display shows it
float3 get_color(int2 pixel) { return to_srgb(to_display_range(vkte.get_texture(pc.image).Load(int3(pixel, 0)).rgb * pc.exposure)); }

float3 read_color(float2 place) { return to_srgb(to_display_range(vkte.get_texture(pc.image).SampleLevel(place, 0.0).rgb * pc.exposure)); }

float get_brightness(float3 color) { return dot(color, float3(0.299, 0.587, 0.114)); }

// Timothy Lottes' FXAA in its short form: edges are blurred along their direction.
float3 get_smooth_color(float2 position)
{
	uint width, height;
	vkte.get_texture(pc.image).GetDimensions(width, height);
	const int2 last = int2(width, height) - 1;
	const int2 pixel = int2(position);
	const float3 center = get_color(pixel);
	const float middle = get_brightness(center);
	const float above_left = get_brightness(get_color(clamp(pixel + int2(-1, -1), int2(0), last)));
	const float above_right = get_brightness(get_color(clamp(pixel + int2(1, -1), int2(0), last)));
	const float below_left = get_brightness(get_color(clamp(pixel + int2(-1, 1), int2(0), last)));
	const float below_right = get_brightness(get_color(clamp(pixel + int2(1, 1), int2(0), last)));
	const float darkest = min(middle, min(min(above_left, above_right), min(below_left, below_right)));
	const float brightest = max(middle, max(max(above_left, above_right), max(below_left, below_right)));
	if (brightest - darkest < max(0.045, brightest * 0.14)) return center;
	float2 direction = float2(below_left + below_right - above_left - above_right, above_left + below_left - above_right - below_right);
	const float reduction = max((above_left + above_right + below_left + below_right) * 0.25 / 8.0, 1.0 / 128.0);
	direction = clamp(direction / (min(abs(direction.x), abs(direction.y)) + reduction), float2(-8.0), float2(8.0));
	const float2 size = float2(width, height);
	const float3 close = 0.5 * (read_color((position + direction * (1.0 / 3.0 - 0.5)) / size) + read_color((position + direction * (2.0 / 3.0 - 0.5)) / size));
	const float3 far = close * 0.5 + 0.25 * (read_color((position + direction * (-0.5)) / size) + read_color((position + direction * (0.5)) / size));
	const float result = get_brightness(far);
	return result < darkest || result > brightest ? close : far;
}

[shader("fragment")]
float4 main(float4 position : SV_Position, float2 clip_position : TEXCOORD0) : SV_Target0
{
	const float edge = smoothstep(0.35, 1.45, length(clip_position));
	return float4(get_smooth_color(position.xy) * lerp(pc.middle_tint, pc.edge_tint, edge), 1.0);
}
