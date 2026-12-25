module scene_common;

import vkte;

namespace scene
{
	// Of the light behind a filter of this color. The original takes the color away from what is on the screen, where numbers aren't light yet.
	public float3 get_lost_part(float3 color)
	{
		return 1.0 - pow(1.0 - pow(saturate(color), 1.0 / 2.2), 2.2);
	}

	// like render::lamp_columns
	static const uint lamp_columns = 32;
	static const uint lamp_rows = 18;
	// of each cascade, like in shadow_map.cpp
	static const float shadow_resolution = 2048.0;

	public struct Lamp
	{
		public float3 position;
		public float3 color;
		public float inner_radius;
		public float outer_radius;
	};

	// what color, normal and so on a surface has
	public struct Surface
	{
		public float3 position;
		public float3 normal;
		public float3 color;
		public float3 specular;
		public float glossiness;
		// where it is on the screen
		public float2 pixel;
	};

	// like render::Environment, and the camera
	public struct Scene
	{
		public float4x4 view_projection;
		public float3 camera_position;
		public float3 sun_direction;
		public float3 sun_color;
		public float3 sky_light;
		public float3 ground_light;
		public float3 horizon_color;
		public float3 zenith_color;
		public float fog_density;
		public float seconds;
		// invalid if the sky has no picture
		public vkte.ImageHandle sky;
		public float sky_rotation;
		// invalid if there are none
		public vkte.BufferHandle lamps;
		// for each tile of the screen, row by row from above, a bit for each lamp whose light gets there
		public vkte.BufferHandle lamp_tiles;
		// tiles per pixel
		public float2 tile_scale;
		// What is behind the water: the picture without it, and its depth. Only there for water.
		public vkte.ImageHandle behind;
		public vkte.ImageHandle depth;
		// Which part of the sky's light gets there. It has half the size of the picture.
		public vkte.ImageHandle occlusion;
		// lead from the depth in an image to the distance along the view
		public float2 depth_terms;
		// of the picture
		public float2 pixel_size;
		// 0 if there are no shadows
		public float shadow_distance;
		// All cascades, two next to each other in each of two rows: one image for each would have to be chosen by the pixel, which is slow on some GPUs.
		public vkte.ImageHandle shadows;
		// The axes of all cascades. What follows has a number for each of them: how a place along the axes becomes one from -1 to 1 (or 0 to 1 for the depth), the size of a texel in the world,
		// what is taken from the depth, and up to which distance from the camera it can be used.
		public float3 shadow_axes[3];
		public float4 cascade_scales;
		public float4 cascade_starts[2];
		public float4 cascade_depth_scales;
		public float4 cascade_depth_starts;
		public float4 cascade_texel_sizes;
		public float4 cascade_biases;
		public float4 cascade_ends;

		public float3 get_sky(float3 direction)
		{
			if (!sky.valid())
			{
				const float to_sun = saturate(dot(direction, sun_direction));
				return lerp(horizon_color, zenith_color, pow(saturate(direction.z), 0.55)) + sun_color * (0.12 * pow(to_sun, 16.0) + 8.0 * smoothstep(0.9995, 0.9998, to_sun));
			}
			const float2 uv = float2(atan2(direction.y, direction.x) / 6.2831853 + sky_rotation, 1.0 - asin(saturate(direction.z)) / 1.5707963);
			// the level is given, as the jump behind the camera would ask for the smallest one
			const float3 picture = vkte.get_texture(sky).SampleLevel(float2(uv.x, clamp(uv.y, 0.001, 0.999)), 0.0).rgb;
			// it starts in the fog at the horizon
			return lerp(horizon_color, picture * 1.6, smoothstep(-0.02, 0.10, direction.z));
		}

		// how much of what is there can be seen in spite of the fog
		public float get_clearness(float3 position) { return exp(-fog_density * length(position - camera_position)); }

		// what reaches the camera from there
		public float3 add_fog(float3 color, float3 position)
		{
			const float distance = length(position - camera_position);
			return lerp(horizon_color, color, exp(-fog_density * distance));
		}

		// how far away what is solid is there
		public float get_view_depth(vkte.ImageHandle image, float2 pixel)
		{
			const float value = vkte.get_texture(image).Load(int3(int2(pixel), 0)).r;
			return depth_terms.y / (value - depth_terms.x);
		}

		// Where on the screen a place in the world is, in pixels, and how far away along the view.
		public float3 project(float3 position)
		{
			const float4 clip = mul(view_projection, float4(position, 1.0));
			return float3((float2(clip.x, -clip.y) / clip.w * 0.5 + 0.5) / pixel_size, clip.w);
		}

		// how much of the sun gets there, from 0 to 1
		public float get_visibility(float3 position, float3 normal, float2 pixel)
		{
			// Towards the end of a cascade, more and more pixels use the next one, so that there is no border. That is a lot faster than reading both of them.
			const float noise = frac(52.9829189 * frac(dot(floor(pixel), float2(0.06711056, 0.00583715))));
			const float path = distance(position, camera_position) * (1.0 + 0.3 * noise);
			if (shadow_distance <= 0.0 || path >= cascade_ends.w) return 1.0;
			// The first one that gets there. Nothing is chosen with an index, as that would put the numbers into slow memory on some GPUs.
			const float4 is_too_far = step(cascade_ends, float4(path));
			return filter(find_place(position, normal, float4(1.0, is_too_far.xyz) - is_too_far));
		}

		// in the clip space of a cascade
		public float3 place_in_shadow(float3 position, float4 chosen)
		{
			const float3 along = float3(dot(shadow_axes[0], position), dot(shadow_axes[1], position), dot(shadow_axes[2], position));
			const float3 start = float3(dot(chosen, cascade_starts[0]), dot(chosen, cascade_starts[1]), dot(chosen, cascade_depth_starts));
			return along * float3(float2(dot(chosen, cascade_scales)), dot(chosen, cascade_depth_scales)) + start;
		}

		// in texels of the image with all cascades, and the depth there; one number is 1 for the cascade, the others are 0
		float3 find_place(float3 position, float3 normal, float4 chosen)
		{
			const float3 start = position + normal * (dot(chosen, cascade_texel_sizes) * 1.5);
			const float3 place = place_in_shadow(start, chosen);
			const float2 tile = float2(chosen.y + chosen.w, chosen.z + chosen.w);
			return float3((tile + 0.5 + 0.5 * place.xy) * shadow_resolution, place.z - dot(chosen, cascade_biases));
		}

		// the texels around it, weighted by how much of each a square of three by three texels covers
		float filter(float3 place)
		{
			const float2 texel = place.xy - 0.5;
			const float2 first = floor(texel);
			const float2 part = texel - first;
			// four at once: the first two are above, from right to left, the others below from left to right
			float sum = 0.0;
			[ForceUnroll]
			for (uint i = 0; i < 4; i++)
			{
				const bool is_right = (i & 1) != 0;
				const bool is_low = (i & 2) != 0;
				const float2 corner = first + float2(is_right ? 2.0 : 0.0, is_low ? 2.0 : 0.0);
				const float4 lit = step(place.z, vkte.get_texture(shadows).Gather(corner / (2.0 * shadow_resolution)));
				const float2 columns = is_right ? float2(1.0, part.x) : float2(1.0 - part.x, 1.0);
				const float2 rows = is_low ? float2(1.0, part.y) : float2(1.0 - part.y, 1.0);
				sum += dot(lit, float4(columns.x * rows.y, columns.y * rows.y, columns.y * rows.x, columns.x * rows.x));
			}
			return sum / 9.0;
		}

		// what a light of brightness 1 from there makes of the surface
		float3 reflect_light(Surface surface, float3 to_light, float3 to_camera)
		{
			const float diffuse = saturate(dot(surface.normal, to_light));
			const float highlight = pow(saturate(dot(surface.normal, normalize(to_light + to_camera))), max(surface.glossiness, 1.0));
			return (surface.color + surface.specular * highlight) * diffuse;
		}

		// from the surface to the camera, without fog
		public float3 get_light(Surface surface)
		{
			const float3 to_camera = normalize(camera_position - surface.position);
			const float open_part = occlusion.valid() ? vkte.get_texture(occlusion).SampleLevel(surface.pixel * pixel_size, 0.0).r : 1.0;
			float3 light = surface.color * lerp(ground_light, sky_light, 0.5 + 0.5 * surface.normal.z) * open_part;
			if (dot(surface.normal, sun_direction) > 0.0 && any(sun_color > 0.0)) light += sun_color * reflect_light(surface, sun_direction, to_camera) * get_visibility(surface.position, surface.normal, surface.pixel);
			const uint2 tile = min(uint2(surface.pixel * tile_scale), uint2(lamp_columns - 1, lamp_rows - 1));
			uint near_lamps = lamp_tiles.valid() ? vkte.get_ro_buffer<uint>(lamp_tiles)[tile.y * lamp_columns + tile.x] : 0;
			while (near_lamps != 0)
			{
				const Lamp lamp = vkte.get_ro_buffer<Lamp>(lamps)[firstbitlow(near_lamps)];
				near_lamps &= near_lamps - 1;
				const float3 path = lamp.position - surface.position;
				const float distance = length(path);
				if (distance >= lamp.outer_radius) continue;
				const float strength = 1.0 - smoothstep(lamp.inner_radius, lamp.outer_radius, distance);
				light += lamp.color * strength * reflect_light(surface, path / max(distance, 1e-3), to_camera);
			}
			return light;
		}
	};
}
