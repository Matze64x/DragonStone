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

	public struct Cascade
	{
		// of the matrix that leads into it; the fourth one is always the same
		public float4 rows[3];
		public vkte.ImageHandle image;
		public float texel_size;
		public float bias;
	};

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
		// 0 if there are no shadows
		public float shadow_distance;
		public Cascade cascades[4];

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

		// how much of the sun gets there, from 0 to 1
		float get_visibility(float3 position, float3 normal)
		{
			if (shadow_distance <= 0.0 || distance(position, camera_position) > shadow_distance) return 1.0;
			// Unrolled, and with only one place where textures are read: an index into a copy of the scene that isn't known before puts all of it into slow memory on some GPUs.
			vkte.ImageHandle image;
			float3 place = float3(0.0);
			bool is_found = false;
			[ForceUnroll]
			for (uint i = 0; i < 4; i++)
			{
				if (is_found) continue;
				const float4 start = float4(position + normal * cascades[i].texel_size * 1.5, 1.0);
				place = float3(dot(cascades[i].rows[0], start), dot(cascades[i].rows[1], start), dot(cascades[i].rows[2], start) - cascades[i].bias);
				image = cascades[i].image;
				is_found = all(abs(place.xy) <= 0.985) && place.z <= 1.0;
			}
			return is_found ? filter(image, place) : 1.0;
		}

		// the texels around it, weighted by how much of each a square of three by three texels covers
		float filter(vkte.ImageHandle image, float3 place)
		{
			uint width, height;
			vkte.get_texture(image).GetDimensions(width, height);
			const float2 size = float2(width, height);
			const float2 texel = (0.5 + 0.5 * place.xy) * size - 0.5;
			const float2 first = floor(texel);
			const float2 part = texel - first;
			// four at once: the first two are above, from right to left, the others below from left to right
			float sum = 0.0;
			for (uint i = 0; i < 4; i++)
			{
				const bool is_right = (i & 1) != 0;
				const bool is_low = (i & 2) != 0;
				const float2 corner = first + float2(is_right ? 2.0 : 0.0, is_low ? 2.0 : 0.0);
				const float4 lit = step(place.z, vkte.get_texture(image).Gather(corner / size));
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
			float3 light = surface.color * lerp(ground_light, sky_light, 0.5 + 0.5 * surface.normal.z);
			if (dot(surface.normal, sun_direction) > 0.0 && any(sun_color > 0.0)) light += sun_color * reflect_light(surface, sun_direction, to_camera) * get_visibility(surface.position, surface.normal);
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
