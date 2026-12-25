import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// Of a material of flowing water, the emission is the color that it gives to what is in it, and the first number of the specular color is how much foam there is. Others have no pictures.

// how much of each color gets lost in a meter
static const float3 absorption = float3(0.42, 0.15, 0.09);
// what the water itself scatters back
static const float3 body_color = float3(0.008, 0.044, 0.062);

float get_hash(float2 cell) { return frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453); }

float get_noise(float2 position)
{
	const float2 cell = floor(position);
	const float2 part = smoothstep(0.0, 1.0, position - cell);
	return lerp(lerp(get_hash(cell), get_hash(cell + float2(1.0, 0.0)), part.x), lerp(get_hash(cell + float2(0.0, 1.0)), get_hash(cell + float2(1.0, 1.0)), part.x), part.y);
}

// the slope of several waves that move in different directions
float2 get_slope(float2 position, float seconds, float first_length)
{
	float2 slope = float2(0.0);
	float length = first_length;
	float2 direction = float2(0.8, 0.6);
	// so that they don't look like a pattern
	position += float2(get_noise(position * 0.13), get_noise(position * 0.13 + 7.3)) * first_length * 0.18;
	for (uint i = 0; i < 5; i++)
	{
		const float frequency = 6.2831853 / length;
		slope += direction * cos(dot(position, direction) * frequency + seconds * sqrt(9.81 * frequency)) * 0.03;
		length *= 0.61;
		direction = float2(direction.x * -0.36 - direction.y * 0.93, direction.x * 0.93 - direction.y * 0.36);
	}
	return slope;
}

// What is mirrored: something on the screen if the ray gets to it there, else the sky.
float3 get_reflection(scene.Scene environment, float3 position, float3 direction, float3 sky, float jitter)
{
	const float2 resolution = 1.0 / environment.pixel_size;
	float way = 0.0;
	float step_length = 0.5 + 0.03 * distance(position, environment.camera_position);
	for (uint i = 0; i < 8; i++)
	{
		way += step_length * (i == 0 ? 0.5 + jitter : 1.0);
		step_length *= 1.6;
		const float3 place = environment.project(position + direction * way);
		if (place.z <= 0.05 || any(place.xy < 0.0) || any(place.xy >= resolution)) break;
		const float behind = place.z - environment.get_view_depth(environment.depth, place.xy);
		if (behind <= 0.0) continue;
		// it went past something that is in front
		if (behind > step_length * 1.5) continue;
		const float2 edge = min(place.xy, resolution - place.xy) / resolution;
		return lerp(sky, vkte.get_texture(environment.behind).SampleLevel(place.xy * environment.pixel_size, 0.0).rgb, smoothstep(0.0, 0.08, min(edge.x, edge.y)));
	}
	return sky;
}

[shader("fragment")]
float4 main(model.Varyings input) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	const bool flows = material.color.valid() && material.specular_color.x > 0.0;
	const float3 path = environment.camera_position - input.world_position;
	const float distance = length(path);
	const float3 to_camera = path / max(distance, 1e-3);
	float3 surface_normal = float3(0.0, 0.0, 1.0);
	if (flows && dot(input.normal, input.normal) > 1e-8) surface_normal = normalize(input.normal);
	if (surface_normal.z < 0.0) surface_normal = -surface_normal;
	// 0 for a waterfall
	const float flatness = smoothstep(0.45, 0.9, surface_normal.z);

	float2 color_uv = input.uv;
	float2 detail_uv = (material.second_coordinates & 2) != 0 ? input.second_uv.xy : input.uv;
	const uint state_number = uint(input.second_uv.w + 0.5);
	if (state_number > 0)
	{
		const model.MaterialState state = vkte.get_ro_buffer<model.MaterialState>(pc.material_states)[state_number - 1];
		color_uv = state.place(0, color_uv);
		detail_uv = state.place(2, detail_uv);
	}
	// waves smaller than a pixel would only flicker
	const float calmness = 1.0 / (1.0 + 0.012 * distance);
	const float2 slope = get_slope(input.world_position.xy, environment.seconds, flows ? 1.7 : 9.0) * calmness;
	float3 normal = normalize(float3(-slope, 1.0));
	if (flows)
	{
		float3 local = material.normal.valid() ? model.read_normal(material.normal, color_uv) : float3(0.0, 0.0, 1.0);
		local = normalize(float3(local.xy * 0.38 * calmness, local.z));
		normal = model.to_world(input, local, true);
		if (dot(normal, surface_normal) < 0.0) normal = -normal;
		normal = normalize(normal + float3(-slope * 0.45 * flatness, 0.0));
	}

	// what is below, seen through the waves
	const float2 pixel = input.position.xy;
	const float surface_depth = environment.project(input.world_position).z;
	const float straight_depth = environment.get_view_depth(environment.depth, pixel);
	const float straight_way = max(distance * (straight_depth / surface_depth - 1.0), 0.0);
	const float3 shift = environment.project(input.world_position + (normal - surface_normal) * min(straight_way, 1.5) * 0.14);
	float2 seen_pixel = clamp(shift.xy, float2(0.5), 1.0 / environment.pixel_size - 0.5);
	float seen_depth = environment.get_view_depth(environment.depth, seen_pixel);
	if (seen_depth < surface_depth)
	{
		// that is in front of the water
		seen_pixel = pixel;
		seen_depth = straight_depth;
	}
	const float way = max(distance * (seen_depth / surface_depth - 1.0), 0.0);
	const float3 behind = vkte.get_texture(environment.behind).SampleLevel(seen_pixel * environment.pixel_size, 0.0).rgb;
	// how deep it is there, and how thin at a waterfall
	const float height = max(abs(to_camera.z), 0.05);
	const float water_depth = straight_way * lerp(1.0, height, flatness);

	const bool faces_sun = dot(surface_normal, environment.sun_direction) > 0.0 && any(environment.sun_color > 0.0);
	const float visibility = faces_sun ? environment.get_visibility(input.world_position, surface_normal, input.position.xy) : 0.0;
	const float3 open_light = environment.sky_light + environment.sun_color * (visibility * saturate(environment.sun_direction.z) * 0.5);
	const float3 tint = flows ? lerp(float3(1.0), material.emission * 2.0, 0.15) : float3(1.0);
	// the water of a fall is thin
	const float3 clearness = exp(-absorption * min(way, lerp(0.25, 60.0, flatness)));
	const float3 inside = behind * clearness + body_color * tint * open_light * (1.0 - clearness);

	const float fresnel = 0.02 + 0.98 * pow(1.0 - saturate(dot(normal, to_camera)), 5.0);
	float3 direction = reflect(-to_camera, normal);
	direction.z = abs(direction.z);
	float3 mirrored = environment.get_sky(direction);
	// where one looks down, there is hardly any
	if (fresnel > 0.07) mirrored = get_reflection(environment, input.world_position, direction, mirrored, get_hash(pixel));
	float3 color = lerp(inside, mirrored, fresnel);
	if (visibility > 0.0)
	{
		// the sun glitters
		const float highlight = pow(saturate(dot(normal, normalize(environment.sun_direction + to_camera))), 380.0);
		color += environment.sun_color * highlight * visibility * 6.0 * (0.05 + fresnel);
	}

	// foam: where the picture of a river has it, and at the banks
	const float3 foam_color = (environment.sky_light + environment.sun_color * (0.35 * visibility)) * 0.62;
	float foam = 0.0;
	if (flows)
	{
		float4 picture = vkte.get_texture(material.color).Sample(color_uv);
		if (material.detail.valid()) picture.rgb *= vkte.get_texture(material.detail).Sample(detail_uv).rgb * 4.6;
		const float brightness = saturate(dot(picture.rgb, float3(0.33)) * picture.a * 2.2);
		foam = brightness * input.color.a * lerp(1.0, 0.45, flatness) * lerp(0.6, 1.0, material.specular_color.x);
	}
	const float bank = 1.0 - smoothstep(0.02, flows ? 0.22 : 0.45, water_depth);
	const float2 bubbles = input.world_position.xy * 5.0 - slope * 6.0;
	const float pattern = get_noise(bubbles + environment.seconds * 0.35) * 0.6 + get_noise(bubbles * 2.7 - environment.seconds * 0.5) * 0.4;
	foam = saturate(foam + bank * flatness * smoothstep(0.42, 0.75, pattern) * 0.7 * calmness);
	color = lerp(color, foam_color, foam);

	// no hard edge where it ends
	float cover = smoothstep(0.0, flows ? 0.10 : 0.05, straight_way);
	if (flows) cover *= smoothstep(0.0, 0.25, input.color.a);
	const float3 straight = vkte.get_texture(environment.behind).Load(int3(int2(pixel), 0)).rgb;
	return float4(lerp(straight, environment.add_fog(color, input.world_position), cover), 1.0);
}
