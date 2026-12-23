import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

static const float3 deep_color = float3(0.02, 0.07, 0.08);

// the slope of several waves that move in different directions
float2 get_slope(float2 position, float seconds)
{
	float2 slope = float2(0.0);
	float length = 9.0;
	float2 direction = float2(0.8, 0.6);
	for (uint i = 0; i < 6; i++)
	{
		const float frequency = 6.2831853 / length;
		slope += direction * cos(dot(position, direction) * frequency + seconds * sqrt(9.81 * frequency)) * 0.035;
		length *= 0.63;
		direction = float2(direction.x * -0.36 - direction.y * 0.93, direction.x * 0.93 - direction.y * 0.36);
	}
	return slope;
}

[shader("fragment")]
float4 main(model.Varyings input) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const float3 path = environment.camera_position - input.world_position;
	const float3 to_camera = normalize(path);
	// waves smaller than a pixel would only flicker
	const float2 slope = get_slope(input.world_position.xy, environment.seconds) / (1.0 + 0.01 * length(path));
	const float3 normal = normalize(float3(-slope, 1.0));
	const float reflection = 0.02 + 0.98 * pow(1.0 - saturate(dot(normal, to_camera)), 5.0);
	float3 direction = reflect(-to_camera, normal);
	direction.z = abs(direction.z);
	const float3 color = lerp(deep_color * (environment.sky_light + environment.sun_color * 0.3), environment.get_sky(direction), reflection);
	return float4(environment.add_fog(color, input.world_position), 1.0);
}
