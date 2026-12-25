import vkte;
import scene_common;

struct Constants
{
	float4x4 from_clip_space;
	vkte.BufferHandle scene;
	vkte.ImageHandle depth;
};

[[vk::push_constant]]
ConstantBuffer<Constants, ScalarDataLayout> pc;

// Which part of the sky's light gets into corners and below things: it looks for something close that is higher than the surface. It has half the size of the picture.

float3 get_position(scene.Scene environment, float2 pixel, float value)
{
	const float2 clip = pixel * environment.pixel_size * 2.0 - 1.0;
	const float4 position = mul(pc.from_clip_space, float4(clip.x, -clip.y, value, 1.0));
	return position.xyz / position.w;
}

[shader("fragment")]
float4 main(float4 position : SV_Position) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	// in meters
	static const float radius = 0.8;
	static const uint count = 8;
	const float2 pixel = floor(position.xy) * 2.0 + 0.5;
	let depth = vkte.get_texture(pc.depth);
	const float value = depth.Load(int3(int2(pixel), 0)).r;
	if (value >= 1.0) return float4(1.0);
	const float3 center = get_position(environment, pixel, value);
	const float distance = length(center - environment.camera_position);
	// far away, it couldn't be seen
	static const float max_distance = 90.0;
	if (distance > max_distance) return float4(1.0);

	// the side that belongs to the same surface tells the normal
	const float3 right = get_position(environment, pixel + float2(1.0, 0.0), depth.Load(int3(int2(pixel) + int2(1, 0), 0)).r) - center;
	const float3 left = center - get_position(environment, pixel - float2(1.0, 0.0), depth.Load(int3(int2(pixel) - int2(1, 0), 0)).r);
	const float3 below = get_position(environment, pixel + float2(0.0, 1.0), depth.Load(int3(int2(pixel) + int2(0, 1), 0)).r) - center;
	const float3 above = center - get_position(environment, pixel - float2(0.0, 1.0), depth.Load(int3(int2(pixel) - int2(0, 1), 0)).r);
	const float3 across = dot(right, right) < dot(left, left) ? right : left;
	const float3 down = dot(below, below) < dot(above, above) ? below : above;
	float3 normal = normalize(cross(down, across));
	if (dot(normal, environment.camera_position - center) < 0.0) normal = -normal;

	// how large the radius is there on the screen
	const float3 middle = environment.project(center);
	const float size = clamp(length(environment.project(center + normalize(across) * radius).xy - middle.xy), 4.0, 160.0);
	// different for the pixels that the next step puts together
	const uint2 tile = uint2(position.xy) & 3;
	const float turn = (float(tile.x * 4 + tile.y) + 0.5) / 16.0 * 6.2831853;
	const float bias = 0.02 + distance * 0.0015;
	float sum = 0.0;
	for (uint i = 0; i < count; i++)
	{
		const float part = (float(i) + 0.5) / float(count);
		const float angle = turn + float(i) * 2.3999632;
		const float2 place = clamp(pixel + float2(cos(angle), sin(angle)) * size * sqrt(part), float2(0.5), 1.0 / environment.pixel_size - 0.5);
		const float3 way = get_position(environment, floor(place) + 0.5, depth.Load(int3(int2(place), 0)).r) - center;
		const float length_squared = dot(way, way);
		sum += max(dot(way, normal) - bias, 0.0) / (sqrt(length_squared) + 0.05) * saturate(1.0 - length_squared / (radius * radius * 2.0));
	}
	const float open_part = saturate(1.0 - sum * 2.0 / float(count));
	return float4(lerp(open_part, 1.0, smoothstep(max_distance * 0.6, max_distance, distance)));
}
