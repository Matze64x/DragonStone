module scene_common;

namespace scene
{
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

		public float3 get_sky(float3 direction)
		{
			const float3 sky = lerp(horizon_color, zenith_color, pow(saturate(direction.z), 0.55));
			const float to_sun = saturate(dot(direction, sun_direction));
			return sky + sun_color * (0.12 * pow(to_sun, 16.0) + 8.0 * smoothstep(0.9995, 0.9998, to_sun));
		}

		// what reaches the camera from there
		public float3 add_fog(float3 color, float3 position)
		{
			const float3 path = position - camera_position;
			const float distance = length(path);
			const float visibility = exp(-fog_density * distance);
			return lerp(get_fog_color(path / max(distance, 1e-4)), color, visibility);
		}

		float3 get_fog_color(float3 direction)
		{
			return horizon_color + sun_color * 0.1 * pow(saturate(dot(direction, sun_direction)), 8.0);
		}

		// from the surface to the camera
		public float3 get_light(float3 color, float3 specular, float glossiness, float3 normal, float3 to_camera)
		{
			const float diffuse = saturate(dot(normal, sun_direction));
			const float highlight = pow(saturate(dot(normal, normalize(sun_direction + to_camera))), max(glossiness, 1.0));
			return color * (sun_color * diffuse + lerp(ground_light, sky_light, 0.5 + 0.5 * normal.z)) + specular * sun_color * highlight * diffuse;
		}
	};
}
